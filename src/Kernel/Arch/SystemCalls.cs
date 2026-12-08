using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Alloy.Abi;
using Alloy.Arch.X64;
using Alloy.Kernel.Io;
using Alloy.Kernel.Mm;
using Alloy.Kernel.Ke;
using Alloy.Kernel.Ob;
using Alloy.Kernel.Ps;
using Alloy.Text;

namespace Alloy.Kernel.Arch
{
	// syscall/sysret setup (the per-CPU block behind gs is KProcessor's) and the dispatcher for the table in Abi/Syscalls.cs
	internal static class SystemCalls
	{
		public const uint KernelGsBaseMsr = 0xC0000102;
		private const uint EferMsr = 0xC0000080;
		private const uint StarMsr = 0xC0000081;
		private const uint LstarMsr = 0xC0000082;
		private const uint FmaskMsr = 0xC0000084;

		// IF, TF, DF, AC and NT are cleared on entry; the entry stub turns interrupts back on once it is on the kernel stack
		private const ulong EntryFlagsMask = 0x47700;

		// The MSRs are per CPU, so every processor runs this once
		public static unsafe void Initialize()
		{
			// sysret loads cs = base + 16 and ss = base + 8 from the User32Code selector, hence MetalOS's GDT order
			Cpu.WriteMsr(StarMsr, ((ulong)(Descriptors.User32Code | 3) << 48) | ((ulong)Descriptors.KernelCode << 32));
			Cpu.WriteMsr(LstarMsr, PhxSyscallEntryAddress());
			Cpu.WriteMsr(FmaskMsr, EntryFlagsMask);
			Cpu.WriteMsr(EferMsr, Cpu.ReadMsr(EferMsr) | 1);
		}

		public static unsafe void SetKernelStack(ulong top)
		{
			KProcessor.Current.Gs->KernelRsp = top;
			Descriptors.SetKernelStack(top);
		}

		// The frame is the thread's whole user context (Interrupts.cs); the result goes back in its rax
		[RuntimeExport("KiSystemCall")]
		private static unsafe void Dispatch(InterruptFrame* frame)
		{
			KUserThread thread = Scheduler.Current.Owner as KUserThread;
			if (thread == null)
				Environment.FailFast("FAILFAST: syscall from a thread with no process");
			KProcess process = thread.Process;
			thread.Entries++;

			long result = Handle(frame, thread, process);
			if (frame->Vector == InterruptFrame.SyscallVector)
				frame->Rax = (ulong)result;
			thread.ReturningToUser();
		}

