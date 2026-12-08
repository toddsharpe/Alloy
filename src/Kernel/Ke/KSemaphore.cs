namespace Alloy.Kernel.Ke
{
	// A count of permits: a wait takes one, a release adds some, never past the maximum
	internal sealed class KSemaphore : Ob.KObject
	{
		private readonly long _maximum;
		private long _count;

		public KSemaphore(long initial, long maximum)
		{
			_count = initial;
			_maximum = maximum;
		}

		public override bool IsSignaled => _count > 0;

		protected override void Acquire(KThread thread)
		{
			_count--;
		}

		// Returns the count before the release, or -1 when it would pass the maximum
		public long Release(long count)
		{
			ulong flags = Scheduler.Lock();
			long previous = _count;
			if (count <= 0 || count > _maximum - previous)
			{
				Scheduler.Unlock(flags);
				return -1;
			}
			_count = previous + count;
			WakeWaiters();
			Scheduler.Unlock(flags);
			return previous;
		}
	}
}
