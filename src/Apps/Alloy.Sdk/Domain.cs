using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Alloy.Abi;

namespace Alloy.Sdk
{
	// Processes that share this one's address space (StartFlags.JoinDomain), and the memory they hand each other by address
	public static class Domain
	{
		// A new, empty domain; a handle, or a negative error
		public static long Create() => SystemCall.Invoke(Syscall.CreateDomain);

		// Makes a domain the one every plain CreateProcess of a domain-safe image goes to, system wide; init's call
		public static long SetDefault(long domain) => SystemCall.Invoke(Syscall.SetDefaultDomain, (ulong)domain);

		// Starts a program in this process's address space; a handle, or a negative error (AccessDenied unless both images are domain-safe)
		public static long Start(string commandLine, ulong argument = 0)
		{
			StartInfo info = default;
			info.Flags = StartFlags.JoinDomain;
			return Kernel.CreateProcess(commandLine, argument, info);
		}

		// Starts a program in the given domain; AccessDenied if the image isn't domain-safe
		public static long StartIn(long domain, string commandLine, ulong argument = 0)
		{
			StartInfo info = default;
			info.Domain = (ulong)domain;
			return Kernel.CreateProcess(commandLine, argument, info);
		}

		// Starts a program in an address space of its own, whatever the default domain is
		public static long StartIsolated(string commandLine, ulong argument = 0)
		{
			StartInfo info = default;
			info.Flags = StartFlags.Isolate;
			return Kernel.CreateProcess(commandLine, argument, info);
		}

		// A buffer whose address stays valid for this process's life, to hand to another process in the domain by value in a message
		public static DomainBuffer Allocate(int length) => new DomainBuffer(length);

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

	// A pinned array and its address: the sender keeps the object alive, the receiver reaches it through Domain.View
	public sealed class DomainBuffer
	{
		private readonly byte[] _array;

		internal unsafe DomainBuffer(int length)
		{
			_array = GC.AllocateArray<byte>(length, pinned: true);
			Address = (ulong)Unsafe.AsPointer(ref MemoryMarshal.GetArrayDataReference(_array));
		}

		public ulong Address { get; }

		public Memory<byte> Memory => _array;

		public Span<byte> Span => _array;
	}
}