		private static unsafe long Handle(InterruptFrame* frame, KUserThread thread, KProcess process)
		{
			switch ((Syscall)frame->Number)
			{
				case Syscall.GetProcessorCount:
					return KProcessor.Count;

				case Syscall.GetProcessorTimes:
				{
					Span<ProcessorTimes> times = stackalloc ProcessorTimes[KProcessor.Maximum];
					int listed = (int)Math.Min(frame->A1, (ulong)KProcessor.Count);
					for (int i = 0; i < listed; i++)
					{
						KProcessor processor = KProcessor.At(i);
						times[i] = new ProcessorTimes { Index = (uint)i, Ticks = (ulong)processor.Ticks, IdleTicks = processor.Idle == null ? 0 : processor.Idle.RunTicks };
					}
					return UserMemory.CopyTo(frame->A0, MemoryMarshal.AsBytes(times.Slice(0, listed))) ? listed : Error(SyscallError.InvalidPointer);
				}

				case Syscall.GetTickCount:
					return (long)Scheduler.UptimeMs;

				case Syscall.DebugPrint:
					return DebugPrint(process, frame->A0, frame->A1);

				case Syscall.DebugDump:
					DebugDump(process, thread);
					return 0;

				case Syscall.FlushWriteBuffers:
					Scheduler.SerializeOthers();
					return 0;

				case Syscall.ExitProcess:
					process.Terminate((int)frame->A0);
					Scheduler.Exit();
					return 0;

				case Syscall.QueryTime:
					return (long)Platform.HyperV.ReferenceTime();

				case Syscall.GetMemoryStatus:
				{
					MemoryStatus status = new MemoryStatus { TotalPhysical = PhysicalMemory.TotalPages * MemoryLayout.PageSize, AvailablePhysical = PhysicalMemory.FreePages * MemoryLayout.PageSize };
					return UserMemory.CopyTo(frame->A0, in status) ? 0 : Error(SyscallError.InvalidPointer);
				}

				case Syscall.PublishValue:
				{
					// A key and value for the host's key-value pair exchange; an empty value is allowed, an empty key isn't
					Span<char> key = stackalloc char[256];
					Span<char> value = stackalloc char[256];
					int valueLength = 0;
					if (!UserMemory.ReadPath(frame->A0, frame->A1, key, out int keyLength) || (frame->A3 != 0 && !UserMemory.ReadPath(frame->A2, frame->A3, value, out valueLength)))
						return Error(SyscallError.InvalidPointer);
					return Platform.KvpComponent.Publish(key.Slice(0, keyLength), value.Slice(0, valueLength)) ? 0 : Error(SyscallError.InvalidArgument);
				}

				case Syscall.SetExceptionDispatcher:
					process.ExceptionDispatcher = frame->A0;
					return 0;

				case Syscall.GetExitCode:
				{
					KObject target = process.Handles.Get(frame->A0);
					if (target is KProcess other)
						return other.IsSignaled ? other.ExitCode : ThreadFlags.StillActive;
					if (target is KUserThread user)
						return user.IsSignaled ? user.ExitCode : ThreadFlags.StillActive;
					return Error(SyscallError.InvalidHandle);
				}

				case Syscall.CreateDomain:
				{
					KDomain domain = KDomain.Create();
					return domain == null ? Error(SyscallError.OutOfMemory) : process.Handles.Add(domain);
				}

				case Syscall.SetDefaultDomain:
				{
					if (process.Handles.Get(frame->A0) is not KDomain domain)
						return Error(SyscallError.InvalidHandle);
					domain.AddReference();
					KDomain.Default?.Release();
					KDomain.Default = domain;
					return 0;
				}

				case Syscall.CreateProcess:
					return CreateProcess(process, frame->A0, frame->A1, frame->A2, frame->A3);

				case Syscall.GetProcesses:
				{
					const int MaxEntries = 64;
					Span<ProcessEntry> entries = stackalloc ProcessEntry[MaxEntries];
					int listed = KProcess.List(entries.Slice(0, (int)Math.Min(frame->A1, MaxEntries)));
					return UserMemory.CopyTo(frame->A0, MemoryMarshal.AsBytes(entries.Slice(0, listed))) ? listed : Error(SyscallError.InvalidPointer);
				}

				case Syscall.GetProcessId:
				{
					// The caller's own id, or with a handle the id of the process it names
					if (frame->A0 == 0)
						return process.Id;
					return process.Handles.Get(frame->A0) is KProcess named ? named.Id : Error(SyscallError.InvalidHandle);
				}

				case Syscall.OpenProcess:
				{
					KProcess target = KProcess.Find((int)frame->A0);
					return target == null ? Error(SyscallError.NotFound) : process.Handles.Add(target);
				}

				case Syscall.GetSystemTime:
				{
					SystemTime time = Clock.Now();
					return UserMemory.CopyTo(frame->A0, in time) ? 0 : Error(SyscallError.InvalidPointer);
				}

				case Syscall.Sleep:
					Scheduler.Sleep(frame->A0);
					return 0;

				case Syscall.Yield:
					Scheduler.Yield();
					return 0;

				case Syscall.CreateThread:
				{
					KUserThread created = process.StartThread(frame->A0, frame->A1, frame->A2, (frame->A3 & ThreadFlags.Suspended) != 0);
					return created == null ? Error(SyscallError.OutOfMemory) : process.Handles.Add(created);
				}

				case Syscall.ExitThread:
					thread.ExitCode = (int)frame->A0;
					Scheduler.Exit();
					return 0;

				case Syscall.OpenCurrentThread:
					return process.Handles.Add(thread);

				case Syscall.GetThreadId:
					return process.Handles.Get(frame->A0) is KUserThread identified ? identified.Id : Error(SyscallError.InvalidHandle);

				case Syscall.SuspendThread:
				case Syscall.ResumeThread:
				{
					if (process.Handles.Get(frame->A0) is not KUserThread target || target.Process != process)
						return Error(SyscallError.InvalidHandle);
					return (Syscall)frame->Number == Syscall.SuspendThread ? target.Suspend() : target.Resume();
				}

				case Syscall.GetThreadContext:
				case Syscall.SetThreadContext:
					return ThreadContext(process, thread, frame);

				case Syscall.OpenFile:
				{
					// FAT32 matches names in any case, so the path keeps the case a new file is given
					Span<char> path = stackalloc char[256];
					if (!ReadResolvedPath(process, frame->A0, frame->A1, path, out int length))
						return Error(SyscallError.InvalidPointer);
					FileAccess access = (FileAccess)frame->A2;
					FileCreate create = (FileCreate)frame->A3;
					if ((access & FileAccess.ReadWrite) == 0 || (access & ~FileAccess.ReadAppend) != 0 || (ulong)create > (ulong)FileCreate.OpenAlways)
						return Error(SyscallError.InvalidArgument);
					KFile file = Storage.Open(path.Slice(0, length), access, create);
					return file == null ? Error(SyscallError.NotFound) : process.Handles.Add(file);
				}

				case Syscall.OpenNull:
					return process.Handles.Add(new KNull());

				case Syscall.WriteFile:
				{
					if (process.Handles.Get(frame->A0) is KNull)
						return (long)Math.Min(frame->A2, int.MaxValue);
					if (process.Handles.Get(frame->A0) is KPipeEnd writer && writer.Writes)
						return WritePipe(writer, frame->A1, frame->A2);
					if (process.Handles.Get(frame->A0) is KFile file)
						return WriteFile(file, frame->A1, frame->A2);
					return Error(SyscallError.InvalidHandle);
				}

				case Syscall.DeleteFile:
				{
					Span<char> path = stackalloc char[256];
					if (!ReadResolvedPath(process, frame->A0, frame->A1, path, out int length))
						return Error(SyscallError.InvalidPointer);
					return Storage.Delete(path.Slice(0, length)) ? 0 : Error(SyscallError.NotFound);
				}

				case Syscall.MoveFile:
				{
					Span<char> from = stackalloc char[256];
					Span<char> to = stackalloc char[256];
					if (!ReadResolvedPath(process, frame->A0, frame->A1, from, out int fromLength) || !ReadResolvedPath(process, frame->A2, frame->A3, to, out int toLength))
						return Error(SyscallError.InvalidPointer);
					return Storage.Move(from.Slice(0, fromLength), to.Slice(0, toLength)) ? 0 : Error(SyscallError.NotFound);
				}

				case Syscall.CreateDirectory:
				{
					Span<char> path = stackalloc char[256];
					if (!ReadResolvedPath(process, frame->A0, frame->A1, path, out int length))
						return Error(SyscallError.InvalidPointer);
					return Storage.CreateDirectory(path.Slice(0, length)) ? 0 : Error(SyscallError.NotFound);
				}

				case Syscall.ListDirectory:
					return ListDirectory(process, frame->A0, frame->A1, frame->A2);

				case Syscall.GetCurrentDirectory:
				{
					// The whole length comes back however much fit, so a caller can size its buffer
					string directory = process.CurrentDirectory;
					Span<byte> bytes = stackalloc byte[256];
					int length = Math.Min(directory.Length, 255);
					for (int i = 0; i < length; i++)
						bytes[i] = (byte)directory[i];
					return UserMemory.CopyTo(frame->A0, bytes.Slice(0, (int)Math.Min((ulong)length, frame->A1))) ? length : Error(SyscallError.InvalidPointer);
				}

				case Syscall.SetCurrentDirectory:
				{
					Span<char> path = stackalloc char[256];
					if (!ReadResolvedPath(process, frame->A0, frame->A1, path, out int length))
						return Error(SyscallError.InvalidPointer);
					if (!Storage.IsDirectory(path.Slice(0, length)))
						return Error(SyscallError.NotFound);
					process.CurrentDirectory = new string(path.Slice(0, length));
					return 0;
				}

				case Syscall.CreatePipe:
				{
					KPipe pipe = KPipe.Create();
					Span<ulong> ends = stackalloc ulong[2];
					ends[0] = (ulong)process.Handles.Add(pipe.Reader);
					ends[1] = (ulong)process.Handles.Add(pipe.Writer);
					if (UserMemory.CopyTo(frame->A0, MemoryMarshal.AsBytes(ends)))
						return 0;
					process.Handles.Remove(ends[0]);
					process.Handles.Remove(ends[1]);
					return Error(SyscallError.InvalidPointer);
				}

				case Syscall.PeekPipe:
				{
					// Bytes waiting, or -Closed once the writer is gone and nothing is left (MetalOS PeekNamedPipe)
					if (process.Handles.Get(frame->A0) is not KPipeEnd reader || reader.Writes)
						return Error(SyscallError.InvalidHandle);
					int count = reader.Pipe.Count;
					return count > 0 || reader.Pipe.WriterOpen ? count : Error(SyscallError.Closed);
				}

				case Syscall.ReadFile:
				{
					if (process.Handles.Get(frame->A0) is KNull)
						return 0;
					if (process.Handles.Get(frame->A0) is KPipeEnd pipeEnd && !pipeEnd.Writes)
						return ReadPipe(pipeEnd, frame->A1, frame->A2);
					if (process.Handles.Get(frame->A0) is KFile file)
						return ReadFile(file, frame->A1, frame->A2);
					return Error(SyscallError.InvalidHandle);
				}

				case Syscall.SeekFile:
					if (process.Handles.Get(frame->A0) is KNull)
						return Math.Max((long)frame->A1, 0);
					return process.Handles.Get(frame->A0) is KFile seekable ? seekable.Seek((long)frame->A1, (SeekOrigin)frame->A2) : Error(SyscallError.InvalidHandle);

				case Syscall.GetFileSize:
					if (process.Handles.Get(frame->A0) is KNull)
						return 0;
					return process.Handles.Get(frame->A0) is KFile sized ? sized.Size : Error(SyscallError.InvalidHandle);

				case Syscall.CloseHandle:
					return process.Handles.Remove(frame->A0) ? 0 : Error(SyscallError.InvalidHandle);

				case Syscall.DuplicateHandle:
				{
					// A second handle of the caller's to the same object: a file's two handles share its position, and a pipe's end closes with the last of them
					KObject original = process.Handles.Get(frame->A0);
					return original == null ? Error(SyscallError.InvalidHandle) : process.Handles.Add(original);
				}

				case Syscall.WaitForObject:
				{
					KObject target = process.Handles.Get(frame->A0);
					if (target == null)
						return Error(SyscallError.InvalidHandle);
					return target.Wait(frame->A1) ? 0 : Error(SyscallError.Timeout);
				}

				case Syscall.CreateEvent:
					return process.Handles.Add(new KEvent(frame->A0 != 0, frame->A1 != 0));

				case Syscall.SetEvent:
				case Syscall.ResetEvent:
				{
					if (process.Handles.Get(frame->A0) is not KEvent kevent)
						return Error(SyscallError.InvalidHandle);
					if ((Syscall)frame->Number == Syscall.SetEvent)
						kevent.Signal();
					else
						kevent.Reset();
					return 0;
				}

				case Syscall.WaitForMultiple:
					return WaitForMultiple(process, frame->A0, frame->A1, frame->A2);

				case Syscall.CreateSemaphore:
					if ((long)frame->A1 <= 0 || frame->A0 > frame->A1)
						return Error(SyscallError.InvalidArgument);
					return process.Handles.Add(new KSemaphore((long)frame->A0, (long)frame->A1));

				case Syscall.ReleaseSemaphore:
				{
					if (process.Handles.Get(frame->A0) is not KSemaphore semaphore)
						return Error(SyscallError.InvalidHandle);
					long previous = semaphore.Release((long)frame->A1);
					return previous < 0 ? Error(SyscallError.InvalidArgument) : previous;
				}

				case Syscall.CreateMutex:
					return process.Handles.Add(new KMutex(frame->A0 != 0 ? Scheduler.Current : null));

				case Syscall.ReleaseMutex:
				{
					if (process.Handles.Get(frame->A0) is not KMutex mutex)
						return Error(SyscallError.InvalidHandle);
					return mutex.Release() ? 0 : Error(SyscallError.AccessDenied);
				}

				case Syscall.CreateSharedMemory:
				{
					if (frame->A0 == 0 || frame->A0 > 1UL << 30)
						return Error(SyscallError.InvalidArgument);
					KSection section = KSection.Create(frame->A0);
					return section == null ? Error(SyscallError.OutOfMemory) : process.Handles.Add(section);
				}

				case Syscall.MapSharedMemory:
				{
					if (process.Handles.Get(frame->A0) is not KSection section)
						return Error(SyscallError.InvalidHandle);
					section.AddReference();
					return (long)process.MapShared(section.Physical, section.Pages, PageFlags.Writable | PageFlags.NoExecute);
				}

				case Syscall.MapFramebuffer:
					return MapFramebuffer(process, frame->A0);

				case Syscall.FlushFramebuffer:
					Platform.SyntheticVideo.Active?.Flush((int)frame->A0, (int)frame->A1, (int)frame->A2, (int)frame->A3);
					return 0;

				case Syscall.NetSend:
				{
					// Copied out of user memory first; the NIC copies it again into a send section
					Platform.SyntheticNic nic = Platform.SyntheticNic.Active;
					if (nic == null)
						return Error(SyscallError.NotFound);
					if (frame->A1 == 0 || frame->A1 > NetFrame.Mtu)
						return Error(SyscallError.InvalidArgument);
					Span<byte> data = stackalloc byte[NetFrame.Mtu];
					data = data.Slice(0, (int)frame->A1);
					if (!UserMemory.CopyFrom(data, frame->A0))
						return Error(SyscallError.InvalidPointer);
					return nic.SendFrame(data) ? 0 : Error(SyscallError.Busy);
				}

				case Syscall.GetInterfaces:
				{
					Platform.SyntheticNic nic = Platform.SyntheticNic.Active;
					if (nic == null || frame->A1 == 0)
						return 0;
					InterfaceInfo info = default;
					info.Present = 1;
					for (int i = 0; i < 6; i++)
						info.Mac[i] = nic.Mac[i];
					return UserMemory.CopyTo(frame->A0, in info) ? 1 : Error(SyscallError.InvalidPointer);
				}

				case Syscall.CreatePort:
					return process.Handles.Add(new KPort());

				case Syscall.SendMessage:
					return SendMessage(process, frame->A0, frame->A1, frame->A2);

				case Syscall.ReceiveMessage:
					return ReceiveMessage(process, frame->A0, frame->A1, frame->A2);

				case Syscall.RegisterEndpoint:
				{
					Span<char> name = stackalloc char[256];
					if (!UserMemory.ReadPath(frame->A0, frame->A1, name, out int length))
						return Error(SyscallError.InvalidPointer);
					KObject published = process.Handles.Get(frame->A2);
					if (published == null)
						return Error(SyscallError.InvalidHandle);
					return Endpoints.Register(name.Slice(0, length), published) ? 0 : Error(SyscallError.Busy);
				}

				case Syscall.ConnectEndpoint:
				{
					Span<char> name = stackalloc char[256];
					if (!UserMemory.ReadPath(frame->A0, frame->A1, name, out int length))
						return Error(SyscallError.InvalidPointer);
					KObject found = Endpoints.Find(name.Slice(0, length));
					return found == null ? Error(SyscallError.NotFound) : process.Handles.Add(found);
				}

				case Syscall.VirtualAlloc:
				{
					ulong address = process.Space.Allocate(process, frame->A0, frame->A1, (uint)frame->A2, (uint)frame->A3);
					return address == 0 ? Error(SyscallError.OutOfMemory) : (long)address;
				}

				case Syscall.VirtualFree:
					return process.Space.Free(process, frame->A0, frame->A1, (uint)frame->A2) ? 0 : Error(SyscallError.InvalidArgument);

				case Syscall.VirtualProtect:
				{
					uint old = process.Space.Protect(process, frame->A0, frame->A1, (uint)frame->A2);
					return old != 0 ? old : Error(SyscallError.InvalidArgument);
				}

				case Syscall.VirtualQuery:
				{
					if (!process.Space.Query(frame->A0, out MemoryBasicInformation info))
						return Error(SyscallError.InvalidArgument);
					return UserMemory.CopyTo(frame->A1, in info) ? 0 : Error(SyscallError.InvalidPointer);
				}

				default:
					return Error(SyscallError.NotImplemented);
			}
		}

