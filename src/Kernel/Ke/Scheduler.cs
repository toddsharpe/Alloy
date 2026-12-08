using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Threading;
using Alloy.Abi;
using Alloy.Arch.X64;
using Alloy.Kernel.Arch;
using Alloy.Kernel.Mm;
using Alloy.Kernel.Platform;
using Alloy.Kernel.Ps;
using Alloy.Text;

namespace Alloy.Kernel.Ke
{
	// Round robin over one ready queue and a sorted timer list, with preemption on every timer tick; every processor runs it under one kernel lock
	internal static class Scheduler
	{
		public const ulong TickHz = 1000;

		// How long an idle processor polls before halting, in 100 ns units: an IPI and an exit from HLT cost microseconds each in a VM
		private const ulong IdleSpinTicks = 1000;

		// Interprocessor interrupts: a processor is asked to reschedule (and so to pass through the kernel), to flush its TLB, or to stop for a bugcheck
		public const int RescheduleVector = 0xF0;
		public const int FlushVector = 0xF1;
		public const int FreezeVector = 0xF2;

		// The kernel lock: the processor holding it, or -1; taken with interrupts off, recursively, by every Lock() in the kernel
		private static int s_lockOwner = -1;

		// One TLB shootdown at a time: the root being flushed, whether processors holding it should drop it for the kernel's, and how many have yet to answer
		private static int s_flushLock;
		private static ulong s_flushRoot;
		private static bool s_flushEvict;
		private static int s_flushPending;

		private static int s_readyTotal;
		private static KThread s_sleeping;
		private static KThread s_dead;
		private static KEvent s_reap;
		private static bool s_running;

		public static KThread Current => KProcessor.CurrentThread;

		public static ulong Ticks { get; private set; }

		public static int ThreadCount { get; private set; }

		// Milliseconds since the partition started, from the reference TSC rather than the tick count
		public static ulong UptimeMs => HyperV.ReferenceTime() / 10_000;

		public static unsafe void Initialize()
		{
			KProcessor cpu = KProcessor.Current;
			cpu.SetRunning(KThread.ForCurrent("boot"));
			cpu.Running.OnProcessor = 1;
			ThreadCount = 1;
			cpu.Idle = KThread.Create("idle", &IdleLoop, null);
			cpu.Idle.IsIdle = true;
			s_reap = new KEvent(false);
			Start("reaper", &ReaperLoop, null);
			Interrupts.Register(RescheduleVector, &RescheduleInterrupt);
			Interrupts.Register(FlushVector, &FlushInterrupt);
			Interrupts.Register(FreezeVector, &FreezeInterrupt);
			HyperV.StartTimer(HyperV.TicksPerSecond / TickHz, &TimerInterrupt);
			s_running = true;
			Cpu.EnableInterrupts();
		}

		public static unsafe KThread Start(string name, delegate*<void*, void> entry, void* argument)
		{
			KThread thread = KThread.Create(name, entry, argument);
			ulong flags = Lock();
			Admit(thread);
			Unlock(flags);
			return thread;
		}

		// Queues a newly created thread; interrupts must be off
		internal static void Admit(KThread thread)
		{
			ThreadCount++;
			MakeReady(thread);
		}

		public static void Yield()
		{
			ulong flags = Lock();
			MakeReady(Current, false);
			Switch();
			Unlock(flags);
		}

		public static void Sleep(ulong milliseconds)
		{
			ulong flags = Lock();
			KThread current = Current;
			if (Ending(current))
			{
				Unlock(flags);
				return;
			}
			current.WakeTime = UptimeMs + milliseconds;
			current.State = ThreadState.Waiting;
			AddTimer(current);
			Switch();
			Unlock(flags);
		}

		// The thread joins the dead list only once the next thread on this processor has taken over (FinishSwitch), since this stack is in use until then
		[System.Diagnostics.DoesNotReturn]
		public static void Exit()
		{
			Lock();
			KThread current = Current;
			current.State = ThreadState.Terminated;
			ThreadCount--;
			Switch();
			Cpu.HaltForever();
		}

