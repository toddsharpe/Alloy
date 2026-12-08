namespace Alloy.Kernel.Ke
{
	// Owned by one thread at a time, which may take it again and must release it as often; a thread that exits owning one leaves it held
	internal sealed class KMutex : Ob.KObject
	{
		private KThread _owner;
		private int _depth;

		public KMutex(KThread owner)
		{
			_owner = owner;
			_depth = owner != null ? 1 : 0;
		}

		// Asked by the thread about to wait, or by the releasing thread on a waiter's behalf, when the owner is already gone
		public override bool IsSignaled => _owner == null || _owner == Scheduler.Current;

		protected override void Acquire(KThread thread)
		{
			_owner = thread;
			_depth++;
		}

		public bool Release()
		{
			ulong flags = Scheduler.Lock();
			if (_owner != Scheduler.Current)
			{
				Scheduler.Unlock(flags);
				return false;
			}
			if (--_depth == 0)
			{
				_owner = null;
				WakeWaiters();
			}
			Scheduler.Unlock(flags);
			return true;
		}
	}
}
