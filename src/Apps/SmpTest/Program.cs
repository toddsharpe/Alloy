using System;
using System.Diagnostics;
using System.Text;
using System.Threading;
using Alloy.Sdk;

namespace Alloy.Apps.SmpTest
{
	// How many processors ring 3 sees and whether they really run at once: one thread's work rate, then one thread per processor, each noting where it ran
	internal static class Program
	{
		private const int Seconds = 2;

		private static int Main()
		{
			int processors = Environment.ProcessorCount;
			Console.WriteLine($"smptest: {processors} processor(s), this thread on {Thread.GetCurrentProcessorId()}");
			double single = Measure(1, out int[] _);
			double all = Measure(processors, out int[] seen);
			double speedup = all / single;

			StringBuilder where = new StringBuilder();
			for (int i = 0; i < seen.Length; i++)
				where.Append($" {i}:{seen[i]}");
			Console.WriteLine($"smptest: 1 thread {single:F0} M ops/s, {processors} threads {all:F0} M ops/s, speedup {speedup:F2}x; samples per processor:{where}");

			// Kernel-bound work: a yield and an event created and closed per step, which take the kernel's locks rather than the ALU
			double kernelSingle = MeasureKernel(1);
			double kernelAll = MeasureKernel(processors);
			Console.WriteLine($"smptest: kernel: 1 thread {kernelSingle:F0} k steps/s, {processors} threads {kernelAll:F0} k steps/s, speedup {kernelAll / kernelSingle:F2}x");

			bool pass = processors == 1 ? true : speedup > 1.5 && CountSeen(seen) > 1;
			Console.WriteLine(pass ? "smptest: PASS" : "smptest: FAIL");
			return pass ? 0 : 1;
		}

		// Thousands of kernel steps per second over all threads
		private static double MeasureKernel(int threads)
		{
			long[] counts = new long[threads];
			Thread[] workers = new Thread[threads];
			Stopwatch clock = Stopwatch.StartNew();
			for (int t = 0; t < threads; t++)
			{
				int index = t;
				workers[t] = new Thread(() =>
				{
					long count = 0;
					while (clock.ElapsedMilliseconds < Seconds * 1000)
					{
						for (int i = 0; i < 100; i++)
						{
							Kernel.Yield();
							long handle = Event.Create();
							if (handle > 0)
								Kernel.Close(handle);
						}
						count += 100;
					}
					counts[index] = count;
				});
				workers[t].Start();
			}
			foreach (Thread worker in workers)
				worker.Join();
			double elapsed = clock.Elapsed.TotalSeconds;
			long total = 0;
			foreach (long count in counts)
				total += count;
			return total / elapsed / 1000;
		}

		// Millions of operations per second over all threads, and how many samples each processor took
		private static double Measure(int threads, out int[] seen)
		{
			int[] samples = new int[Math.Max(Environment.ProcessorCount, 1)];
			long[] counts = new long[threads];
			Thread[] workers = new Thread[threads];
			Stopwatch clock = Stopwatch.StartNew();
			for (int t = 0; t < threads; t++)
			{
				int index = t;
				workers[t] = new Thread(() =>
				{
					long count = 0;
					ulong x = 1;
					while (clock.ElapsedMilliseconds < Seconds * 1000)
					{
						for (int i = 0; i < 1_000_000; i++)
							x = x * 6364136223846793005UL + 1442695040888963407UL;
						count += 1_000_000;
						int processor = Thread.GetCurrentProcessorId();
						if (processor >= 0 && processor < samples.Length)
							Interlocked.Increment(ref samples[processor]);
					}
					counts[index] = count + (long)(x & 1);
				});
				workers[t].Start();
			}
			foreach (Thread worker in workers)
				worker.Join();
			double elapsed = clock.Elapsed.TotalSeconds;
			long total = 0;
			foreach (long count in counts)
				total += count;
			seen = samples;
			return total / elapsed / 1_000_000;
		}

		private static int CountSeen(int[] seen)
		{
			int count = 0;
			foreach (int samples in seen)
				count += samples > 0 ? 1 : 0;
			return count;
		}
	}
}
