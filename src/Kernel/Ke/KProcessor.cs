using System.Runtime;
using System.Runtime.CompilerServices;
using System.Threading;
using Alloy.Abi;
using Alloy.Arch.X64;
using Alloy.Kernel.Arch;
using Alloy.Kernel.Mm;
using Alloy.Kernel.Platform;
using Alloy.Text;

namespace Alloy.Kernel.Ke
{
	// One CPU: the block behind gs that the entry stubs read, and what the scheduler keeps per processor
	internal sealed unsafe class KProcessor
	{
		// The layout Arch.asm reads: gs:[0] self, gs:[8] the kernel stack for entries from ring 3, gs:[16] syscall scratch, gs:[24] this object, gs:[32] the running thread
		public struct Block
		{
			public ulong Self;
			public ulong KernelRsp;
			public ulong UserRsp;
			public ulong Processor;
			public ulong Thread;
		}

		private const uint GsBaseMsr = 0xC0000101;
		public const int Maximum = 64;

		private const ulong StackPages = 8;

		private static KProcessor[] s_all;
		private static bool s_ready;
		private static KProcessor s_starting;

		public readonly int Index;
		public readonly Block* Gs;
		public KThread Running;
		public KThread Idle;
		public ulong Cr3;
		public uint ApicId;

		// This processor's descriptor tables (Descriptors.cs); the boot processor's are the kernel image's
		public void* Gdt;
		public byte* Tss;

		// This processor's SynIC pages (HyperV.InitializeSynic)
		public byte* SynicMessages;
		public byte* SynicEvents;

		private ulong _stack;
		private int _started;

		// How many times the running thread has taken the kernel lock; travels with the thread across switches (Scheduler.Switch)
		public int LockDepth;

		// The thread this processor is switching away from, until the one switched in has finished taking over (Scheduler.FinishSwitch)
		public KThread Previous;

		// This processor's ready queue, under the kernel lock; an idle processor steals from another's
		public KThread ReadyHead;
		public KThread ReadyTail;
		public int ReadyCount;

		// 1 while the idle thread polls for work instead of halting, so a wake-up for it needs no IPI (Scheduler.IdleLoop)
		public int IdleSpinning;

		// Interrupts taken, for the bugcheck's picture of what each processor has been doing
		public int Ticks;
		public int Reschedules;
		public int Flushes;

		private KProcessor(int index)
		{
			Index = index;
			Gs = (Block*)Mm.Heap.Allocate((nuint)sizeof(Block));
			Gs->Self = (ulong)Gs;
			KProcessor self = this;
			Gs->Processor = (ulong)Unsafe.As<KProcessor, nint>(ref self);
		}

		// True once the boot processor's block exists, which the kernel lock needs before it can spin
		public static bool Ready => s_ready;

		public static int Count { get; private set; }

		// The processor this code runs on, through gs in one instruction; meaningful only with interrupts off, since the thread may move afterwards
		public static KProcessor Current
		{
			get
			{
				ulong processor = PhxCurrentProcessor();
				return Unsafe.As<ulong, KProcessor>(ref processor);
			}
		}

		// The thread this code runs on, in one instruction, so it is right wherever the thread is scheduled next
		public static KThread CurrentThread
		{
			get
			{
				ulong thread = PhxCurrentThread();
				return Unsafe.As<ulong, KThread>(ref thread);
			}
		}

		// The running thread, kept in the gs block too for CurrentThread
		public void SetRunning(KThread thread)
		{
			Running = thread;
			KThread reference = thread;
			Gs->Thread = (ulong)Unsafe.As<KThread, nint>(ref reference);
		}

		public static KProcessor At(int index) => s_all[index];

		// The boot processor: made as soon as the heap exists, so every later lock can find it behind gs
		public static void InitializeBoot()
		{
			s_all = new KProcessor[Maximum];
			KProcessor boot = new KProcessor(0);
			boot.Gdt = Descriptors.BootGdt;
			boot.Tss = Descriptors.BootTss;
			boot.Cr3 = Cpu.ReadCr3();
			s_all[0] = boot;
			Count = 1;
			boot.Install();
			s_ready = true;
		}

		// The xAPIC register page, mapped uncached once by the boot processor; every processor's APIC appears at the same address
		private static byte* s_apic;

		// The local APIC, which the hypervisor's IPIs arrive through: globally enabled, software-enabled with the spurious vector, priority threshold 0
		// The firmware did this for the boot processor; a processor started through the hypercall has its APIC at reset, and would take timer interrupts but no IPIs
		private static void EnableApic()
		{
			const uint ApicBaseMsr = 0x1B, SpuriousMsr = 0x80F, TaskPriorityMsr = 0x808;
			const ulong GlobalEnable = 1 << 11, X2Apic = 1 << 10;
			ulong apicBase = Cpu.ReadMsr(ApicBaseMsr) | GlobalEnable;
			Cpu.WriteMsr(ApicBaseMsr, apicBase);
			if ((apicBase & X2Apic) != 0)
			{
				Cpu.WriteMsr(SpuriousMsr, 0x1FF);
				Cpu.WriteMsr(TaskPriorityMsr, 0);
				return;
			}
			if (s_apic == null)
			{
				s_apic = (byte*)KernelSpace.AllocateVirtual(1);
				KernelSpace.Map((ulong)s_apic, apicBase & 0xFFFFFF000, MemoryLayout.PageSize, PageFlags.Writable | PageFlags.NoExecute | PageFlags.CacheDisable | PageFlags.Global);
			}
			Volatile.Write(ref *(uint*)(s_apic + 0xF0), 0x1FF);
			Volatile.Write(ref *(uint*)(s_apic + 0x80), 0);
		}