		// A blocking loop gives up when the process is being torn down, so the thread can leave
		private static bool Terminating => Scheduler.Current.Owner is KUserThread user && user.Process.Exiting;

		// GetThreadContext and SetThreadContext on a sibling thread's saved user frame; CONTEXT_EXCEPTION_REQUEST also reports whether it is in a syscall
		private static unsafe long ThreadContext(KProcess process, KUserThread caller, InterruptFrame* frame)
		{
			if (process.Handles.Get(frame->A0) is not KUserThread target || target.Process != process || target == caller)
				return Error(SyscallError.InvalidHandle);
			if (!target.IsStopped)
				return Error(SyscallError.Busy);
			Span<byte> buffer = stackalloc byte[WindowsContext.Size];
			if (!UserMemory.CopyFrom(buffer, frame->A1))
				return Error(SyscallError.InvalidPointer);

			if ((Syscall)frame->Number == Syscall.SetThreadContext)
			{
				if (target.ReadAtEntry != target.Entries || target.InSystemCall)
				{
					SpanWriter warning = new SpanWriter(stackalloc char[200]);
					warning.Append("STALE CONTEXT WRITE: thread ");
					warning.Append(target.Id);
					warning.Append(" read at entry ");
					warning.Append(target.ReadAtEntry);
					warning.Append(", now entry ");
					warning.Append(target.Entries);
					warning.Append(", ");
					warning.Append(target.Thread.State == ThreadState.Running ? "running" : target.Thread.State == ThreadState.Ready ? "ready" : target.Thread.State == ThreadState.Waiting ? "waiting" : "gone");
					warning.Append(" on ");
					warning.Append(target.Thread.Processor);
					warning.Append(", suspend ");
					warning.Append(target.SuspendCount);
					warning.Append(", frame ");
					warning.Append(target.InSystemCall ? "syscall" : "interrupt");
					warning.Append(", caller on ");
					warning.Append(caller.Thread.Processor);
					Log.WriteLine(ref warning);
				}
				UserContext.FromContext(buffer, target.Frame);
				target.ContextWrites++;
				target.LastWrittenRip = target.Frame->Rip;
				return 0;
			}
			uint requested = UserContext.ContextFlagsOf(buffer);
			uint flags = requested & ~(WindowsContext.ExceptionRequest | WindowsContext.ExceptionReporting | WindowsContext.ServiceActive | WindowsContext.ExceptionActive);
			if ((requested & WindowsContext.ExceptionRequest) != 0)
				flags |= WindowsContext.ExceptionReporting | (target.InSystemCall ? WindowsContext.ServiceActive : 0);
			UserContext.ToContext(target.Frame, buffer, flags);
			target.ContextReads++;
			target.ReadAtEntry = target.Entries;
			return UserMemory.CopyTo(frame->A1, buffer) ? 0 : Error(SyscallError.InvalidPointer);
		}

