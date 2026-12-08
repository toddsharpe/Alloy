using System.Threading;
using Alloy.Kernel.Ke;

namespace Alloy.Kernel.Ob
{
	// Anything a handle can refer to; waitable so WaitForObject works on processes, threads and events alike
	internal abstract class KObject : KWaitable
	{
		private int _references;

		public override bool IsSignaled => false;

		// Handles, queued messages and the endpoint registry each hold a reference; threads on several processors may add and drop them at once
		public void AddReference() => Interlocked.Increment(ref _references);

		public void Release()
		{
			if (Interlocked.Decrement(ref _references) == 0)
				Close();
		}

		// Called when the last reference goes; objects that own resources release them here
		protected virtual void Close()
		{
		}
	}

	// Per-process handles: multiples of four that index a growable table, as the handles of Windows are, whose programs keep flags of their own in the two low bits and expect them passed over; 0 is never a valid handle. The process's threads use it from several processors at once, so a lock covers the table; a reference is dropped outside it, since closing an object may wait
	internal sealed class HandleTable
	{
		private KObject[] _objects = new KObject[16];
		private SpinLock _lock;

		// A handle is its slot in the table shifted past the two bits a program may use
		private const int TagBits = 2;

		public long Add(KObject value)
		{
			ulong flags = _lock.Acquire();
			long handle = AddLocked(value);
			_lock.Release(flags);
			return handle << TagBits;
		}

		private long AddLocked(KObject value)
		{
			for (int i = 1; i < _objects.Length; i++)
			{
				if (_objects[i] == null)
				{
					value.AddReference();
					_objects[i] = value;
					return i;
				}
			}

			KObject[] larger = new KObject[_objects.Length * 2];
			for (int i = 0; i < _objects.Length; i++)
				larger[i] = _objects[i];
			int handle = _objects.Length;
			Mm.Heap.Free(_objects);
			_objects = larger;
			value.AddReference();
			_objects[handle] = value;
			return handle;
		}

		public KObject Get(ulong handle)
		{
			handle >>= TagBits;
			ulong flags = _lock.Acquire();
			KObject value = handle != 0 && handle < (ulong)_objects.Length ? _objects[handle] : null;
			_lock.Release(flags);
			return value;
		}

		public bool Remove(ulong handle)
		{
			handle >>= TagBits;
			ulong flags = _lock.Acquire();
			KObject value = handle != 0 && handle < (ulong)_objects.Length ? _objects[handle] : null;
			if (value != null)
				_objects[handle] = null;
			_lock.Release(flags);
			if (value == null)
				return false;
			value.Release();
			return true;
		}

		public void CloseAll()
		{
			while (true)
			{
				ulong flags = _lock.Acquire();
				KObject value = null;
				for (int i = 1; i < _objects.Length && value == null; i++)
				{
					value = _objects[i];
					_objects[i] = null;
				}
				_lock.Release(flags);
				if (value == null)
					return;
				value.Release();
			}
		}
	}
}