		// Starts every other processor the MADT listed, one at a time, each with its own tables and stack; a processor that doesn't report in within a second is given up on
		public static void StartSecondaries()
		{
			ulong apicBase = Cpu.ReadMsr(0x1B);
			EnableApic();
			s_all[0].ApicId = (uint)(Cpu.CpuId(1).Ebx >> 24);
			SpanWriter line = new SpanWriter(stackalloc char[160]);
			line.Append("Ke: processor 0 is APIC id ");
			line.Append((int)s_all[0].ApicId);
			line.Append(", Hyper-V VP ");
			line.Append((int)HyperV.VpIndex);
			line.Append(", APIC base was 0x");
			line.AppendHex(apicBase);
			Log.WriteLine(ref line);

			for (int i = 0; i < Acpi.ProcessorCount && Count < Maximum; i++)
			{
				uint apicId = Acpi.ApicId(i);
				if (apicId == s_all[0].ApicId)
					continue;
				KProcessor cpu = new KProcessor(Count);
				cpu.ApicId = apicId;
				Descriptors.Allocate(out byte* gdt, out byte* tss);
				cpu.Gdt = gdt;
				cpu.Tss = tss;
				cpu._stack = PhysicalMemory.Allocate(StackPages);
				ulong top = BootInfo.ToVirtual(cpu._stack + StackPages * MemoryLayout.PageSize);
				s_all[Count] = cpu;
				s_starting = cpu;

				// The APIC id is the VP index on Hyper-V; the processor arrives at PhxProcessorStart on its stack with the kernel's tables
				ushort status = HyperV.StartVirtualProcessor(apicId, PhxProcessorStartAddress(), top, gdt, Descriptors.GdtSize, tss, Descriptors.Idt);
				if (status != 0)
				{
					line = new SpanWriter(stackalloc char[160]);
					line.Append("Ke: HvCallStartVirtualProcessor for APIC id ");
					line.Append((int)apicId);
					line.Append(" failed with status 0x");
					line.AppendHex(status);
					line.Append("; staying on ");
					line.Append(Count);
					line.Append(" processor(s)");
					Log.WriteLine(ref line);
					s_all[Count] = null;
					break;
				}
				ulong deadline = Scheduler.UptimeMs + 1000;
				while (Volatile.Read(ref cpu._started) == 0 && Scheduler.UptimeMs < deadline)
					Cpu.Pause();
				if (Volatile.Read(ref cpu._started) == 0)
				{
					line = new SpanWriter(stackalloc char[96]);
					line.Append("Ke: processor with APIC id ");
					line.Append((int)apicId);
					line.Append(" was started but never reported in");
					Log.WriteLine(ref line);
					s_all[Count] = null;
					break;
				}
				Count++;
			}
			s_starting = null;
			line = new SpanWriter(stackalloc char[96]);
			line.Append("Ke: ");
			line.Append(Count);
			line.Append(" processor(s) scheduling");
			Log.WriteLine(ref line);
		}

		// Every processor but this one, as an IPI mask of VP indices (the APIC ids)
		public static ulong OthersMask()
		{
			ulong mask = 0;
			int me = Current.Index;
			for (int i = 0; i < Count; i++)
			{
				if (i != me)
					mask |= 1UL << (int)s_all[i].ApicId;
			}
			return mask;
		}

		// A started processor's whole life so far: its own gs, features, tables and syscall MSRs, then an idle thread with interrupts on
		[RuntimeExport("KiProcessorEntry")]
		private static void ProcessorEntry()
		{
			KProcessor cpu = s_starting;
			cpu.Install();
			Program.EnableProcessorFeatures();
			EnableApic();
			Descriptors.Load(cpu.Gdt, cpu.Tss);
			SystemCalls.Initialize();
			HyperV.InitializeSynic();
			cpu.Cr3 = Cpu.ReadCr3();

			KThread idle = KThread.ForCurrent("idle");
			idle.IsIdle = true;
			idle.OnProcessor = 1;
			idle.Processor = cpu.Index;
			cpu.Idle = idle;
			cpu.SetRunning(idle);

			SpanWriter line = new SpanWriter(stackalloc char[96]);
			line.Append("Ke: processor ");
			line.Append(cpu.Index);
			line.Append(" up, APIC id ");
			line.Append((int)cpu.ApicId);
			line.Append(", Hyper-V VP ");
			line.Append((int)HyperV.VpIndex);
			Log.WriteLine(ref line);
			Volatile.Write(ref cpu._started, 1);

			// From here the processor schedules like the boot one: its tick pulls threads from the shared ready queue
			HyperV.ArmTimer(HyperV.TicksPerSecond / Scheduler.TickHz);
			while (true)
				PhxHalt();
		}

		// Points this CPU's gs at the block; the user half of gs (swapped in on the way to ring 3) starts empty
		private void Install()
		{
			Cpu.WriteMsr(GsBaseMsr, (ulong)Gs);
			Cpu.WriteMsr(SystemCalls.KernelGsBaseMsr, 0);
		}

		[RuntimeImport("*", "PhxCpuBlock")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern Block* PhxCpuBlock();

		[RuntimeImport("*", "PhxCurrentProcessor")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern ulong PhxCurrentProcessor();

		[RuntimeImport("*", "PhxCurrentThread")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern ulong PhxCurrentThread();

		[RuntimeImport("*", "PhxProcessorStartAddress")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern ulong PhxProcessorStartAddress();

		[RuntimeImport("*", "PhxHalt")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern void PhxHalt();
	}
}
