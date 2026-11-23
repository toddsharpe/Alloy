using Alloy.Abi;
using Alloy.Text;

namespace Alloy.Kernel.Platform
{
	// The ACPI tables the loader found (BootInfo.AcpiRsdp): only the MADT so far, for the processors and their APIC ids
	internal static unsafe class Acpi
	{
		private const int HeaderSize = 36;

		private static uint[] s_apicIds;

		public static int ProcessorCount { get; private set; }

		// The local APIC id of the index-th enabled processor; the boot processor is whichever one has the id CPUID reports
		public static uint ApicId(int index) => s_apicIds[index];

		public static void Initialize(BootInfo* info)
		{
			s_apicIds = new uint[Ke.KProcessor.Maximum];
			ProcessorCount = 0;
			byte* madt = info->AcpiRsdp == 0 ? null : FindTable(info->AcpiRsdp, 0x43495041);
			if (madt == null)
			{
				Log.WriteLine("Acpi: no MADT, one processor assumed");
				ProcessorCount = 1;
				return;
			}

			// After the header: the local APIC address and flags, then entries of type, length, body
			uint length = *(uint*)(madt + 4);
			for (uint offset = HeaderSize + 8; offset + 2 <= length;)
			{
				byte type = madt[offset];
				byte size = madt[offset + 1];
				if (size < 2)
					break;
				if (type == 0 && (madt[offset + 4] & 3) != 0)
					Add(madt[offset + 3]);
				else if (type == 9 && (*(uint*)(madt + offset + 8) & 3) != 0)
					Add(*(uint*)(madt + offset + 4));
				offset += size;
			}
			if (ProcessorCount == 0)
				ProcessorCount = 1;

			SpanWriter line = new SpanWriter(stackalloc char[160]);
			line.Append("Acpi: ");
			line.Append(ProcessorCount);
			line.Append(" processor(s), APIC ids");
			for (int i = 0; i < ProcessorCount && i < 16; i++)
			{
				line.Append(' ');
				line.Append((int)s_apicIds[i]);
			}
			Log.WriteLine(ref line);
		}

		private static void Add(uint apicId)
		{
			if (ProcessorCount < s_apicIds.Length)
				s_apicIds[ProcessorCount++] = apicId;
		}

		// Walks the XSDT (or the RSDT of an old firmware) for a table by signature; null when it isn't there
		private static byte* FindTable(ulong rsdpPhysical, uint signature)
		{
			byte* rsdp = (byte*)BootInfo.ToVirtual(rsdpPhysical);
			if (*(ulong*)rsdp != 0x2052545020445352)
				return null;
			bool extended = rsdp[15] >= 2 && *(ulong*)(rsdp + 24) != 0;
			byte* root = (byte*)BootInfo.ToVirtual(extended ? *(ulong*)(rsdp + 24) : *(uint*)(rsdp + 16));
			uint length = *(uint*)(root + 4);
			int stride = extended ? 8 : 4;
			for (uint offset = HeaderSize; offset + (uint)stride <= length; offset += (uint)stride)
			{
				ulong physical = extended ? *(ulong*)(root + offset) : *(uint*)(root + offset);
				byte* table = (byte*)BootInfo.ToVirtual(physical);
				if (*(uint*)table == signature)
					return table;
			}
			return null;
		}
	}
}
