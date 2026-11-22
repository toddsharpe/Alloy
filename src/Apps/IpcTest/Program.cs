using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Alloy.Abi;
using Alloy.Sdk;

namespace Alloy.Apps.IpcTest
{
	// Client and servers in one image, told apart by the argument: 1 echoes over ports from its own address space, 2 from inside the client's domain,
	// and a buffer address makes the server answer through that buffer alone, with no kernel in the data path
	internal static class Program
	{
		private const ulong Hello = 1;
		private const ulong Ping = 2;
		private const ulong Done = 3;
		private const int Rounds = 10000;
		private const int PageSize = 4096;

		// The shared buffer's words: a state (1 request, 2 reply, 3 finished) and the value echoed back plus one
		private const int State = 0;
		private const int Value = 1;

		private static int Main()
		{
			ulong argument = Kernel.ProcessArgument;
			if (argument == 1)
				return Server("echo");
			if (argument == 2)
				return Server("echo-domain");
			return argument >= 0x10000 ? BufferServer(argument) : Client();
		}

		private static int Server(string endpoint)
		{
			long requests = Port.Create();
			Endpoint.Register(endpoint, requests);
			long reply = 0;
			while (true)
			{
				long transferred = Port.Receive(requests, out IpcMessage message);
				if (message.Type == Hello)
				{
					// First message carries the client's reply port, the second its shared memory
					reply = transferred;
					Port.Receive(requests, out message);
				}
				if (message.Type == Ping)
				{
					message.Data[0]++;
					Port.Send(reply, message);
				}
				else if (message.Type == Done)
				{
					Span<byte> shared = SharedMemory.Map(transferred, PageSize).Span;
					int written = Encoding.ASCII.GetBytes("written by the echo server through shared memory", shared);
					shared[written] = 0;
					Port.Send(reply, message);
					return 0;
				}
			}
		}

		// Answers through the client's buffer: the two processes share the address space, so a word is the whole protocol
		private static int BufferServer(ulong address)
		{
			Memory<byte> buffer = Domain.View(address, 64);
			while (true)
			{
				Span<ulong> words = MemoryMarshal.Cast<byte, ulong>(buffer.Span);
				ulong state = Volatile.Read(ref words[State]);
				if (state == 3)
					return 0;
				if (state == 1)
				{
					words[Value]++;
					Volatile.Write(ref words[State], 2);
				}
				else
				{
					Kernel.Yield();
				}
			}
		}

		private static int Client()
		{
			long across = Domain.StartIsolated("bin/ipctest.exe", 1);
			double acrossUs = PingRounds("echo", across, out string text);

			long within = Domain.Start("bin/ipctest.exe", 2);
			if (within < 0)
			{
				Console.WriteLine($"ipctest: FAIL, the domain server would not start ({(SyscallError)(-within)})");
				return 1;
			}
			double withinUs = PingRounds("echo-domain", within, out _);

			DomainBuffer buffer = Domain.Allocate(64);
			long bufferServer = Domain.Start("bin/ipctest.exe", buffer.Address);
			Span<ulong> words = MemoryMarshal.Cast<byte, ulong>(buffer.Span);
			Stopwatch clock = Stopwatch.StartNew();
			for (int i = 0; i < Rounds; i++)
			{
				words[Value] = (ulong)i;
				Volatile.Write(ref words[State], 1);
				while (Volatile.Read(ref words[State]) != 2)
					Kernel.Yield();
				if (words[Value] != (ulong)i + 1)
				{
					Console.WriteLine("ipctest: FAIL, the buffer server returned the wrong value");
					return 1;
				}
			}
			double bufferUs = clock.Elapsed.TotalMicroseconds / Rounds;
			Volatile.Write(ref words[State], 3);
			Kernel.Wait(bufferServer);

			Console.WriteLine($"ipctest: a round trip over {Rounds}: {acrossUs:F1} us over ports across address spaces, {withinUs:F1} us over ports within one domain, {bufferUs:F1} us through a shared buffer within it");
			Console.WriteLine($"ipctest: shared memory says: {text}");
			return 0;
		}

		// Hello, Rounds pings, then Done with a shared section the server writes into; the microseconds one ping took
		private static double PingRounds(string endpoint, long server, out string text)
		{
			long requests = Endpoint.WaitFor(endpoint);
			long reply = Port.Create();
			IpcMessage message = default;
			message.Type = Hello;
			Port.Send(requests, message, reply);

			Stopwatch clock = Stopwatch.StartNew();
			for (int i = 0; i < Rounds; i++)
			{
				message.Type = Ping;
				message.Data[0] = (ulong)i;
				Port.Send(requests, message);
				Port.Receive(reply, out message);
				if (message.Data[0] != (ulong)i + 1)
					throw new InvalidOperationException("ipctest: the echo server returned the wrong value");
			}
			double elapsed = clock.Elapsed.TotalMicroseconds / Rounds;

			long section = SharedMemory.Create(PageSize);
			Memory<byte> shared = SharedMemory.Map(section, PageSize);
			message.Type = Done;
			Port.Send(requests, message, section);
			Port.Receive(reply, out message);
			Kernel.Wait(server);

			ReadOnlySpan<byte> written = shared.Span.Slice(0, 80);
			int length = written.IndexOf((byte)0);
			text = Encoding.ASCII.GetString(length < 0 ? written : written.Slice(0, length));
			return elapsed;
		}
	}
}