		// Hands the screen to one user process (the window server) at the largest synthvid mode; the kernel console stops drawing
		private static unsafe long MapFramebuffer(KProcess process, ulong infoAddress)
		{
			BootInfo* boot = Alloy.Kernel.KernelEnvironment.BootInfo;
			if (!Diag.Console.Release())
				return Error(SyscallError.Busy);
			ulong framebuffer = boot->Framebuffer;
			FramebufferInfo info = new FramebufferInfo { Width = boot->FramebufferWidth, Height = boot->FramebufferHeight, Stride = boot->FramebufferPixelsPerScanLine };
			if (Platform.SyntheticVideo.Start(boot))
			{
				Platform.SyntheticVideo video = Platform.SyntheticVideo.Active;
				framebuffer = video.Vram;
				info.Width = video.Width;
				info.Height = video.Height;
				info.Stride = video.Width;
			}
			if (!UserMemory.CopyTo(infoAddress, in info))
				return Error(SyscallError.InvalidPointer);
			ulong physical = framebuffer & ~(MemoryLayout.PageSize - 1);
			ulong pages = MemoryLayout.PagesFor(framebuffer + (ulong)info.Stride * info.Height * 4 - physical);
			ulong address = process.MapShared(physical, pages, PageFlags.Writable | PageFlags.NoExecute);
			return address == 0 ? Error(SyscallError.OutOfMemory) : (long)(address + (framebuffer - physical));
		}

