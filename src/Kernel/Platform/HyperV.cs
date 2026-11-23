using System;
using System.Buffers.Binary;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Threading;
using Alloy.Abi;
using Alloy.Arch.X64;
using Alloy.Kernel.Arch;
using Alloy.Kernel.Ke;
using Alloy.Kernel.Mm;
using Alloy.Text;

namespace Alloy.Kernel.Platform
{
	// Hyper-V enlightenments (TLFS): guest identity, hypercall page, reference TSC and synthetic timer 0 in direct mode
	internal static class HyperV
	{
		public const int TimerVector = 0x80;
		public const ulong TicksPerSecond = 10_000_000;

		private const uint MsrGuestOsId = 0x40000000;
		private const uint MsrHypercall = 0x40000001;
		private const uint MsrTimeRefCount = 0x40000020;
		private const uint MsrReferenceTsc = 0x40000021;
		private const uint MsrEoi = 0x40000070;
		private const uint MsrStimer0Config = 0x400000B0;
		private const uint MsrStimer0Count = 0x400000B1;
		private const uint MsrScontrol = 0x40000080;
		private const uint MsrSiefp = 0x40000082;
		private const uint MsrSimp = 0x40000083;
		private const uint MsrEom = 0x40000084;
		private const uint MsrSint0 = 0x40000090;

		private const ulong CallPostMessage = 0x5C;
		private const ulong CallSignalEvent = 0x5D;
		private const ulong CallStartVirtualProcessor = 0x99;
		private const ulong CallSendIpi = 0x0B;
		private const ulong FastCall = 1UL << 16;
		private const uint MsrVpIndex = 0x40000002;
		private const uint MsrPat = 0x277;
		private const uint MsrEfer = 0xC0000080;

		public const int MessageSlotSize = 256;
		public const int MessagePayloadSize = 240;
		public const int EventFlagsSize = 256;
		public const ushort StatusSuccess = 0;
		public const ushort StatusInsufficientBuffers = 0x13;

		// Open source, Linux type, as MetalOS identifies itself (TLFS 3.13)
		private const ulong GuestOsId = 0x8101000000010002;

		private struct ReferenceTscPage
		{
			public uint Sequence;
			public uint Reserved;
			public ulong Scale;
			public long Offset;
		}

		private static unsafe ReferenceTscPage* s_tsc;
		private static unsafe void* s_hypercallPage;
		private static ulong s_postPage;
		private static SpinLock s_postLock;

		// The vector each SINT is unmasked onto, applied on every processor's SynIC (they are per virtual processor)
		private static int[] s_sintVectors;

		public static bool Present { get; private set; }

		public static unsafe void Initialize()
		{
			CpuIdResult vendor = Cpu.CpuId(0x40000000);
			CpuIdResult iface = Cpu.CpuId(0x40000001);
			Present = vendor.Ebx == 0x7263694D && vendor.Ecx == 0x666F736F && vendor.Edx == 0x76482074 && iface.Eax == 0x31237648;
			if (!Present)
				Environment.FailFast("FAILFAST: Alloy needs Hyper-V (CPUID 0x40000000 is not \"Microsoft Hv\" / \"Hv#1\")");

			Cpu.WriteMsr(MsrGuestOsId, GuestOsId);
			s_sintVectors = new int[16];

			// The hypervisor writes the hypercall code into this page; it must be executable, and the physical window is not
			ulong hypercall = PhysicalMemory.Allocate(1);
			s_hypercallPage = (void*)KernelSpace.AllocateVirtual(1);
			KernelSpace.Map((ulong)s_hypercallPage, hypercall, MemoryLayout.PageSize, PageFlags.Global);
			Cpu.WriteMsr(MsrHypercall, hypercall | 1);

			ulong tsc = PhysicalMemory.Allocate(1);
			s_tsc = (ReferenceTscPage*)BootInfo.ToVirtual(tsc);
			Cpu.WriteMsr(MsrReferenceTsc, tsc | 1);
		}

		// Time since the partition started, in 100 ns units
		public static unsafe ulong ReferenceTime()
		{
			while (true)
			{
				uint sequence = s_tsc->Sequence;
				if (sequence == 0)
					return Cpu.ReadMsr(MsrTimeRefCount);
				ulong tsc = Cpu.ReadTsc();
				ulong scale = s_tsc->Scale;
				long offset = s_tsc->Offset;
				if (s_tsc->Sequence != sequence)
					continue;
				return (ulong)((long)MultiplyHigh(tsc, scale) + offset);
			}
		}

