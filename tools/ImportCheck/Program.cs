// Says which of a Windows program's imports winhost.exe could not bind, without running anything: each image's import and delay-import tables against the host's export table, resolved the way the host's loader resolves them
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

internal static class Program
{
	private static readonly StringComparer s_names = StringComparer.OrdinalIgnoreCase;
	private static HashSet<string> s_host;
	private static HashSet<string> s_core;
	private static HashSet<string> s_builtin;
	private static bool s_guess;
	private static bool s_quiet;
	private static readonly Dictionary<string, PeImage> s_system = new Dictionary<string, PeImage>(s_names);

	private static int Main(string[] args)
	{
		string hostPath = null;
		List<string> targets = new List<string>();
		for (int i = 0; i < args.Length; i++)
		{
			if (args[i] == "-host" && i + 1 < args.Length)
				hostPath = args[++i];
			else if (args[i] == "-guess")
				s_guess = true;
			else if (args[i] == "-quiet")
				s_quiet = true;
			else if (args[i].StartsWith('-'))
				return Usage();
			else
				targets.Add(args[i]);
		}
		string root = FindRoot();
		if (targets.Count == 0 || root == null)
			return Usage();
		hostPath ??= Path.Combine(root, "build", "bin", "winhost.exe");
		PeImage host = PeImage.Load(hostPath);
		if (host == null)
		{
			Console.Error.WriteLine("importcheck: " + hostPath + " is not there or not a PE32+ image; run scripts\\build.ps1 first or give -host");
			return 2;
		}
		s_host = new HashSet<string>(host.ExportNames, StringComparer.Ordinal);
		string loader = File.ReadAllText(Path.Combine(root, "src", "WinHost", "module.c"));
		s_core = NameList(loader, "s_coreNames");
		s_builtin = NameList(loader, "s_builtinNames");

		// A directory stands for the programs in it; the DLLs beside a program are checked when something imports from them
		Queue<string> queue = new Queue<string>();
		foreach (string target in targets)
		{
			if (Directory.Exists(target))
			{
				foreach (string file in Directory.GetFiles(target, "*.exe").OrderBy(name => name, s_names))
					queue.Enqueue(Path.GetFullPath(file));
			}
			else
			{
				queue.Enqueue(Path.GetFullPath(target));
			}
		}
		HashSet<string> seen = new HashSet<string>(s_names);
		int lacking = 0;
		while (queue.Count != 0)
		{
			string path = queue.Dequeue();
			if (seen.Add(path))
				lacking += Check(path, queue);
		}
		return lacking == 0 ? 0 : 1;
	}

	private static int Usage()
	{
		Console.Error.WriteLine("usage: ImportCheck [-host winhost.exe] [-guess] [-quiet] <program.exe or directory>...");
		Console.Error.WriteLine("  -guess  also lists system functions the image only names, which it may look up as it runs");
		Console.Error.WriteLine("  -quiet  one line for each image");
		return 2;
	}

	// The repository this tool was built in or is run from: where the host's loader source is
	private static string FindRoot()
	{
		foreach (string start in new[] { Directory.GetCurrentDirectory(), AppContext.BaseDirectory })
		{
			for (DirectoryInfo at = new DirectoryInfo(start); at != null; at = at.Parent)
			{
				if (File.Exists(Path.Combine(at.FullName, "src", "WinHost", "module.c")))
					return at.FullName;
			}
		}
		Console.Error.WriteLine("importcheck: src\\WinHost\\module.c was not found above the current directory");
		return null;
	}

	// One of the loader's lists of the DLL names the host answers to
	private static HashSet<string> NameList(string source, string variable)
	{
		Match list = Regex.Match(source, variable + @"\[\]\s*=\s*\{(.*?)\};", RegexOptions.Singleline);
		HashSet<string> names = new HashSet<string>(s_names);
		foreach (Match name in Regex.Matches(list.Groups[1].Value, "\"([^\"]+)\""))
			names.Add(name.Groups[1].Value);
		return names;
	}

