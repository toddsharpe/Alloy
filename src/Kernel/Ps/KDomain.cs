using Alloy.Abi;
using Alloy.Kernel.Ke;
using Alloy.Kernel.Mm;
using Alloy.Kernel.Ob;

namespace Alloy.Kernel.Ps
{
	// An address space as a kernel object: every process running in it holds a reference, and a handle keeps an empty one alive
	internal sealed class KDomain : KObject
	{
		public readonly AddressSpace Space;

		// How many processes run in it, for the fault log's sake
		public int Processes;

		// Where unflagged, domain-safe images start once init has chosen it; null until then
		public static KDomain Default;

		private KDomain(AddressSpace space)
		{
			Space = space;
		}

		// The kernel lives entirely in PML4 slot 256, so sharing that one entry shares every kernel mapping, present and future
		public static unsafe KDomain Create()
		{
			ulong root = PhysicalMemory.Allocate(1);
			if (root == 0)
				return null;
			((ulong*)BootInfo.ToVirtual(root))[256] = ((ulong*)BootInfo.ToVirtual(KernelSpace.Root))[256];
			AddressSpace space = new AddressSpace(root);
			SharedUserData.Map(space);
			return new KDomain(space);
		}

		// The last reference goes with the last process or handle; no thread runs on these tables any more
		protected override void Close()
		{
			Scheduler.UseKernelTables();
			Scheduler.FlushOthers(Space.Root, true);
			Space.Destroy();
			PhysicalMemory.Free(Space.Root, 1);
		}
	}
}
