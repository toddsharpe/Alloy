using System.Threading;
using Alloy.Arch.X64;

namespace Alloy.Kernel.Ke
{
	// A lock for one subsystem's own state, taken with interrupts off and never held across a switch; not recursive, unlike the kernel lock
	internal struct SpinLock
	{
		private int _owner;

		public ulong Acquire()
		{
			ulong flags = Cpu.ReadFlags();
			Cpu.DisableInterrupts();
			int me = KProcessor.Ready ? KProcessor.Current.Index + 1 : 1;
			while (Interlocked.CompareExchange(ref _owner, me, 0) != 0)
				Cpu.Pause();
			return flags;
		}

		public void Release(ulong flags)
		{
			Volatile.Write(ref _owner, 0);
			if ((flags & 0x200) != 0)
				Cpu.EnableInterrupts();
		}
	}
}