		// Blocks the current thread until a wait block wakes it or the timeout passes; the kernel lock must be held
		internal static void Block(ulong timeoutMs)
		{
			KThread current = Current;
			// A thread of an ending process gives way once in place of waiting, and its wait reports a timeout: what it waits for may be another thread's to give
			if (Ending(current))
			{
				current.InWait = false;
				MakeReady(current, false);
				Switch();
				return;
			}
			current.State = ThreadState.Waiting;
			if (timeoutMs != ulong.MaxValue)
			{
				current.WakeTime = UptimeMs + timeoutMs;
				AddTimer(current);
			}
			Switch();
		}

		// Terminate wakes the threads already in a wait, under the kernel lock; one that reaches its wait after that must not start it, or nothing would ever wake it and the process would never finish ending
		private static bool Ending(KThread thread) => thread.Owner is KUserThread user && user.Process.Exiting;

		// Wakes a waiting or sleeping thread so it notices its process is ending; its wait reports a timeout; one running elsewhere is made to enter the kernel
		public static void Interrupt(KThread thread)
		{
			ulong flags = Lock();
			if (thread.State == ThreadState.Waiting)
			{
				thread.InWait = false;
				thread.WaitIndex = -1;
				Wake(thread);
			}
			else
			{
				Kick(thread);
			}
			Unlock(flags);
		}

		// Interrupts a thread running on another processor, so it passes through the kernel's return-to-user checks; the kernel lock must be held
		internal static void Kick(KThread thread)
		{
			if (thread.State == ThreadState.Running && thread.Processor != KProcessor.Current.Index)
				HyperV.SendIpi(RescheduleVector, 1UL << (int)KProcessor.At(thread.Processor).ApicId);
		}

		// Every processor whose current tables are root flushes its TLB, or loads the kernel's instead when evicting, and this returns once they all have
		// Interrupts must be on: the answers come as interrupts, and this processor may be in the mask itself
		internal static void FlushOthers(ulong root, bool evict)
		{
			if (KProcessor.Count == 1)
				return;
			if ((Cpu.ReadFlags() & 0x200) == 0)
				System.Environment.FailFast("FAILFAST: a TLB shootdown with interrupts off");
			while (Interlocked.CompareExchange(ref s_flushLock, 1, 0) != 0)
				Cpu.Pause();
			ulong mask = 0;
			int pending = 0;
			ulong flags = Lock();
			KProcessor me = KProcessor.Current;
			for (int i = 0; i < KProcessor.Count; i++)
			{
				KProcessor processor = KProcessor.At(i);
				if (processor == me)
				{
					if (me.Cr3 == root)
					{
						if (evict)
							me.Cr3 = KernelSpace.Root;
						Cpu.WriteCr3(me.Cr3);
					}
				}
				else if (processor.Cr3 == root)
				{
					mask |= 1UL << (int)processor.ApicId;
					pending++;
				}
			}
			Unlock(flags);
			if (mask != 0)
			{
				s_flushRoot = root;
				s_flushEvict = evict;
				Volatile.Write(ref s_flushPending, pending);
				HyperV.SendIpi(FlushVector, mask);
				while (Volatile.Read(ref s_flushPending) > 0)
					Cpu.Pause();
			}
			Volatile.Write(ref s_flushLock, 0);
		}