		public static unsafe void StartTimer(ulong periodTicks, delegate*<InterruptFrame*, void> handler)
		{
			Interrupts.Register(TimerVector, handler);
			ArmTimer(periodTicks);
		}

		// STIMER0 is per virtual processor: every processor arms its own, onto the one registered vector
		public static void ArmTimer(ulong periodTicks)
		{
			Cpu.WriteMsr(MsrStimer0Count, periodTicks);
			const ulong Enable = 1, Periodic = 1 << 1, AutoEnable = 1 << 3, DirectMode = 1 << 12;
			Cpu.WriteMsr(MsrStimer0Config, Enable | Periodic | AutoEnable | ((ulong)TimerVector << 4) | DirectMode);
		}

		// HvCallSendSyntheticClusterIpi as a fast call: the vector, then a mask of VP indices; the status, 0 on success
		public static void SendIpi(int vector, ulong mask)
		{
			ushort status = (ushort)Hypercall(CallSendIpi | FastCall, (ulong)vector, mask);
			if (status != 0)
			{
				SpanWriter line = new SpanWriter(stackalloc char[96]);
				line.Append("HyperV: HvCallSendSyntheticClusterIpi failed with status 0x");
				line.AppendHex(status);
				Log.WriteLine(ref line);
				Environment.FailFast("FAILFAST: the hypervisor refused an IPI");
			}
		}

		public static void EndOfInterrupt() => Cpu.WriteMsr(MsrEoi, 0);

		// This processor's synthetic interrupt controller: one 256-byte message slot and one 256-byte event flag block per SINT (TLFS 11), and the SINTs already asked for
		public static unsafe void InitializeSynic()
		{
			KProcessor cpu = KProcessor.Current;
			if (s_postPage == 0)
				s_postPage = PhysicalMemory.Allocate(1);
			ulong events = PhysicalMemory.Allocate(1);
			ulong messages = PhysicalMemory.Allocate(1);
			cpu.SynicEvents = (byte*)BootInfo.ToVirtual(events);
			cpu.SynicMessages = (byte*)BootInfo.ToVirtual(messages);
			Cpu.WriteMsr(MsrSiefp, events | 1);
			Cpu.WriteMsr(MsrSimp, messages | 1);
			Cpu.WriteMsr(MsrScontrol, Cpu.ReadMsr(MsrScontrol) | 1);
			for (int sint = 0; sint < s_sintVectors.Length; sint++)
			{
				if (s_sintVectors[sint] != 0)
					ApplySint(sint, s_sintVectors[sint]);
			}
		}

		// Unmasks a SINT onto a vector, here and on every processor that comes up later; the handler ends with EndOfInterrupt since AutoEOI stays off
		public static void EnableSint(int sint, int vector)
		{
			s_sintVectors[sint] = vector;
			ApplySint(sint, vector);
		}

		private static void ApplySint(int sint, int vector)
		{
			const ulong Masked = 1 << 16, AutoEoi = 1 << 17;
			uint msr = MsrSint0 + (uint)sint;
			Cpu.WriteMsr(msr, (Cpu.ReadMsr(msr) & ~(Masked | AutoEoi | 0xFF)) | (uint)vector);
		}

		// A SINT's message slot on this processor: the type, then flags whose bit 0 says another message is queued, then the payload at 16
		public static unsafe Span<byte> MessageSlot(int sint) => new Span<byte>(KProcessor.Current.SynicMessages + sint * MessageSlotSize, MessageSlotSize);

		public static unsafe Span<uint> EventFlags(int sint) => new Span<uint>(KProcessor.Current.SynicEvents + sint * EventFlagsSize, EventFlagsSize / 4);

		// Frees the slot after reading it; the hypervisor then delivers the next queued message, if it flagged one
		public static void CompleteMessage(int sint)
		{
			Span<byte> slot = MessageSlot(sint);
			Volatile.Write(ref MemoryMarshal.Cast<byte, uint>(slot)[0], 0);
			Interlocked.MemoryBarrier();
			if ((Volatile.Read(ref slot[5]) & 1) != 0)
				Cpu.WriteMsr(MsrEom, 0);
		}

		// HvPostMessage through the one page-aligned input page, so interrupts stay off while it is in use
		public static ushort PostMessage(uint connectionId, uint messageType, ReadOnlySpan<byte> payload)
		{
			if (payload.Length > MessagePayloadSize)
				return StatusInsufficientBuffers;
			ulong flags = s_postLock.Acquire();
			Span<byte> input = PhysicalMemory.Window(s_postPage, MemoryLayout.PageSize);
			BinaryPrimitives.WriteUInt32LittleEndian(input, connectionId);
			BinaryPrimitives.WriteUInt32LittleEndian(input.Slice(4), 0);
			BinaryPrimitives.WriteUInt32LittleEndian(input.Slice(8), messageType);
			BinaryPrimitives.WriteUInt32LittleEndian(input.Slice(12), (uint)payload.Length);
			payload.CopyTo(input.Slice(16));
			ushort status = (ushort)Hypercall(CallPostMessage, s_postPage, 0);
			s_postLock.Release(flags);
			return status;
		}