		// The command line names the image; the StartInfo's handles are the caller's, and the child gets its own references
		private static unsafe long CreateProcess(KProcess process, ulong line, ulong length, ulong argument, ulong startInfo)
		{
			Span<char> commandLine = stackalloc char[256];
			if (!UserMemory.ReadPath(line, length, commandLine, out int count))
				return Error(SyscallError.InvalidPointer);
			StartInfo info = default;
			if (startInfo != 0 && !UserMemory.CopyFrom(startInfo, out info))
				return Error(SyscallError.InvalidPointer);
			KObject input = info.StdInput == 0 ? null : process.Handles.Get(info.StdInput);
			KObject output = info.StdOutput == 0 ? null : process.Handles.Get(info.StdOutput);
			KObject error = info.StdError == 0 ? null : process.Handles.Get(info.StdError);
			if ((info.StdInput != 0 && input == null) || (info.StdOutput != 0 && output == null) || (info.StdError != 0 && error == null))
				return Error(SyscallError.InvalidHandle);
			// The domain the caller named, its own with JoinDomain, the default unless it asked to be isolated; only the first two are refused rather than fallen back from
			KDomain domain = null;
			bool required = false;
			if ((info.Flags & StartFlags.Isolate) == 0)
			{
				if (info.Domain != 0)
				{
					domain = process.Handles.Get(info.Domain) as KDomain;
					if (domain == null)
						return Error(SyscallError.InvalidHandle);
					required = true;
				}
				else if ((info.Flags & StartFlags.JoinDomain) != 0)
				{
					if (!process.DomainSafe)
						return Error(SyscallError.AccessDenied);
					domain = process.Domain;
					required = true;
				}
				else
				{
					domain = KDomain.Default;
				}
			}
			byte[] data = null;
			if (info.DataLength != 0)
			{
				if (info.DataLength > StartInfo.MaxData)
					return Error(SyscallError.InvalidArgument);
				data = new byte[(int)info.DataLength];
				if (!UserMemory.CopyFrom(data, info.Data))
				{
					Mm.Heap.Free(data);
					return Error(SyscallError.InvalidPointer);
				}
			}
			KProcess child = KProcess.Create(commandLine.Slice(0, count), argument, process.CurrentDirectory, input, output, error, domain, required, data, process.Id);
			if (data != null)
				Mm.Heap.Free(data);
			return child == null ? Error(required ? SyscallError.AccessDenied : SyscallError.NotFound) : process.Handles.Add(child);
		}