		// Every other processor takes an interrupt, which drains its store buffer, before this returns: FlushProcessWriteBuffers, for a handshake that stores on one side and loads on the other
		public static void SerializeOthers()
		{
			if (KProcessor.Count == 1)
				return;
			if ((Cpu.ReadFlags() & 0x200) == 0)
				System.Environment.FailFast("FAILFAST: a write buffer flush with interrupts off");
			while (Interlocked.CompareExchange(ref s_flushLock, 1, 0) != 0)
				Cpu.Pause();
			ulong mask = 0;
			int pending = 0;
			ulong flags = Lock();
			KProcessor me = KProcessor.Current;
			for (int i = 0; i < KProcessor.Count; i++)
			{
				KProcessor processor = KProcessor.At(i);
				if (processor != me)
				{
					mask |= 1UL << (int)processor.ApicId;
					pending++;
				}
			}
			Unlock(flags);
			if (mask != 0)
			{
				// No processor holds root 0, so the handler only answers
				s_flushRoot = 0;
				s_flushEvict = false;
				Volatile.Write(ref s_flushPending, pending);
				HyperV.SendIpi(FlushVector, mask);
				while (Volatile.Read(ref s_flushPending) > 0)
					Cpu.Pause();
			}
			Volatile.Write(ref s_flushLock, 0);
		}

		// Stops every other processor where it is, for a bugcheck
		public static void FreezeOthers()
		{
			if (KProcessor.Ready && KProcessor.Count > 1)
				HyperV.SendIpi(FreezeVector, KProcessor.OthersMask());
		}

		private static unsafe void RescheduleInterrupt(InterruptFrame* frame)
		{
			HyperV.EndOfInterrupt();
			KProcessor.Current.Reschedules++;
			Preempt();
		}

		private static unsafe void FlushInterrupt(InterruptFrame* frame)
		{
			HyperV.EndOfInterrupt();
			KProcessor cpu = KProcessor.Current;
			cpu.Flushes++;
			if (cpu.Cr3 == s_flushRoot)
			{
				if (s_flushEvict)
					cpu.Cr3 = KernelSpace.Root;
				Cpu.WriteCr3(cpu.Cr3);
			}
			Interlocked.Decrement(ref s_flushPending);
		}

		private static unsafe void FreezeInterrupt(InterruptFrame* frame)
		{
			Cpu.HaltForever();
		}

		// For a bugcheck: every processor's thread, lock depth, tables and interrupt counts, and the kernel lock and shootdown state; straight to the serial port, no locks
		public static void DumpProcessors()
		{
			if (!KProcessor.Ready)
				return;
			Span<char> buffer = stackalloc char[200];
			for (int i = 0; i < KProcessor.Count; i++)
			{
				KProcessor processor = KProcessor.At(i);
				KThread thread = processor.Running;
				SpanWriter line = new SpanWriter(buffer);
				line.Append("  processor ");
				line.Append(i);
				line.Append(": running ");
				line.Append(thread == null ? "-" : thread.Name);
				line.Append('#');
				line.Append(thread == null ? 0 : thread.Id);
				line.Append(thread != null && thread.Owner is KUserThread user ? " of " : "");
				line.Append(thread != null && thread.Owner is KUserThread user2 ? user2.Process.Name : "");
				line.Append(", lock depth ");
				line.Append(processor.LockDepth);
				line.Append(", cr3 0x");
				line.AppendHex(processor.Cr3, 8);
				line.Append(", ticks ");
				line.Append(processor.Ticks);
				line.Append(", reschedules ");
				line.Append(processor.Reschedules);
				line.Append(", flushes ");
				line.Append(processor.Flushes);
				line.Append(", ready ");
				line.Append(processor.ReadyCount);
				Log.Serial(line.Written);
			}
			SpanWriter state = new SpanWriter(buffer);
			state.Append("  kernel lock owner ");
			state.Append(s_lockOwner);
			state.Append(", flush pending ");
			state.Append(s_flushPending);
			state.Append(" of root 0x");
			state.AppendHex(s_flushRoot, 8);
			state.Append(", ready threads ");
			state.Append(s_readyTotal);
			Log.Serial(state.Written);
		}

		// Loads the kernel's own page tables on this processor, before a process's are freed
		public static void UseKernelTables()
		{
			ulong flags = Lock();
			KProcessor cpu = KProcessor.Current;
			if (cpu.Cr3 != KernelSpace.Root)
			{
				cpu.Cr3 = KernelSpace.Root;
				Cpu.WriteCr3(cpu.Cr3);
			}
			Unlock(flags);
		}

