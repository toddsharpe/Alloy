using System.Runtime;
using System.Runtime.CompilerServices;
using Alloy.Arch.X64;
using Alloy.Kernel.Arch;

namespace Alloy.Kernel.Ke
{
	// One CPU: the block behind gs that the entry stubs read, and what the scheduler keeps per processor
	internal sealed unsafe class KProcessor
	{
		// The layout Arch.asm reads: gs:[0] self, gs:[8] the kernel stack for entries from ring 3, gs:[16] syscall scratch, gs:[24] this object
		public struct Block
		{
			public ulong Self;
			public ulong KernelRsp;
			public ulong UserRsp;
			public ulong Processor;
		}

		private const uint GsBaseMsr = 0xC0000101;
		public const int Maximum = 64;

		private static KProcessor[] s_all;
		private static bool s_ready;

		public readonly int Index;
		public readonly Block* Gs;
		public KThread Running;
		public KThread Idle;
		public ulong Cr3;

		// How many times the running thread has taken the kernel lock; travels with the thread across switches (Scheduler.Switch)
		public int LockDepth;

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

		// The processor this code runs on, through gs
		public static KProcessor Current
		{
			get
			{
				ulong processor = PhxCpuBlock()->Processor;
				return Unsafe.As<ulong, KProcessor>(ref processor);
			}
		}

		public static KProcessor At(int index) => s_all[index];

		// The boot processor: made as soon as the heap exists, so every later lock can find it behind gs
		public static void InitializeBoot()
		{
			s_all = new KProcessor[Maximum];
			KProcessor boot = new KProcessor(0);
			s_all[0] = boot;
			Count = 1;
			boot.Install();
			s_ready = true;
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
	}
}