		// Every thread of the process as the kernel sees it, to the log, for a program that is about to fail fast
		private const int CallerWords = 96;

		private static unsafe void DebugDump(KProcess process, KUserThread caller)
		{
			Span<char> buffer = stackalloc char[200];
			SpanWriter header = new SpanWriter(buffer);
			header.Append("  process ");
			header.Append(process.Name);
			header.Append(": user faults delivered ");
			header.Append(process.Faults);
			Log.WriteLine(ref header);
			for (KUserThread user = process.FirstThread; user != null; user = user.NextInProcess)
			{
				SpanWriter line = new SpanWriter(buffer);
				line.Append("  thread ");
				line.Append(user.Id);
				line.Append(user == caller ? " (caller)" : "");
				line.Append(": ");
				line.Append(user.Thread.State == ThreadState.Running ? "running" : user.Thread.State == ThreadState.Ready ? "ready" : user.Thread.State == ThreadState.Waiting ? "waiting" : "gone");
				line.Append(" on ");
				line.Append(user.Thread.Processor);
				line.Append(", suspend ");
				line.Append(user.SuspendCount);
				line.Append(", frame ");
				line.Append(user.Frame->Vector == InterruptFrame.SyscallVector ? "syscall" : "interrupt");
				line.Append(' ');
				line.Append((int)user.Frame->Vector);
				line.Append(" cs ");
				line.Append((int)user.Frame->Cs);
				line.Append(" rip 0x");
				line.AppendHex(user.Frame->Rip, 12);
				line.Append(" rsp 0x");
				line.AppendHex(user.Frame->Rsp, 12);
				line.Append(", reads ");
				line.Append(user.ContextReads);
				line.Append(", writes ");
				line.Append(user.ContextWrites);
				line.Append(", last written rip 0x");
				line.AppendHex(user.LastWrittenRip, 12);
				line.Append(", ticks ");
				line.Append((int)user.Thread.RunTicks);
				Log.WriteLine(ref line);
				// The words of its stack that point at an image's code are its callers, near enough: what tells one thread stuck in a wait from another
				ulong* words = stackalloc ulong[CallerWords];
				if (!UserMemory.CopyFrom(words, user.Frame->Rsp, CallerWords * sizeof(ulong)))
					continue;
				SpanWriter callers = new SpanWriter(buffer);
				callers.Append("    callers");
				for (int i = 0, found = 0; i < CallerWords && found < 12; i++)
				{
					if (words[i] < AddressSpace.UserStart || !process.Space.Query(words[i], out MemoryBasicInformation info) || info.Type != Memory.Image || info.Protect != Memory.ExecuteRead)
						continue;
					callers.Append(" 0x");
					callers.AppendHex(words[i], 12);
					found++;
				}
				Log.WriteLine(ref callers);
			}
		}