		internal static void Wake(KThread thread)
		{
			RemoveTimer(thread);
			MakeReady(thread);
		}

		// Interrupts off, then the kernel lock unless this processor already holds it; before the boot processor exists, interrupts off is all there is
		internal static ulong Lock()
		{
			ulong flags = Cpu.ReadFlags();
			Cpu.DisableInterrupts();
			if (!KProcessor.Ready)
				return flags;
			KProcessor cpu = KProcessor.Current;
			if (cpu.LockDepth++ == 0)
			{
				while (Interlocked.CompareExchange(ref s_lockOwner, cpu.Index, -1) != -1)
					Cpu.Pause();
			}
			return flags;
		}

		internal static void Unlock(ulong flags)
		{
			if (KProcessor.Ready && --KProcessor.Current.LockDepth == 0)
				Volatile.Write(ref s_lockOwner, -1);
			if ((flags & 0x200) != 0)
				Cpu.EnableInterrupts();
		}

		private static unsafe void TimerInterrupt(InterruptFrame* frame)
		{
			// Acknowledge first: switching away below would otherwise leave the timer in service until this thread runs again
			HyperV.EndOfInterrupt();
			if (!s_running)
				return;
			ulong flags = Lock();
			KProcessor.Current.Ticks++;
			KProcessor.Current.Running.RunTicks++;
			if (KProcessor.Current.Index == 0)
				Ticks++;

			SharedUserData.Update();
			ulong now = UptimeMs;
			while (s_sleeping != null && s_sleeping.WakeTime <= now)
			{
				KThread thread = s_sleeping;
				s_sleeping = thread.Next;
				thread.Next = null;
				// A timed-out waiter keeps its blocks until it runs; InWait = false stops signals from waking it twice
				thread.InWait = false;
				MakeReady(thread);
			}

			if (HasWork())
			{
				MakeReady(Current, false);
				Switch();
			}
			Unlock(flags);
		}

		// At the end of a device interrupt whose handler woke a thread: it runs now, as it would after a tick, rather than up to a tick later
		internal static void Preempt()
		{
			if (!s_running)
				return;
			ulong flags = Lock();
			if (HasWork())
			{
				MakeReady(Current, false);
				Switch();
			}
			Unlock(flags);
		}

		// This processor has something to run besides what it is running: its own queue, or, when idle, anyone's
		private static bool HasWork()
		{
			KProcessor cpu = KProcessor.Current;
			return cpu.ReadyCount != 0 || (cpu.Running.IsIdle && s_readyTotal != 0);
		}

		// Requeuing the thread that is running (a tick, a yield) keeps it on this processor; a thread that becomes runnable goes to the processor chosen for it, woken if idle
		private static void MakeReady(KThread thread, bool wake = true)
		{
			if (thread.IsIdle)
				return;
			if (wake && thread.State == ThreadState.Running)
				System.Environment.FailFast("FAILFAST: waking a running thread");
			thread.State = ThreadState.Ready;
			KProcessor target = wake ? ChooseProcessor(thread) : KProcessor.Current;
			Enqueue(target, thread);
			// A polling idle processor sees the queue by itself; the enqueue must be visible before its spinning flag is read (it fences the other way round)
			Interlocked.MemoryBarrier();
			if (wake && target != KProcessor.Current && target.Running != null && target.Running.IsIdle && Volatile.Read(ref target.IdleSpinning) == 0)
				HyperV.SendIpi(RescheduleVector, 1UL << (int)target.ApicId);
		}