	private static string BaseName(string dll)
	{
		int dot = dll.IndexOf('.');
		return dot < 0 ? dll : dll.Substring(0, dot);
	}

	private static bool IsApiSet(string dll) => dll.StartsWith("api-ms-", StringComparison.OrdinalIgnoreCase) || dll.StartsWith("ext-ms-", StringComparison.OrdinalIgnoreCase);

	// The same DLL of this machine's Windows, for an ordinal's name and for the names a program might look up
	private static PeImage SystemImage(string dll)
	{
		string file = dll.Contains('.') ? dll : dll + ".dll";
		if (!s_system.TryGetValue(file, out PeImage image))
		{
			string path = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), file);
			image = File.Exists(path) ? PeImage.Load(path) : null;
			s_system[file] = image;
		}
		return image;
	}

	// The host binds a name to the function it keeps for that one DLL, dll$name, before the one every DLL shares; the UCRT's _o_ names are the plain ones; and what the C runtime's names still lack comes from Microsoft's C++ runtime DLLs when they are beside the program
	private static bool HostHas(string dll, string name, string directory = null)
	{
		if (s_host.Contains(BaseName(dll).ToLowerInvariant() + "$" + name) || s_host.Contains(name))
			return true;
		if (name.StartsWith("_o_", StringComparison.Ordinal) && HostHas(dll, name.Substring(3), directory))
			return true;
		bool runtime = dll.StartsWith("api-ms-win-crt-", StringComparison.OrdinalIgnoreCase) || dll.StartsWith("ucrtbase", StringComparison.OrdinalIgnoreCase) || dll.StartsWith("msvcrt", StringComparison.OrdinalIgnoreCase);
		if (!runtime || directory == null)
			return false;
		foreach (string library in new[] { "vcruntime140.dll", "vcruntime140_1.dll" })
		{
			PeImage image = File.Exists(Path.Combine(directory, library)) ? PeImage.Load(Path.Combine(directory, library)) : null;
			if (image != null && image.ExportNames.Contains(name))
				return true;
		}
		return false;
	}

	private static int Check(string path, Queue<string> queue)
	{
		string label = Path.GetFileName(path);
		PeImage image = PeImage.Load(path);
		if (image == null)
		{
			Console.WriteLine(label + ": not a PE32+ x64 image");
			return 1;
		}
		string directory = Path.GetDirectoryName(path);
		// One of Windows' own programs sits among the system's DLLs, which are not its to bring along
		bool amongSystem = directory.StartsWith(Environment.GetFolderPath(Environment.SpecialFolder.Windows), StringComparison.OrdinalIgnoreCase);
		SortedDictionary<string, SortedSet<string>> missing = new SortedDictionary<string, SortedSet<string>>(s_names);
		HashSet<string> dlls = new HashSet<string>(s_names);
		int total = 0, lacking = 0;
		foreach (PeImport import in image.Imports)
		{
			total++;
			dlls.Add(import.Dll);
			string file = import.Dll.Contains('.') ? import.Dll : import.Dll + ".dll";
			string beside = Path.Combine(directory, file);
			bool core = IsApiSet(file) || s_core.Contains(BaseName(file));
			string problem = null;
			if (!core && !amongSystem && File.Exists(beside))
			{
				// The program's own DLL: the host loads it like any other, so the question passes to that DLL's imports
				queue.Enqueue(beside);
				PeImage own = PeImage.Load(beside);
				if (own != null && import.Name != null && !own.ExportNames.Contains(import.Name))
					problem = import.Name + " (not exported by the DLL beside the program)";
			}
			else if (!core && !s_builtin.Contains(BaseName(file)))
			{
				problem = "(the DLL is not on the disk and the host does not stand in for it)";
			}
			else
			{
				string name = import.Name;
				if (name == null)
				{
					// Only the ordinals of Winsock and of the lockdown policy are known to the host; the name comes from this machine's copy of the DLL
					PeImage real = SystemImage(file);
					string known = real != null && real.OrdinalNames.TryGetValue(import.Ordinal, out string found) ? found : null;
					bool winsock = s_names.Equals(BaseName(file), "ws2_32") || s_names.Equals(BaseName(file), "wsock32") || s_names.Equals(BaseName(file), "wldp");
					if (!winsock || known == null || !HostHas(file, known))
						problem = "#" + import.Ordinal + (known != null ? " (" + known + (winsock ? ")" : ", by ordinal, which the host binds for Winsock only)") : "");
				}
				else if (!HostHas(file, name, amongSystem ? null : directory))
				{
					problem = name;
				}
			}
			if (problem == null)
				continue;
			lacking++;
			if (!missing.TryGetValue(import.Dll + (import.Delayed ? " (delay-loaded)" : ""), out SortedSet<string> names))
				missing[import.Dll + (import.Delayed ? " (delay-loaded)" : "")] = names = new SortedSet<string>(StringComparer.Ordinal);
			names.Add(problem);
		}
		Console.WriteLine(label + ": " + total + " imports from " + dlls.Count + " DLLs, " + (lacking == 0 ? "all in the host" : lacking + " not in the host"));
		if (!s_quiet)
		{
			foreach (KeyValuePair<string, SortedSet<string>> entry in missing)
				Console.WriteLine("    " + entry.Key + ": " + string.Join(" ", entry.Value));
		}
		if (s_guess && !s_quiet)
			Guess(image);
		return lacking;
	}

	// Names of real system functions that occur in the image's bytes and that the host lacks: a program that calls GetProcAddress needs no import, and Go's strings have no terminators, so any occurrence counts
	private static void Guess(PeImage image)
	{
		string text = Encoding.Latin1.GetString(image.Data);
		HashSet<string> imported = new HashSet<string>(image.Imports.Where(import => import.Name != null).Select(import => import.Name), StringComparer.Ordinal);
		SortedSet<string> candidates = new SortedSet<string>(s_names) { "kernel32.dll", "kernelbase.dll", "ntdll.dll" };
		foreach (Match match in Regex.Matches(text, @"[A-Za-z0-9_\-]{2,40}\.dll", RegexOptions.IgnoreCase))
			candidates.Add(match.Value);
		HashSet<string> told = new HashSet<string>(StringComparer.Ordinal);
		foreach (string dll in candidates)
		{
			PeImage real = SystemImage(dll);
			if (real == null || s_names.Equals(Path.GetDirectoryName(real.Path), Path.GetDirectoryName(image.Path)) || File.Exists(Path.Combine(Path.GetDirectoryName(image.Path), dll)))
				continue;
			SortedSet<string> named = new SortedSet<string>(StringComparer.Ordinal);
			foreach (string name in real.ExportNames)
			{
				if (name.Length >= 8 && !imported.Contains(name) && !HostHas(dll, name) && !told.Contains(name) && text.Contains(name, StringComparison.Ordinal))
					named.Add(name);
			}
			told.UnionWith(named);
			if (named.Count != 0)
				Console.WriteLine("    named in the image, perhaps looked up as it runs, " + dll + ": " + string.Join(" ", named));
		}
	}
}

