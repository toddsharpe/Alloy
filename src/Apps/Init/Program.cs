using System;
using Alloy.Sdk;

namespace Alloy.Apps.Init
{
	// The first process, as MetalOS's init: the window manager first so it owns the screen and serves "wm", and the network stack, together in a services domain;
	// then an apps domain every domain-safe program starts in by default, the terminal first
	internal static class Program
	{
		private static int Main(string[] arguments)
		{
			Console.WriteLine("init: Alloy user mode is up");
			long services = Domain.Create();
			long apps = Domain.Create();
			if (services < 0 || apps < 0)
			{
				Console.WriteLine("init: could not create the domains, every program gets its own address space");
				services = 0;
				apps = 0;
			}
			Start(services, "wmsvr.exe");
			Start(services, "netsvr.exe");
			if (apps != 0)
				Domain.SetDefault(apps);
			Start(0, "term.exe");
			Console.WriteLine("init: started the window manager, the network stack and the terminal");
			if (arguments.Length > 0)
				RunAll(string.Join(' ', arguments));
			return 0;
		}

		// The kernel's run= argument, for tests that boot the VM: one command, or @ and a file of them, a line each
		private static void RunAll(string argument)
		{
			if (!argument.StartsWith('@'))
			{
				Run(argument);
				return;
			}
			string path = argument.Substring(1);
			byte[] list = File.ReadAllBytes(path);
			if (list == null)
			{
				Console.WriteLine($"init: could not read {path}");
				return;
			}
			// The commands run from the list's own directory, so a relative path in one means the same here as where the list was written
			int slash = path.LastIndexOf('/');
			if (slash > 0)
				Directory.SetCurrent(path.Substring(0, slash));
			foreach (string line in System.Text.Encoding.ASCII.GetString(list).Split('\n'))
			{
				string commandLine = line.Trim();
				if (commandLine.Length == 0 || commandLine[0] == '#')
					continue;
				Console.WriteLine($"init: run {commandLine}");
				Run(commandLine);
			}
			Console.WriteLine("init: run done");
		}

		// One command with its output on the kernel log, and its exit code there when it ends
		private static void Run(string commandLine)
		{
			long process = Kernel.CreateProcess(commandLine);
			if (process < 0)
			{
				Console.WriteLine($"init: could not run {commandLine}");
				return;
			}
			Kernel.Wait(process);
			Console.WriteLine($"init: run exited {Kernel.ExitCode(process)}");
			Kernel.Close(process);
		}

		// Into the domain, or wherever the kernel's default puts it when there is none
		private static void Start(long domain, string name)
		{
			long process = domain != 0 ? Domain.StartIn(domain, name) : Kernel.CreateProcess(name);
			if (process < 0)
				Console.WriteLine($"init: could not start {name}");
			else
				Kernel.Close(process);
		}
	}
}