		// A path from the caller made absolute against the process's current directory; false if it can't be read or is too long once resolved
		private static bool ReadResolvedPath(KProcess process, ulong address, ulong length, Span<char> result, out int written)
		{
			Span<char> given = stackalloc char[256];
			written = 0;
			if (!UserMemory.ReadPath(address, length, given, out int givenLength))
				return false;
			written = Paths.Resolve(process.CurrentDirectory, given.Slice(0, givenLength), result);
			return written > 0;
		}

		// Through a kernel buffer a piece at a time: what the file gave up to count, 0 at its end
		private static long ReadFile(KFile file, ulong buffer, ulong count)
		{
			if (count == 0)
				return 0;
			byte[] chunk = new byte[(int)Math.Min(count, Storage.ChunkSize)];
			long result = 0;
			while ((ulong)result < count)
			{
				int size = (int)Math.Min(count - (ulong)result, (ulong)chunk.Length);
				int read = Storage.Read(file, chunk.AsSpan(0, size));
				if (read <= 0)
					break;
				if (!UserMemory.CopyTo(buffer + (ulong)result, chunk.AsSpan(0, read)))
				{
					result = result > 0 ? result : Error(SyscallError.InvalidPointer);
					break;
				}
				result += read;
				if (read < size)
					break;
			}
			Mm.Heap.Free(chunk);
			return result;
		}

		// Everything if the volume has room; fewer bytes when it fills
		private static long WriteFile(KFile file, ulong buffer, ulong count)
		{
			if (count == 0)
				return 0;
			byte[] chunk = new byte[(int)Math.Min(count, Storage.ChunkSize)];
			long result = 0;
			while ((ulong)result < count)
			{
				int size = (int)Math.Min(count - (ulong)result, (ulong)chunk.Length);
				if (!UserMemory.CopyFrom(chunk.AsSpan(0, size), buffer + (ulong)result))
				{
					result = result > 0 ? result : Error(SyscallError.InvalidPointer);
					break;
				}
				int written = Storage.Write(file, chunk.AsSpan(0, size));
				result += written;
				if (written < size)
					break;
			}
			Mm.Heap.Free(chunk);
			return result;
		}

		// The names in a directory from the listing's index on, up to 16 a call into its entries; the index moves past those returned, so fewer than asked means the end
		private static long ListDirectory(KProcess process, ulong pathAddress, ulong pathLength, ulong listingAddress)
		{
			const int MaxEntries = 16;
			Span<char> path = stackalloc char[256];
			if (!ReadResolvedPath(process, pathAddress, pathLength, path, out int length) || !UserMemory.CopyFrom(listingAddress, out DirectoryListing listing))
				return Error(SyscallError.InvalidPointer);
			if (listing.Index > 0x7FFFFFFF)
				return Error(SyscallError.InvalidArgument);

			int count = (int)Math.Min(listing.Count, MaxEntries);
			Span<DirectoryEntry> entries = stackalloc DirectoryEntry[MaxEntries];
			int listed = Storage.List(path.Slice(0, length), (int)listing.Index, entries.Slice(0, count));
			if (listed < 0)
				return Error(SyscallError.NotFound);

			listing.Index += (ulong)listed;
			if (!UserMemory.CopyTo(listing.Entries, MemoryMarshal.AsBytes(entries.Slice(0, listed))) || !UserMemory.CopyTo(listingAddress, in listing))
				return Error(SyscallError.InvalidPointer);
			return listed;
		}

		// Returns what was there, up to 256 bytes, blocking while the pipe is empty and still has a writer; 0 is end of file
		private static long ReadPipe(KPipeEnd reader, ulong buffer, ulong count)
		{
			Span<byte> chunk = stackalloc byte[256];
			while (true)
			{
				ulong flags = Scheduler.Lock();
				int taken = reader.Pipe.Take(chunk.Slice(0, (int)Math.Min(count, 256)));
				bool open = reader.Pipe.WriterOpen;
				Scheduler.Unlock(flags);
				if (taken > 0)
				{
					reader.Pipe.Writer.Notify();
					return UserMemory.CopyTo(buffer, chunk.Slice(0, taken)) ? taken : Error(SyscallError.InvalidPointer);
				}
				if (!open || count == 0)
					return 0;
				if (!reader.Wait() && Terminating)
					return Error(SyscallError.Closed);
			}
		}