		// The processor the thread last ran on when it is idle, for its caches; otherwise any idle one; otherwise the shortest queue, its own on a tie
		private static KProcessor ChooseProcessor(KThread thread)
		{
			KProcessor last = KProcessor.At(thread.Processor);
			if (last.Running != null && last.Running.IsIdle)
				return last;
			KProcessor best = last;
			for (int i = 0; i < KProcessor.Count; i++)
			{
				KProcessor processor = KProcessor.At(i);
				if (processor.Running != null && processor.Running.IsIdle)
					return processor;
				if (processor.ReadyCount < best.ReadyCount)
					best = processor;
			}
			return best;
		}

		private static void Enqueue(KProcessor processor, KThread thread)
		{
			if (thread.Queued)
				System.Environment.FailFast("FAILFAST: a thread enqueued twice");
			if (thread.IsIdle)
				System.Environment.FailFast("FAILFAST: an idle thread enqueued");
			thread.Queued = true;
			thread.Next = null;
			if (processor.ReadyTail == null)
				processor.ReadyHead = thread;
			else
				processor.ReadyTail.Next = thread;
			processor.ReadyTail = thread;
			processor.ReadyCount++;
			s_readyTotal++;
		}

		private static KThread Dequeue(KProcessor processor)
		{
			KThread thread = processor.ReadyHead;
			if (thread == null)
				return null;
			if (!thread.Queued || thread.State != ThreadState.Ready)
				System.Environment.FailFast("FAILFAST: a dequeued thread that was not queued and ready");
			thread.Queued = false;
			processor.ReadyHead = thread.Next;
			if (processor.ReadyHead == null)
				processor.ReadyTail = null;
			thread.Next = null;
			processor.ReadyCount--;
			s_readyTotal--;
			return thread;
		}

		// The head of the longest queue elsewhere, for a processor with nothing of its own to run
		private static KThread Steal(KProcessor self)
		{
			KProcessor richest = null;
			for (int i = 0; i < KProcessor.Count; i++)
			{
				KProcessor processor = KProcessor.At(i);
				if (processor != self && processor.ReadyCount > (richest == null ? 0 : richest.ReadyCount))
					richest = processor;
			}
			return richest == null ? null : Dequeue(richest);
		}

		// The kernel lock must be held; resumes whichever thread is next on this processor, possibly the current one
		// The lock depth goes with the thread: the one switched in continues at its own depth, and a depth of 0 releases the lock (FinishSwitch)
		private static unsafe void Switch()
		{
			KProcessor cpu = KProcessor.Current;
			KThread previous = cpu.Running;
			KThread next = Dequeue(cpu) ?? Steal(cpu);
			if (next == null)
				next = previous.State == ThreadState.Running ? previous : cpu.Idle;

			next.State = ThreadState.Running;
			if (next == previous)
				return;
			if (next.Queued)
				System.Environment.FailFast("FAILFAST: switching to a thread still on a queue");
			for (int i = 0; i < KProcessor.Count; i++)
			{
				if (KProcessor.At(i).Running == next)
					System.Environment.FailFast("FAILFAST: switching to a thread another processor is running");
			}

			// The thread may still be mid-switch on another processor, its registers not yet saved; its successor there clears the flag (FinishSwitch)
			while (Volatile.Read(ref next.OnProcessor) != 0)
				Cpu.Pause();
			next.OnProcessor = 1;
			next.Processor = cpu.Index;
			cpu.SetRunning(next);
			cpu.Previous = previous;
			previous.LockDepth = cpu.LockDepth;
			cpu.LockDepth = next.LockDepth;
			Enter(cpu, next);
			fixed (ulong* save = &previous.SavedRsp)
				PhxSwitchContext(save, next.SavedRsp);
			FinishSwitch();
		}