		// Retries while the host's message buffers are full, as MetalOS's PostChannelMessage does
		public static bool PostMessageRetry(uint connectionId, uint messageType, ReadOnlySpan<byte> payload)
		{
			while (true)
			{
				ushort status = PostMessage(connectionId, messageType, payload);
				if (status != StatusInsufficientBuffers)
					return status == StatusSuccess;
				Cpu.Pause();
			}
		}

		// HvSignalEvent as a fast call: the connection id and flag number travel in a register
		public static ushort SignalEvent(uint connectionId, ushort flag) => (ushort)Hypercall(CallSignalEvent | FastCall, connectionId | ((ulong)flag << 32), 0);

		public static unsafe ulong Hypercall(ulong control, ulong input, ulong output) => PhxHypercall(control, input, output, s_hypercallPage);

		// This processor's index in the partition
		public static uint VpIndex => (uint)Cpu.ReadMsr(MsrVpIndex);

		// HvCallStartVirtualProcessor (TLFS): the processor starts in long mode at rip with this one's control registers, the given tables and stack; the status, 0 on success
		public static unsafe ushort StartVirtualProcessor(uint vpIndex, ulong rip, ulong rsp, void* gdt, int gdtSize, byte* tss, void* idt)
		{
			ulong page = PhysicalMemory.Allocate(1);
			byte* input = (byte*)BootInfo.ToVirtual(page);
			*(ulong*)input = ulong.MaxValue;
			*(uint*)(input + 8) = vpIndex;
			byte* context = input + 16;
			*(ulong*)context = rip;
			*(ulong*)(context + 8) = rsp;
			*(ulong*)(context + 16) = 2;

			// Segments: base, limit, selector, attributes; code is long-mode 0xA09B and data 0xC093, as a 64-bit kernel describes them
			Segment(context + 24, 0, 0xFFFFFFFF, Arch.Descriptors.KernelCode, 0xA09B);
			for (int i = 1; i <= 5; i++)
				Segment(context + 24 + i * 16, 0, 0xFFFFFFFF, Arch.Descriptors.KernelData, 0xC093);
			Segment(context + 24 + 6 * 16, (ulong)tss, (uint)Arch.Descriptors.TssSize - 1, Arch.Descriptors.TaskState, 0x8B);
			Segment(context + 24 + 7 * 16, 0, 0, 0, 0x82);

			// Table registers: three pad words, the limit, the base
			*(ushort*)(context + 152 + 6) = (ushort)(256 * 16 - 1);
			*(ulong*)(context + 152 + 8) = (ulong)idt;
			*(ushort*)(context + 168 + 6) = (ushort)(gdtSize - 1);
			*(ulong*)(context + 168 + 8) = (ulong)gdt;

			*(ulong*)(context + 184) = Cpu.ReadMsr(MsrEfer);
			*(ulong*)(context + 192) = Cpu.ReadCr0();
			*(ulong*)(context + 200) = Cpu.ReadCr3();
			*(ulong*)(context + 208) = Cpu.ReadCr4();
			*(ulong*)(context + 216) = Cpu.ReadMsr(MsrPat);

			ushort status = (ushort)Hypercall(CallStartVirtualProcessor, page, 0);
			PhysicalMemory.Free(page, 1);
			return status;
		}

		private static unsafe void Segment(byte* at, ulong baseAddress, uint limit, ushort selector, ushort attributes)
		{
			*(ulong*)at = baseAddress;
			*(uint*)(at + 8) = limit;
			*(ushort*)(at + 12) = selector;
			*(ushort*)(at + 14) = attributes;
		}

		private static ulong MultiplyHigh(ulong a, ulong b)
		{
			ulong aLow = (uint)a, aHigh = a >> 32, bLow = (uint)b, bHigh = b >> 32;
			ulong low = aLow * bLow;
			ulong middle1 = aHigh * bLow + (low >> 32);
			ulong middle2 = aLow * bHigh + (uint)middle1;
			return aHigh * bHigh + (middle1 >> 32) + (middle2 >> 32);
		}

		[RuntimeImport("*", "PhxHypercall")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe ulong PhxHypercall(ulong control, ulong input, ulong output, void* page);
	}
}
