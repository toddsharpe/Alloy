using System;
using Alloy.Abi;
using Alloy.Arch.X64;
using Alloy.Kernel.Mm;
using Alloy.Kernel.Platform;
using Alloy.Kernel.Ps;

namespace Alloy.Kernel.Ke
{
	// The page Windows keeps at 0x7FFE0000 of every process, read-only: programs read the time and the version from it without a call (Go's runtime reads both clocks there), so every address space maps it and the tick keeps its clocks current
	internal static unsafe class SharedUserData
	{
		public const ulong Address = 0x7FFE0000;

		// Windows' offsets (KUSER_SHARED_DATA); a clock is 64 bits followed by a second copy of its high half, which a reader that takes it in two parts compares
		private const int TickCountMultiplier = 0x04;
		private const int InterruptTime = 0x08;
		private const int SystemTime = 0x14;
		private const int ImageNumberLow = 0x2C;
		private const int ImageNumberHigh = 0x2E;
		private const int NtSystemRoot = 0x30;
		private const int NtBuildNumber = 0x260;
		private const int NtProductType = 0x264;
		private const int ProductTypeIsValid = 0x268;
		private const int NativeProcessorArchitecture = 0x26A;
		private const int NtMajorVersion = 0x26C;
		private const int NtMinorVersion = 0x270;
		private const int ProcessorFeatures = 0x274;
		private const int NumberOfPhysicalPages = 0x2E8;
		private const int QpcFrequency = 0x308;
		private const int TickCount = 0x320;
		private const int ActiveProcessorCount = 0x3C0;

		private static object s_owner;
		private static ulong s_physical;
		private static byte* s_page;

		// The version, architecture and features are the ones the Win32 layer answers with (Windows 10 build 19045, AMD64)
		public static void Initialize()
		{
			s_physical = PhysicalMemory.Allocate(1);
			if (s_physical == 0)
				return;
			byte* page = (byte*)BootInfo.ToVirtual(s_physical);
			new Span<byte>(page, (int)MemoryLayout.PageSize).Clear();
			*(uint*)(page + TickCountMultiplier) = 1 << 24;
			*(ushort*)(page + ImageNumberLow) = 0x8664;
			*(ushort*)(page + ImageNumberHigh) = 0x8664;
			ReadOnlySpan<char> root = @"C:\Windows";
			for (int i = 0; i < root.Length; i++)
				*(char*)(page + NtSystemRoot + i * 2) = root[i];
			*(uint*)(page + NtBuildNumber) = 19045;
			*(uint*)(page + NtProductType) = 1;
			page[ProductTypeIsValid] = 1;
			*(ushort*)(page + NativeProcessorArchitecture) = 9;
			*(uint*)(page + NtMajorVersion) = 10;
			*(uint*)(page + NtMinorVersion) = 0;
			ulong features = 1UL << 2 | 1UL << 3 | 1UL << 6 | 1UL << 8 | 1UL << 9 | 1UL << 10 | 1UL << 12 | 1UL << 13 | 1UL << 14 | 1UL << 15 | 1UL << 36 | 1UL << 37 | 1UL << 38;
			for (int i = 0; i < 64; i++)
				page[ProcessorFeatures + i] = (byte)(features >> i & 1);
			*(uint*)(page + NumberOfPhysicalPages) = (uint)PhysicalMemory.TotalPages;
			*(ulong*)(page + QpcFrequency) = HyperV.TicksPerSecond;
			s_owner = new object();
			s_page = page;
			Update();
		}

		// The tick's part, under the scheduler lock so that the clocks only go forward: time since boot and the wall clock in 100 ns units, and the tick count in milliseconds
		public static void Update()
		{
			if (s_page == null)
				return;
			ulong reference = HyperV.ReferenceTime();
			Write(InterruptTime, reference);
			Write(SystemTime, Clock.FileTime(reference));
			Write(TickCount, reference / 10_000);
			*(uint*)(s_page + ActiveProcessorCount) = (uint)KProcessor.Count;
		}

		// A new address space gets the page before anything else can take the address
		public static bool Map(AddressSpace space)
		{
			return s_page != null && space.Reserve(Address, Memory.AllocationGranularity, Memory.ReadOnly, RegionKind.Mapped, s_owner) == Address && space.MapPages(Address, s_physical, 1, PageFlags.NoExecute, false);
		}

		// The second copy of the high half goes first, then the 64 bits in one store, so no reader sees halves of two times
		private static void Write(int offset, ulong value)
		{
			*(uint*)(s_page + offset + 8) = (uint)(value >> 32);
			*(ulong*)(s_page + offset) = value;
		}
	}
}