		// The first thing a thread does on being switched in, here or in PhxThreadStart: hands the previous thread on, and lets the lock go if it holds no depth of it
		private static void FinishSwitch()
		{
			KProcessor cpu = KProcessor.Current;
			bool held = cpu.LockDepth > 0;
			if (!held)
				cpu.LockDepth = 1;
			KThread previous = cpu.Previous;
			cpu.Previous = null;
			if (previous != null)
			{
				if (previous.State == ThreadState.Terminated)
				{
					previous.Next = s_dead;
					s_dead = previous;
					s_reap.Signal();
				}
				Volatile.Write(ref previous.OnProcessor, 0);
			}
			if (!held)
			{
				cpu.LockDepth = 0;
				Volatile.Write(ref s_lockOwner, -1);
			}
		}

		[RuntimeExport("KiThreadStarted")]
		private static void ThreadStarted() => FinishSwitch();

		// Per-thread CPU state: the kernel stack for entries from ring 3, and for user threads their address space, GS base and the processor noted in the TEB
		private static unsafe void Enter(KProcessor cpu, KThread next)
		{
			if (next.StackPhysical != 0)
				SystemCalls.SetKernelStack(next.StackTop);
			if (next.Owner is KUserThread user)
			{
				if (cpu.Cr3 != user.Process.Root)
				{
					cpu.Cr3 = user.Process.Root;
					Cpu.WriteCr3(cpu.Cr3);
				}
				Cpu.WriteMsr(SystemCalls.KernelGsBaseMsr, user.Teb);
				if (user.TebPhysical != 0)
					*(uint*)BootInfo.ToVirtual(user.TebPhysical + (ulong)Teb.CurrentProcessor) = (uint)cpu.Index;
			}
		}

		private static void AddTimer(KThread thread)
		{
			if (s_sleeping == null || thread.WakeTime < s_sleeping.WakeTime)
			{
				thread.Next = s_sleeping;
				s_sleeping = thread;
				return;
			}
			KThread at = s_sleeping;
			while (at.Next != null && at.Next.WakeTime <= thread.WakeTime)
				at = at.Next;
			thread.Next = at.Next;
			at.Next = thread;
		}

		private static void RemoveTimer(KThread thread)
		{
			if (s_sleeping == thread)
			{
				s_sleeping = thread.Next;
				thread.Next = null;
				return;
			}
			for (KThread at = s_sleeping; at != null; at = at.Next)
			{
				if (at.Next == thread)
				{
					at.Next = thread.Next;
					thread.Next = null;
					return;
				}
			}
		}

		// Polls for work a while before halting: a wake-up during the poll costs neither an IPI nor an exit from HLT
		private static unsafe void IdleLoop(void* argument)
		{
			KProcessor cpu = KProcessor.Current;
			while (true)
			{
				Volatile.Write(ref cpu.IdleSpinning, 1);
				ulong until = HyperV.ReferenceTime() + IdleSpinTicks;
				bool ran = false;
				while (!ran && HyperV.ReferenceTime() < until)
				{
					if (Volatile.Read(ref s_readyTotal) != 0)
					{
						ulong flags = Lock();
						if (HasWork())
						{
							Switch();
							ran = true;
						}
						Unlock(flags);
					}
					Cpu.Pause();
				}
				Volatile.Write(ref cpu.IdleSpinning, 0);
				Interlocked.MemoryBarrier();
				if (!ran && Volatile.Read(ref s_readyTotal) == 0)
					PhxHalt();
			}
		}

		// Frees dead threads' stacks from a thread context, never from the timer interrupt (MetalOS's reaper)
		private static unsafe void ReaperLoop(void* argument)
		{
			while (true)
			{
				s_reap.Wait();
				ulong flags = Lock();
				KThread dead = s_dead;
				s_dead = null;
				Unlock(flags);
				while (dead != null)
				{
					KThread next = dead.Next;
					dead.FreeStack();
					if (dead.Owner is KUserThread user)
						user.Exited();
					else
						Mm.Heap.Free(dead);
					dead = next;
				}
			}
		}

		[RuntimeImport("*", "PhxSwitchContext")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern unsafe void PhxSwitchContext(ulong* saveRsp, ulong loadRsp);

		[RuntimeImport("*", "PhxHalt")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern void PhxHalt();
	}
}