internal sealed class PeImport
{
	public string Dll;
	public string Name;
	public ushort Ordinal;
	public bool Delayed;
}

// The parts of a PE32+ image the check reads: what it imports and what it exports
internal sealed class PeImage
{
	public string Path;
	public byte[] Data;
	public readonly List<PeImport> Imports = new List<PeImport>();
	public readonly HashSet<string> ExportNames = new HashSet<string>(StringComparer.Ordinal);
	public readonly Dictionary<ushort, string> OrdinalNames = new Dictionary<ushort, string>();

	private readonly List<(uint Address, uint Size, uint Raw, uint RawSize)> _sections = new List<(uint, uint, uint, uint)>();

	// Null when the file is missing, cut short or anything but an x64 image
	public static PeImage Load(string path)
	{
		try
		{
			PeImage image = new PeImage { Path = path, Data = File.ReadAllBytes(path) };
			return image.Parse() ? image : null;
		}
		catch (Exception error) when (error is IOException || error is UnauthorizedAccessException || error is ArgumentException || error is IndexOutOfRangeException)
		{
			return null;
		}
	}

	private uint U32(long offset) => BitConverter.ToUInt32(Data, checked((int)offset));

	private ushort U16(long offset) => BitConverter.ToUInt16(Data, checked((int)offset));