		// Writes everything, blocking while the pipe is full; -Closed if nobody can read it any more
		private static long WritePipe(KPipeEnd writer, ulong buffer, ulong count)
		{
			Span<byte> chunk = stackalloc byte[256];
			ulong written = 0;
			while (written < count)
			{
				int size = (int)Math.Min(count - written, 256);
				if (!UserMemory.CopyFrom(chunk.Slice(0, size), buffer + written))
					return Error(SyscallError.InvalidPointer);
				int offset = 0;
				while (offset < size)
				{
					ulong flags = Scheduler.Lock();
					bool open = writer.Pipe.ReaderOpen;
					int put = open ? writer.Pipe.Put(chunk.Slice(offset, size - offset)) : 0;
					Scheduler.Unlock(flags);
					if (!open)
						return written > 0 ? (long)written : Error(SyscallError.Closed);
					if (put > 0)
					{
						offset += put;
						written += (ulong)put;
						writer.Pipe.Reader.Notify();
					}
					else
					{
						if (!writer.Wait() && Terminating)
							return Error(SyscallError.Closed);
					}
				}
			}
			return (long)written;
		}

		private static unsafe long WaitForMultiple(KProcess process, ulong handles, ulong count, ulong timeoutMs)
		{
			const int MaxObjects = 16;
			if (count == 0 || count > MaxObjects)
				return Error(SyscallError.InvalidArgument);
			Span<ulong> values = stackalloc ulong[MaxObjects];
			if (!UserMemory.CopyFrom(MemoryMarshal.AsBytes(values.Slice(0, (int)count)), handles))
				return Error(SyscallError.InvalidPointer);
			// Object references held as raw pointers: nothing moves them, and C# can't stackalloc references
			nint* objects = stackalloc nint[MaxObjects];
			for (ulong i = 0; i < count; i++)
			{
				KObject target = process.Handles.Get(values[(int)i]);
				if (target == null)
					return Error(SyscallError.InvalidHandle);
				objects[i] = Unsafe.As<KObject, nint>(ref target);
			}
			int index = KWaitable.WaitAny((KWaitable*)objects, (int)count, timeoutMs);
			return index < 0 ? Error(SyscallError.Timeout) : index;
		}

		private static long SendMessage(KProcess process, ulong portHandle, ulong payload, ulong transferHandle)
		{
			if (process.Handles.Get(portHandle) is not KPort port)
				return Error(SyscallError.InvalidHandle);
			KMessage message = new KMessage();
			if (!UserMemory.CopyFrom(payload, out message.Payload))
			{
				Mm.Heap.Free(message);
				return Error(SyscallError.InvalidPointer);
			}
			if (transferHandle != 0)
			{
				message.Transfer = process.Handles.Get(transferHandle);
				if (message.Transfer == null)
				{
					Mm.Heap.Free(message);
					return Error(SyscallError.InvalidHandle);
				}
				message.Transfer.AddReference();
			}
			if (port.Send(message))
				return 0;
			message.Transfer?.Release();
			Mm.Heap.Free(message);
			return Error(SyscallError.Busy);
		}

		// Blocks until a message arrives; returns the handle of the object it carried, 0 if none, or -Timeout
		private static long ReceiveMessage(KProcess process, ulong portHandle, ulong payload, ulong timeoutMs)
		{
			if (process.Handles.Get(portHandle) is not KPort port)
				return Error(SyscallError.InvalidHandle);
			KMessage message;
			while ((message = port.Take()) == null)
			{
				if (!port.Wait(timeoutMs))
					return Error(SyscallError.Timeout);
			}

			long result = 0;
			if (!UserMemory.CopyTo(payload, in message.Payload))
				result = Error(SyscallError.InvalidPointer);
			else if (message.Transfer != null)
				result = process.Handles.Add(message.Transfer);
			message.Transfer?.Release();
			Mm.Heap.Free(message);
			return result;
		}

		private static long DebugPrint(KProcess process, ulong address, ulong length)
		{
			const int MaxLength = 200;
			Span<byte> bytes = stackalloc byte[MaxLength];
			int count = (int)Math.Min(length, MaxLength);
			if (!UserMemory.CopyFrom(bytes.Slice(0, count), address))
				return Error(SyscallError.InvalidPointer);

			SpanWriter line = new SpanWriter(stackalloc char[MaxLength + 32]);
			line.Append('[');
			line.Append(process.Name);
			line.Append("] ");
			for (int i = 0; i < count; i++)
				line.Append((bytes[i] >= 0x20 && bytes[i] < 0x7F) || bytes[i] == 9 ? (char)bytes[i] : '?');
			Log.WriteLine(ref line);
			return count;
		}

		private static long Error(SyscallError error) => -(long)error;

		[RuntimeImport("*", "PhxSyscallEntryAddress")]
		[MethodImpl(MethodImplOptions.InternalCall)]
		private static extern ulong PhxSyscallEntryAddress();
	}
}
