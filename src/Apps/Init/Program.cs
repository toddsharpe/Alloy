using System;
using Alloy.Sdk;

namespace Alloy.Apps.Init
{
	// The first process, as MetalOS's init: the window manager first so it owns the screen and serves "wm", and the network stack, together in a services domain;
	// then an apps domain every domain-safe program starts in by default, the terminal first
	internal static class Program
	{
		private static int Main()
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
			return 0;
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
