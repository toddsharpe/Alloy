using System;

namespace Alloy.Abi
{
	// The one definition of the syscall table, grouped like MetalOS's; rax = number, args in r10 rdx r8 r9 then [rsp+0x30], [rsp+0x38]
	public enum Syscall : ulong
	{
		GetTickCount = 0x100,
		DebugPrint = 0x101,
		GetSystemTime = 0x102,
		QueryTime = 0x103,
		GetMemoryStatus = 0x104,
		PublishValue = 0x105,
		GetProcessorCount = 0x106,
		GetProcessorTimes = 0x107,
		DebugDump = 0x108,
		FlushWriteBuffers = 0x109,

		ExitProcess = 0x200,
		CreateProcess = 0x201,
		GetProcessId = 0x202,
		OpenProcess = 0x203,
		GetProcesses = 0x204,
		SetExceptionDispatcher = 0x205,
		GetExitCode = 0x206,
		CreateDomain = 0x207,
		SetDefaultDomain = 0x208,

		Sleep = 0x300,
		Yield = 0x301,
		CreateThread = 0x302,
		ExitThread = 0x303,
		OpenCurrentThread = 0x304,
		SuspendThread = 0x305,
		ResumeThread = 0x306,
		GetThreadContext = 0x307,
		SetThreadContext = 0x308,
		GetThreadId = 0x309,

		OpenFile = 0x400,
		ReadFile = 0x401,
		SeekFile = 0x402,
		GetFileSize = 0x403,
		WriteFile = 0x404,
		CreatePipe = 0x405,
		PeekPipe = 0x406,
		DeleteFile = 0x407,
		MoveFile = 0x408,
		CreateDirectory = 0x409,
		ListDirectory = 0x40A,
		GetCurrentDirectory = 0x40B,
		SetCurrentDirectory = 0x40C,
		OpenNull = 0x40D,

		CloseHandle = 0x500,
		DuplicateHandle = 0x501,

		WaitForObject = 0x600,
		CreateEvent = 0x601,
		SetEvent = 0x602,
		ResetEvent = 0x603,
		WaitForMultiple = 0x604,
		CreateSemaphore = 0x605,
		ReleaseSemaphore = 0x606,
		CreateMutex = 0x607,
		ReleaseMutex = 0x608,

		VirtualAlloc = 0x700,
		VirtualFree = 0x701,
		VirtualProtect = 0x702,
		VirtualQuery = 0x703,

		CreateSharedMemory = 0x800,
		MapSharedMemory = 0x801,

		MapFramebuffer = 0x900,
		FlushFramebuffer = 0x901,

		NetSend = 0xA00,
		GetInterfaces = 0xA01,

		CreatePort = 0xB00,
		SendMessage = 0xB01,
		ReceiveMessage = 0xB02,
		RegisterEndpoint = 0xB03,
		ConnectEndpoint = 0xB04,
	}

	// A syscall returns a value >= 0 on success, or the negated error
	public enum SyscallError : long
	{
		InvalidPointer = 1,
		InvalidArgument = 2,
		InvalidHandle = 3,
		NotFound = 4,
		OutOfMemory = 5,
		NotImplemented = 6,
		Timeout = 7,
		Busy = 8,
		Closed = 9,
		AccessDenied = 10,
	}

	// CreateProcess's optional fourth argument: handles of the caller's that become the child's standard streams (0 for none), StartFlags, a domain to start in, and bytes the child finds in its own memory through its process block (how a Windows program's command line and environment travel)
	public struct StartInfo
	{
		public const ulong MaxData = 1 << 20;

		public ulong StdInput;
		public ulong StdOutput;
		public ulong StdError;
		public ulong Flags;
		public ulong Domain;
		public ulong Data;
		public ulong DataLength;
	}

	// Where a new process's image goes: with no flag and no domain, the kernel's default domain if the image is domain-safe, else its own address space
	public static class StartFlags
	{
		// The child shares the caller's address space, Singularity style: its image is relocated into a free gap
		public const ulong JoinDomain = 1;

		// The child gets an address space of its own whatever the default is
		public const ulong Isolate = 2;
	}

	// One row of GetProcesses (MetalOS ProcessListEntry)
	public struct ProcessEntry
	{
		public const int MaxName = 32;

		public uint Id;
		public uint Threads;
		public ulong VirtualSize;
		public NameBytes Name;
		public uint Domain;
		public uint Parent;
		public ulong CpuTicks;
	}

	// One row of GetProcessorTimes: a processor's timer ticks since boot and how many of them found it idle (1 ms each)
	public struct ProcessorTimes
	{
		public uint Index;
		public uint Reserved;
		public ulong Ticks;
		public ulong IdleTicks;
	}

	// The process name as ASCII, NUL padded
	[System.Runtime.CompilerServices.InlineArray(ProcessEntry.MaxName)]
	public struct NameBytes
	{
		private byte _element0;
	}

	// Wall-clock time from the RTC, in the host's local time
	public struct SystemTime
	{
		public ushort Year;
		public ushort Month;
		public ushort Day;
		public ushort Hour;
		public ushort Minute;
		public ushort Second;
		public ushort Milliseconds;
		public ushort Reserved;
	}

	// GetMemoryStatus fills this
	public struct MemoryStatus
	{
		public ulong TotalPhysical;
		public ulong AvailablePhysical;
	}

	// CreateThread's flags
	public static class ThreadFlags
	{
		public const ulong Suspended = 0x4;
		public const long StillActive = 259;
	}

	public enum SeekOrigin
	{
		Begin,
		Current,
		End,
	}

	// OpenFile's access: Append writes, each at the end however the position moved
	[Flags]
	public enum FileAccess
	{
		None = 0,
		Read = 1 << 0,
		Write = 1 << 1,
		ReadWrite = Read | Write,
		Append = Write | (1 << 2),
		ReadAppend = ReadWrite | Append,
	}

	// What OpenFile does when the file is there, or isn't: fopen's r, w and a
	public enum FileCreate
	{
		OpenExisting,
		CreateAlways,
		OpenAlways,
	}

	// One name in a directory, from ListDirectory
	public struct DirectoryEntry
	{
		public const int MaxName = 256;

		public FileNameBytes Name;
		public ulong Size;
		public uint Directory;
		public uint Reserved;
	}

	// A file name as ASCII, NUL padded
	[System.Runtime.CompilerServices.InlineArray(DirectoryEntry.MaxName)]
	public struct FileNameBytes
	{
		private byte _element0;
	}

	// ListDirectory's third argument: where the entries go and how many fit, and the index to list from, moved past those returned
	public struct DirectoryListing
	{
		public ulong Entries;
		public ulong Count;
		public ulong Index;
	}
}
