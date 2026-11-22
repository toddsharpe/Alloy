using System;
using Alloy.Abi;

namespace Alloy.Sdk
{
	// Processes that share this one's address space (StartFlags.JoinDomain), and the memory they hand each other by address
	public static class Domain
	{
		// Starts a program in this process's address space; a handle, or a negative error (AccessDenied unless both images are domain-safe)
		public static long Start(string commandLine, ulong argument = 0)
		{
			StartInfo info = default;
			info.Flags = StartFlags.JoinDomain;
			return Kernel.CreateProcess(commandLine, argument, info);
		}

		// Memory another process in the domain handed over by address; the range must be committed, so a stale address throws instead of faulting
		public static unsafe Memory<byte> View(ulong address, int length)
		{
			if (length < 0 || !IsCommitted(address, (ulong)length))
				throw new ArgumentException("The range is not committed memory in this address space");
			return new MappedMemory<byte>((void*)address, length).Memory;
		}

		private static unsafe bool IsCommitted(ulong address, ulong length)
		{
			ulong end = address + length;
			while (address < end)
			{
				MemoryBasicInformation info;
				if (SystemCall.Invoke(Syscall.VirtualQuery, address, (ulong)&info) < 0 || info.State != Memory.Commit || info.Protect == Memory.NoAccess)
					return false;
				address = info.BaseAddress + info.RegionSize;
			}
			return true;
		}
	}
}
