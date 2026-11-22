using System;
using System.Runtime.InteropServices;
using System.Text;
using Alloy.Abi;
using Alloy.Sdk;

namespace Alloy.Apps.DomainTest
{
	// Two copies of this image in one address space: the parent starts the child in its own domain and they talk through a plain pinned buffer, no IPC
	// Then a program that isn't domain-safe (crash, built with unsafe code) must be refused
	internal static class Program
	{
		private const string Greeting = "parent";
		private const string Reply = "child says hi";
		private const int ReplyOffset = 64;
		private const int BaseOffset = 128;
		private const int ChildExit = 7;

		private static int Main() => Kernel.ProcessArgument == 0 ? Parent() : Child(Kernel.ProcessArgument);

		private static int Parent()
		{
			byte[] buffer = GC.AllocateArray<byte>(4096, pinned: true);
			Encoding.ASCII.GetBytes(Greeting, buffer);
			ulong address = (ulong)GCHandle.Alloc(buffer, GCHandleType.Pinned).AddrOfPinnedObject();
			Console.WriteLine($"parent: image at 0x{Kernel.ImageBase:X}, buffer at 0x{address:X}");
			long child = Domain.Start("domaintest", address);
			if (child < 0)
			{
				Console.WriteLine($"parent: Domain.Start failed ({child})");
				return 1;
			}
			Kernel.Wait(child);
			long exit = Kernel.ExitCode(child);
			Kernel.Close(child);
			string reply = Encoding.ASCII.GetString(buffer, ReplyOffset, Reply.Length);
			ulong childBase = BitConverter.ToUInt64(buffer, BaseOffset);
			Console.WriteLine($"parent: child exited {exit}, wrote \"{reply}\" into my buffer, its image at 0x{childBase:X}");
			bool pass = exit == ChildExit && reply == Reply && childBase != 0 && childBase != Kernel.ImageBase;

			long refused = Domain.Start("crash");
			Console.WriteLine(refused < 0 ? $"parent: crash was refused a place in the domain ({(SyscallError)(-refused)})" : "parent: crash joined the domain, which it must not");
			if (refused >= 0)
			{
				Kernel.Wait(refused);
				Kernel.Close(refused);
			}
			pass &= refused == -(long)SyscallError.AccessDenied;

			Console.WriteLine(pass ? "domaintest: PASS" : "domaintest: FAIL");
			return pass ? 0 : 1;
		}

		// The argument is the parent's buffer, readable directly because both images share the address space
		private static int Child(ulong address)
		{
			Span<byte> buffer = Domain.View(address, 4096).Span;
			string greeting = Encoding.ASCII.GetString(buffer.Slice(0, Greeting.Length));
			Console.WriteLine($"child: image at 0x{Kernel.ImageBase:X}, read \"{greeting}\" from the parent's buffer at 0x{address:X}");
			Encoding.ASCII.GetBytes(Reply, buffer.Slice(ReplyOffset));
			BitConverter.TryWriteBytes(buffer.Slice(BaseOffset), Kernel.ImageBase);
			return greeting == Greeting ? ChildExit : 2;
		}
	}
}
