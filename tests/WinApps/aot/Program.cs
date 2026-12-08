// A stock .NET program for Windows: collections, formatting, exceptions, threads, tasks and the garbage collector, and an exit code
using System.Globalization;
using System.Text;

Console.WriteLine($"Hello from .NET {Environment.Version.Major}, {(Environment.Is64BitProcess ? 64 : 32)}-bit, {args.Length} arguments: {string.Join("|", args)}");

var numbers = new List<int> { 5, 3, 9, 1, 7 };
numbers.Sort();
Console.WriteLine($"{string.Join(" ", numbers)} sum {numbers.Sum()} max {numbers.Max()}");

var counts = new Dictionary<string, int>();
foreach (string word in "the quick brown fox jumps over the lazy dog the end".Split(' '))
	counts[word] = counts.GetValueOrDefault(word) + 1;
Console.WriteLine(string.Join(", ", counts.Where(pair => pair.Value > 1).Select(pair => $"{pair.Key}={pair.Value}")));

Console.WriteLine(string.Create(CultureInfo.InvariantCulture, $"{Math.PI:F6} {1234567.891:N2} {255:X4} {0.1 + 0.2:R} {long.MaxValue} {1e100}"));

try
{
	int[] empty = [];
	Console.WriteLine(empty[numbers.Count]);
}
catch (IndexOutOfRangeException e)
{
	Console.WriteLine($"caught {e.GetType().Name}");
}

try
{
	throw new InvalidOperationException("thrown and caught");
}
catch (Exception e)
{
	Console.WriteLine(e.Message);
}

var builder = new StringBuilder();
for (int i = 0; i < 10; i++)
	builder.Append(i * i).Append(' ');
Console.WriteLine(builder.ToString().TrimEnd());

long total = 0;
var threads = new Thread[4];
for (int i = 0; i < threads.Length; i++)
{
	int id = i;
	threads[i] = new Thread(() =>
	{
		for (int j = 0; j < 100000; j++)
			Interlocked.Add(ref total, id + 1);
	});
	threads[i].Start();
}
foreach (Thread thread in threads)
	thread.Join();
Console.WriteLine($"threads {total}");

var garbage = new List<byte[]>();
for (int i = 0; i < 200; i++)
{
	garbage.Add(new byte[100_000]);
	if (garbage.Count > 20)
		garbage.RemoveAt(0);
}
GC.Collect();
Console.WriteLine($"collected {GC.CollectionCount(0) > 0} kept {garbage.Count}");

Console.WriteLine(new DateTime(2026, 2, 15, 13, 7, 9, DateTimeKind.Utc).ToString("yyyy-MM-dd HH:mm:ss dddd", CultureInfo.InvariantCulture));
Task<int> task = Task.Run(() => 6 * 7);
Console.WriteLine($"task {task.Result}");

long squares = 0;
Parallel.For(0, 1000, i => Interlocked.Add(ref squares, (long)i * i));
var watch = System.Diagnostics.Stopwatch.StartNew();
await Task.Delay(50);
Console.WriteLine($"parallel {squares} delayed {watch.ElapsedMilliseconds >= 40}");

using var gate = new SemaphoreSlim(0);
int ticks = 0;
using (var timer = new Timer(_ => { if (Interlocked.Increment(ref ticks) == 3) gate.Release(); }, null, 10, 10))
	Console.WriteLine($"timer {await gate.WaitAsync(5000)}");

var queue = new System.Collections.Concurrent.BlockingCollection<int>(4);
Task producer = Task.Run(() =>
{
	for (int i = 1; i <= 100; i++)
		queue.Add(i);
	queue.CompleteAdding();
});
Console.WriteLine($"queue {queue.GetConsumingEnumerable().Sum()}");
await producer;
Console.Error.WriteLine("to stderr");
return 5;
