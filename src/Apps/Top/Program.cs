using System;
using System.Text;
using Alloy.Abi;
using Alloy.Sdk;

namespace Alloy.Apps.Top
{
	// What each processor and each process is doing, redrawn every second: top [seconds] runs for 10 s unless told otherwise, since the shell has no Ctrl+C yet
	internal static class Program
	{
		private const int MaxProcesses = 64;
		private const int MaxProcessors = 64;
		private const int BarWidth = 20;
		private const int Rows = 16;

		private static int Main(string[] args)
		{
			int seconds = args.Length > 0 && int.TryParse(args[0], out int parsed) && parsed > 0 ? parsed : 10;
			ProcessorTimes[] before = new ProcessorTimes[MaxProcessors];
			ProcessorTimes[] after = new ProcessorTimes[MaxProcessors];
			ProcessEntry[] earlier = new ProcessEntry[MaxProcesses];
			ProcessEntry[] now = new ProcessEntry[MaxProcesses];
			int processors = Kernel.ReadProcessorTimes(before);
			int earlierCount = Kernel.ListProcesses(earlier);
			if (processors <= 0 || earlierCount < 0)
			{
				Console.WriteLine("top: the kernel would not say");
				return 1;
			}

			StringBuilder screen = new StringBuilder();
			for (int second = 1; second <= seconds; second++)
			{
				Kernel.Sleep(1000);
				processors = Kernel.ReadProcessorTimes(after);
				int count = Kernel.ListProcesses(now);
				screen.Clear();
				screen.Append('\f');
				screen.Append($"top: {processors} processor(s), {count} process(es), {second}/{seconds} s\n");

				// Each processor: the ticks since last time that did not find it idle
				ulong elapsed = 0;
				for (int i = 0; i < processors; i++)
				{
					ulong ticks = after[i].Ticks - before[i].Ticks;
					ulong idle = Math.Min(after[i].IdleTicks - before[i].IdleTicks, ticks);
					elapsed += ticks;
					int percent = ticks == 0 ? 0 : (int)((ticks - idle) * 100 / ticks);
					screen.Append($"  cpu{i} [{Bar(percent)}] {percent,3}%\n");
				}

				// Each process: its share of one processor over the interval, as top shows it, so several threads can pass 100
				ulong perProcessor = processors == 0 ? 1 : Math.Max(elapsed / (ulong)processors, 1);
				Span<ulong> deltas = stackalloc ulong[MaxProcesses];
				Span<int> order = stackalloc int[MaxProcesses];
				for (int i = 0; i < count; i++)
				{
					deltas[i] = now[i].CpuTicks - Previous(earlier, earlierCount, now[i].Id, now[i].CpuTicks);
					order[i] = i;
				}
				for (int i = 1; i < count; i++)
				{
					int item = order[i];
					int j = i - 1;
					while (j >= 0 && deltas[order[j]] < deltas[item])
					{
						order[j + 1] = order[j];
						j--;
					}
					order[j + 1] = item;
				}
				screen.Append($"\n{"NAME",-20} {"ID",5} {"CPU%",6} {"CPU(s)",8} {"VIRT(KB)",10} {"THREADS",8}\n");
				for (int i = 0; i < count && i < Rows; i++)
				{
					ref ProcessEntry process = ref now[order[i]];
					double percent = deltas[order[i]] * 100.0 / perProcessor;
					screen.Append($"{Kernel.Name(in process),-20} {process.Id,5} {percent,6:F1} {process.CpuTicks / 1000.0,8:F1} {process.VirtualSize / 1024,10} {process.Threads,8}\n");
				}
				Console.Write(screen.ToString());

				(before, after) = (after, before);
				(earlier, now) = (now, earlier);
				earlierCount = count;
			}
			return 0;
		}

		// The process's ticks last time, or its current ticks if it is new so it starts at zero
		private static ulong Previous(ProcessEntry[] earlier, int count, uint id, ulong fallback)
		{
			for (int i = 0; i < count; i++)
			{
				if (earlier[i].Id == id)
					return earlier[i].CpuTicks;
			}
			return fallback;
		}

		private static string Bar(int percent) => new string('#', Math.Clamp(percent * BarWidth / 100, 0, BarWidth)).PadRight(BarWidth);
	}
}
