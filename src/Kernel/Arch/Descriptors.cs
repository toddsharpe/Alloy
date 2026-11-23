using System.Runtime;
using System.Runtime.CompilerServices;
using Alloy.Arch.X64;

namespace Alloy.Kernel.Arch
{
	// GDT, TSS and IDT in MetalOS's layout; syscall/sysret depend on the order of the code and data descriptors
	internal static class Descriptors
	{
		public const ushort KernelCode = 0x08;
		public const ushort KernelData = 0x10;
		public const ushort User32Code = 0x18;
		public const ushort UserData = 0x20;
		public const ushort UserCode = 0x28;
		public const ushort TaskState = 0x30;

		public const int IstDoubleFault = 1;
		public const int IstNmi = 2;
		public const int IstDebug = 3;
		public const int IstMachineCheck = 4;

		public const int TssSize = 104;
		public const int GdtSize = 8 * 8;
		private const int TssRsp0Offset = 4;
		private const int TssIstOffset = 36;

		// The boot processor's tables live in the kernel image (Arch.asm); a started processor's come from the heap (Allocate)
		public static unsafe void Initialize()
		{
			nuint stackSize;
			byte* stacks = PhxIstStacks(&stackSize);
			Build(PhxGdt(), PhxTss(), stacks, stackSize);
			Load(PhxGdt(), PhxTss());

			ulong* idt = (ulong*)PhxIdt();
			ulong* stubs = PhxIsrTable();
			for (int vector = 0; vector < 256; vector++)
			{
				int ist = vector switch { 2 => IstNmi, 8 => IstDoubleFault, 18 => IstMachineCheck, _ => 0 };
				byte attributes = vector == 3 ? (byte)0xEE : (byte)0x8E;
				ulong handler = stubs[vector];
				idt[vector * 2] = (handler & 0xFFFF) | ((ulong)KernelCode << 16) | ((ulong)ist << 32) | ((ulong)attributes << 40) | (((handler >> 16) & 0xFFFF) << 48);
				idt[vector * 2 + 1] = handler >> 32;
			}
			byte* idtr = stackalloc byte[10];
			Describe(idtr, PhxIdt(), 256 * 16);
			PhxLoadIdt(idtr);
		}

		// Fills a GDT in MetalOS's order and a TSS whose IST slots point into four stacks of stackSize each
		private static unsafe void Build(void* gdtMemory, byte* tss, byte* stacks, nuint stackSize)
		{
			ulong* gdt = (ulong*)gdtMemory;
			gdt[0] = 0;
			gdt[1] = 0x00AF9A000000FFFF;
			gdt[2] = 0x00CF92000000FFFF;
			gdt[3] = 0x00CFFA000000FFFF;
			gdt[4] = 0x00CFF2000000FFFF;
			gdt[5] = 0x00AFFA000000FFFF;

			new System.Span<byte>(tss, TssSize).Clear();
			*(ushort*)(tss + 102) = TssSize;
			for (int ist = 1; ist <= 4; ist++)
				*(ulong*)(tss + TssIstOffset + (ist - 1) * 8) = (ulong)(stacks + (nuint)ist * stackSize);

			ulong address = (ulong)tss;
			gdt[6] = (TssSize - 1) | ((address & 0xFFFFFF) << 16) | (0x89UL << 40) | (((address >> 24) & 0xFF) << 56);
			gdt[7] = address >> 32;
		}

		// Tables for another processor: its GDT and TSS in one heap block, its IST stacks in another; the IDT is shared
		public static unsafe void Allocate(out byte* gdt, out byte* tss)
		{
			nuint stackSize;
			PhxIstStacks(&stackSize);
			gdt = (byte*)Mm.Heap.Allocate(GdtSize + TssSize + 16);
			tss = gdt + GdtSize;
			byte* stacks = (byte*)Alloy.Abi.BootInfo.ToVirtual(Mm.PhysicalMemory.Allocate(Alloy.Abi.MemoryLayout.PagesFor(4 * stackSize)));
			Build(gdt, tss, stacks, stackSize);
		}

		// Loads a processor's own GDT and TSS and the shared IDT, on that processor
		public static unsafe void Load(void* gdt, byte* tss)
		{
			byte* gdtr = stackalloc byte[10];
			Describe(gdtr, gdt, GdtSize);
			PhxLoadGdt(gdtr);
			PhxLoadTss(TaskState);
			if (gdt != PhxGdt())
			{
				byte* idtr = stackalloc byte[10];
				Describe(idtr, PhxIdt(), 256 * 16);
				PhxLoadIdt(idtr);
			}
		}

		public static unsafe void* BootGdt => PhxGdt();

		public static unsafe byte* BootTss => PhxTss();

		public static unsafe void* Idt => PhxIdt();

		// The stack this processor switches to when an interrupt or syscall arrives from ring 3
		public static unsafe void SetKernelStack(ulong rsp0) => *(ulong*)(Ke.KProcessor.Current.Tss + TssRsp0Offset) = rsp0;

		// The 10-byte limit and base operand of lgdt and lidt
		private static unsafe void Describe(byte* register, void* table, int size)
		{
			*(ushort*)register = (ushort)(size - 1);
			*(ulong*)(register + 2) = (ulong)table;
		}

		[RuntimeImport("*", "PhxGdt")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe void* PhxGdt();

		[RuntimeImport("*", "PhxTss")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe byte* PhxTss();

		[RuntimeImport("*", "PhxIdt")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe void* PhxIdt();

		[RuntimeImport("*", "PhxIstStacks")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe byte* PhxIstStacks(nuint* stackSize);

		[RuntimeImport("*", "PhxIsrTable")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe ulong* PhxIsrTable();

		[RuntimeImport("*", "PhxLoadGdt")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe void PhxLoadGdt(void* gdtr);

		[RuntimeImport("*", "PhxLoadTss")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern void PhxLoadTss(ushort selector);

		[RuntimeImport("*", "PhxLoadIdt")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe void PhxLoadIdt(void* idtr);
	}
}