	// A file offset for an address in the loaded image, or -1 when no section holds it
	private long Offset(uint rva)
	{
		foreach ((uint address, uint size, uint raw, uint rawSize) in _sections)
		{
			if (rva >= address && rva < address + Math.Max(size, rawSize))
				return rva - address < rawSize ? raw + (rva - address) : -1;
		}
		return -1;
	}

	private string Text(uint rva)
	{
		long start = Offset(rva);
		if (start < 0)
			return "";
		int end = (int)start;
		while (end < Data.Length && Data[end] != 0)
			end++;
		return Encoding.ASCII.GetString(Data, (int)start, end - (int)start);
	}

	private bool Parse()
	{
		if (Data.Length < 0x40 || U16(0) != 0x5A4D)
			return false;
		long pe = U32(0x3C);
		if (pe + 24 + 240 > Data.Length || U32(pe) != 0x4550 || U16(pe + 4) != 0x8664 || U16(pe + 24) != 0x20B)
			return false;
		int sectionCount = U16(pe + 6);
		long optional = pe + 24;
		long table = optional + U16(pe + 20);
		for (int i = 0; i < sectionCount; i++)
		{
			long section = table + i * 40;
			_sections.Add((U32(section + 12), U32(section + 8), U32(section + 20), U32(section + 16)));
		}
		uint directories = U32(optional + 108);
		if (directories > 0)
			ReadExports(U32(optional + 112));
		if (directories > 1)
			ReadImports(U32(optional + 112 + 8));
		if (directories > 13)
			ReadDelayImports(U32(optional + 112 + 13 * 8));
		return true;
	}

	private void ReadExports(uint rva)
	{
		long at = rva == 0 ? -1 : Offset(rva);
		if (at < 0)
			return;
		uint ordinalBase = U32(at + 16);
		uint names = U32(at + 24);
		long nameTable = Offset(U32(at + 32));
		long ordinalTable = Offset(U32(at + 36));
		for (uint i = 0; i < names && nameTable >= 0 && ordinalTable >= 0; i++)
		{
			string name = Text(U32(nameTable + i * 4));
			ExportNames.Add(name);
			OrdinalNames[(ushort)(ordinalBase + U16(ordinalTable + i * 2))] = name;
		}
	}

	// A lookup table's entries: a name behind a hint, or an ordinal when the top bit is set
	private void ReadThunks(string dll, uint rva, bool delayed)
	{
		long at = rva == 0 ? -1 : Offset(rva);
		for (; at >= 0 && at + 8 <= Data.Length; at += 8)
		{
			ulong entry = BitConverter.ToUInt64(Data, (int)at);
			if (entry == 0)
				break;
			if ((entry >> 63) != 0)
				Imports.Add(new PeImport { Dll = dll, Ordinal = (ushort)entry, Delayed = delayed });
			else
				Imports.Add(new PeImport { Dll = dll, Name = Text((uint)entry + 2), Delayed = delayed });
		}
	}

	private void ReadImports(uint rva)
	{
		long at = rva == 0 ? -1 : Offset(rva);
		for (; at >= 0 && at + 20 <= Data.Length && U32(at + 12) != 0; at += 20)
			ReadThunks(Text(U32(at + 12)), U32(at) != 0 ? U32(at) : U32(at + 16), false);
	}

	// Delay-load descriptors, in the form every x64 image uses: addresses relative to the image
	private void ReadDelayImports(uint rva)
	{
		long at = rva == 0 ? -1 : Offset(rva);
		for (; at >= 0 && at + 32 <= Data.Length && U32(at + 4) != 0; at += 32)
		{
			if ((U32(at) & 1) != 0)
				ReadThunks(Text(U32(at + 4)), U32(at + 16), true);
		}
	}
}
