using System;
using System.Runtime.CompilerServices;
using System.Text;
using Alloy.Abi;
using Alloy.Sdk;

namespace Alloy.Apps.DomainTest
{
	// Two copies of this image in one address space: the parent starts the child in its own domain and they talk through a plain pinned buffer, no IPC
	internal static class Program
	{
		private const string Greeting = "parent";
		private const string Reply = "child says hi";
		private const int ReplyOffset = 64;
		private const int BaseOffset = 128;
		private const int ChildExit = 7;

		private static int Main() => Kernel.ProcessArgument == 0 ? Parent() : Child(Kernel.ProcessArgument);

		private static unsafe int Parent()
		{
			byte[] buffer = GC.AllocateArray<byte>(4096, pinned: true);
			Encoding.ASCII.GetBytes(Greeting, buffer);
			ulong address = (ulong)Unsafe.AsPointer(ref buffer[0]);
			Console.WriteLine($"parent: image at 0x{Kernel.ImageBase:X}, buffer at 0x{address:X}");
			StartInfo info = default;
			info.Flags = StartFlags.JoinDomain;
			long child = Kernel.CreateProcess("domaintest", address, info);
			if (child < 0)
			{
				Console.WriteLine($"parent: CreateProcess failed ({child})");
				return 1;
			}
			Kernel.Wait(child);
			long exit = Kernel.ExitCode(child);
			Kernel.Close(child);
			string reply = Encoding.ASCII.GetString(buffer, ReplyOffset, Reply.Length);
			ulong childBase = BitConverter.ToUInt64(buffer, BaseOffset);
			Console.WriteLine($"parent: child exited {exit}, wrote \"{reply}\" into my buffer, its image at 0x{childBase:X}");
			bool pass = exit == ChildExit && reply == Reply && childBase != 0 && childBase != Kernel.ImageBase;
			Console.WriteLine(pass ? "domaintest: PASS" : "domaintest: FAIL");
			return pass ? 0 : 1;
		}

		// The argument is the parent's buffer, readable directly because both images share the address space
		private static unsafe int Child(ulong address)
		{
			Span<byte> buffer = new Span<byte>((void*)address, 4096);
			string greeting = Encoding.ASCII.GetString(buffer.Slice(0, Greeting.Length));
			Console.WriteLine($"child: image at 0x{Kernel.ImageBase:X}, read \"{greeting}\" from the parent's buffer at 0x{address:X}");
			Encoding.ASCII.GetBytes(Reply, buffer.Slice(ReplyOffset));
			BitConverter.TryWriteBytes(buffer.Slice(BaseOffset), Kernel.ImageBase);
			return greeting == Greeting ? ChildExit : 2;
		}
	}
}
