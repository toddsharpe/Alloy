# Alloy

An x64 operating system written in C#, compiled to native code with NativeAOT, running on Hyper-V Gen2. It follows MetalOS's design: a UEFI loader, a higher-half kernel, and ring-3 servers (window manager, network stack) reached through syscalls. Everything above the kernel is a stock .NET program: the apps use the real BCL and GC, linked against a small Win32 layer that turns the runtime's imports into Alloy syscalls.

![The Alloy desktop: terminal, calculator and the Doom fire effect in framed windows](images/desktop.png)

## Devices

Alloy boots as a Hyper-V Generation 2 guest and talks to the hypervisor's synthetic devices directly, over VMBus, with no emulated PC hardware in between.

| Device | What Alloy does with it |
|---|---|
| UEFI | The loader (`BOOTX64.EFI`) self-tests the CoreLib, reads the GOP framebuffer, maps `kernel.exe` and hands it a `BootInfo` |
| x64 CPU | The kernel installs its own descriptor tables, page tables and heap, turns on WP/NX/SMEP/SMAP and XSAVE with AVX, and runs ring-3 processes in their own address spaces with syscalls; every processor the VM has schedules, started through Hyper-V's start-VP hypercall, with IPIs for rescheduling, TLB shootdown and the runtime's write-buffer flush; a fault produces a symbolized bugcheck naming the processor |
| Synthetic timer | Preemptive kernel threads and the scheduler's clock |
| Synthetic video (synthvid) | The framebuffer at the largest mode the host offers, 1920x1080, that the user-mode window manager composites into |
| Synthetic keyboard and mouse | Key and pointer events, including the wheel, routed through the kernel's input ring to the window manager and on to the focused app |
| Synthetic SCSI (storvsc) | The boot disk: the kernel reads its GPT, caches sectors and mounts the FAT32 Alloy partition as the root, where programs read, write, create, rename, delete and list files |
| Synthetic NIC (netvsc) | NVSP 2 with RNDIS inside; the kernel owns the frame rings and hands raw Ethernet frames to the user-mode network stack |
| Integration components | Shutdown, heartbeat, time sync and key-value pairs, so Hyper-V Manager can shut the VM down or restart it cleanly, see that it responds, keep its clock on the host's, and show its name and IP address |
| CMOS RTC | Wall-clock time for `time`, cookies and scripts |
| 16550 UART | COM1, the kernel log, read from the host through a named pipe |

## Apps

`init` starts the window manager and the network stack together in a services domain, one address space the two share, then a terminal in the apps domain, where every program built under the safe-code policy runs by default; a program built with unsafe code gets an address space of its own, as `crash`, `gcstress` and `doom` do. The terminal runs any program on the disk with its output piped into its window, and has `cd`, `pwd`, `ls`, `cat`, `write`, `append`, `mkdir`, `rm` and `mv` built in; each process inherits the current directory of the one that started it.

| App | What it is |
|---|---|
| `wmsvr` | The window manager: compositing, frames, focus, drag, z-order, taskbar, start menu, Alt+Tab and input routing |
| `netsvr` | The network stack: ARP, IPv4, ICMP, UDP and TCP over the kernel's frame rings, serving sockets to other processes |
| `term` | The command shell. What is typed while a program runs is the program's: a line at Enter, the end of its input at Ctrl+D |
| `browser` | A web browser: address bar, back, forward and reload, history, a status line, page loads on their own thread, forms (GET and POST), images, https, and the page's JavaScript running against a DOM |
| `view <url>` | A page rendered into a window, scrolled with the keys and wheel, links followed by clicking |
| `doom` | Ultimate Doom, as doomgeneric compiled as a ring-3 C program, fullscreen; `build.ps1` copies `DOOM.WAD` from a local Steam install when it finds one |
| `calc` | A calculator |
| `fire` | The PSX Doom fire effect |
| `fonttest` | Sample text in the shipped TrueType faces at several sizes |
| `dhcp` | A DHCP client that configures interface 0 |
| `dns <name>` | A name's A records from the configured server |
| `ping <host>` | ICMP echo over a raw socket |
| `tcp <host> <port>` | A stream socket from the terminal: send text or a GET, print what comes back |
| `nettest` | A UDP datagram to the gateway |
| `http <url> [file]` | A fetch: status, headers and the start of the body, or the body saved to a file |
| `html <url>` | An outline of a page: title, headings, links |
| `css <url>` | What the cascade decided for a page's first elements |
| `js [file|url|-e source]` | Runs JavaScript; with no argument, the engine's self-test |
| `ps`, `time`, `hello` | One line per process with its domain, memory and CPU seconds, the RTC time, the obligatory greeting |
| `top [seconds]` | Each processor's load as a bar and the processes using them, redrawn every second |
| `crash`, `ipctest`, `ziptest`, `gcstress`, `domaintest`, `smptest` | Fault handling, port and shared-memory IPC timed across address spaces and inside one domain, the BCL's compression, the GC under interlocked, large-object, syscall and thread-churn load, AVX registers kept live across preemption, and the Win32 layer's thread-suspension self-test (`gcstress 1015` runs worker mask 1 for 15 s; 32 is the self-test), two copies of one image sharing an address space as a domain, Singularity style, and the processors ring 3 sees running in parallel, each proven in a small program |

The apps are built on `Alloy.Sdk`, which holds the windowing and drawing code, the system clipboard (kept by the window server; Ctrl+C and Ctrl+V in the browser and terminal), sockets, an HTTP/1.1 client with keep-alive, a TLS 1.3 client written in C# (X25519, AES-GCM and ChaCha20-Poly1305, SHA-2, HKDF, RSA and ECDSA verification, X.509 chains against the Mozilla root bundle in `/certs`), a cookie jar, an HTML parser, a CSS engine (selectors, the cascade, inheritance, custom properties, media queries), a layout engine (block and inline formatting, floats, tables, flexbox, grid, positioning) with a painter, PNG, GIF, JPEG and WebP decoders, a TrueType rasterizer, a JavaScript engine (a tree-walking interpreter with ES2015+ syntax, modules, generators, async/await, typed arrays, Proxy and the standard library), and the DOM, events, timers, fetch and storage that pages' scripts expect.

## Screenshots

The terminal running `ps`, `dhcp` and `ping` over the Hyper-V synthetic NIC:

![Terminal](images/terminal.png)

The start menu, taskbar and network status in the window manager:

![Start menu](images/start-menu.png)

Ultimate Doom running fullscreen as a ring-3 process:

![Doom](images/doom.png)

## Windows programs

Alloy runs unmodified Windows x64 console programs. When the file a process is created from is a PE image with an import table, which none of Alloy's own images has, the kernel starts `winhost.exe` in its place with the program's path. The host is the Win32 layer plus a loader: it maps the executable at its preferred base, applies relocations, loads the DLLs it names from beside it or from `C:\Windows\System32` (`C:` is the Alloy volume's root), binds imports to the Win32 functions the host exports under the system DLLs' names, sets up thread-local storage and runs TLS callbacks and DLL entry points, then calls the entry point. A function the host doesn't have yet becomes a stub that names itself in the kernel log if it is ever called, so a program finds out what it is missing when it gets there and not at load.

What works today is what a program linked with a static C runtime needs: C and C++ built with `/MT`, including structured exceptions (faults reach `__except` filters, `__finally` blocks run, `longjmp` unwinds) and C++ exceptions through frames with destructors, threads with `__declspec(thread)` data, DLLs loaded by import or by `LoadLibrary`, files and directories, the environment and the command line.

A program that links the C runtime as a DLL (`/MD`) gets it from the host too, which exports the Universal C runtime's names under `ucrtbase.dll` and the `api-ms-win-crt-*` sets: startup and exit in the order the real one keeps (thread-local destructors, `atexit`, streams, DLLs), `argv` parsed by Microsoft's quoting rules, the environment, `printf` in all its forms for narrow and wide text with floating point converted exactly, `FILE` streams with text mode, `strtod` rounded correctly from any number of digits, the string, character, multibyte and conversion functions, `qsort`, `rand` with Microsoft's generator, the math library, `scanf` over strings and streams, `strftime` and the calendar, signals, `setjmp`, and `_beginthreadex`.

C++ programs built `/MD` bring Microsoft's own C++ runtime (`msvcp140.dll`, `vcruntime140.dll`, `vcruntime140_1.dll`) beside them as they do on Windows, and the host loads those DLLs like any others. The standard library then runs on the host's C runtime, locks and file calls: streams and formatting, containers, exceptions thrown in one module and caught in another, run-time type information, `std::thread`, mutexes, condition variables and futures, and `std::filesystem`. Files follow Windows' rules: share modes between the handles of one process, directories opened to be asked about, information by handle, deletion on close and by disposition, the error each refusal gives on Windows, and `FormatMessage` with the system's text for it.

Programs get Windows' locks and its thread pool: slim reader/writer locks, condition variables, one-time initialization and `WaitOnAddress`, all built on one parking lot in the host; semaphores and mutexes, which are kernel objects; names for events, semaphores, mutexes and timers that are the process's own; waitable timers; and the pool's work items, timers and waits with the older `QueueUserWorkItem`, `RegisterWaitForSingleObject` and timer queue calls on the same threads. The time zone is UTC and the language is en-US. A stock .NET program published with NativeAOT for Windows runs on this unmodified: collections, formatting, exceptions, threads, the garbage collector and tasks on the thread pool.

A program can start others and talk to them. `CreateProcess` hands the child's host the whole command line, the environment and the directory in a block the kernel copies into the new process, with pipes or files as its standard streams. There are anonymous pipes and named ones (within one process); reads and writes with an `OVERLAPPED`, which finish at once on a file and stay pending on an empty pipe, with completion routines, alertable waits and `QueueUserAPC`; file mappings, as copies that are written back when a view is flushed or unmapped; and the native calls Rust's standard library makes directly (`NtReadFile`, `NtWriteFile`, `NtCreateFile` and the pipe device). Started by anything but the terminal a program has no console: its streams are pipes, files or the kernel log, and it is told so. The published ripgrep binary runs on this as downloaded: directory walks with ignore files, searches on several threads, memory-mapped files and its error messages.

Go programs run too, which asks for different things. Go's clock reads the page Windows keeps at `0x7FFE0000` in every process without making a call, so the kernel maps one page there read-only into every address space and writes the interrupt time, the system time and the tick count to it on each timer tick, beside the version and processor facts programs look up there. Go's scheduler sleeps on an I/O completion port and wakes itself by posting to it, so the host has ports: a queue of packets behind a handle, posted by hand or by a read or write finishing on a file that joined the port, taken one at a time or several, with the option not to be told of what finished at once. With them come a directory's entries read through its handle (how Go lists one), snapshots of the running processes with each one's parent (the kernel now records it), the sleeps Go uses (a wait on its own process, high-resolution timers, `NtDelayExecution`) and Winsock's start-up, though no sockets yet: a program that asks for one is told the network is down. Two published Go programs run as downloaded: shfmt formats shell scripts and prints diffs, and yq reads and converts YAML and JSON.

Programs built for `msvcrt.dll`, the C runtime Windows itself ships and the one MinGW links against by default, run on the same runtime as the rest: the host exports that DLL's names beside the UCRT's. A `FILE` begins with the fields msvcrt's `getc` and `putc` macros read, kept looking empty so that every character comes through `_filbuf` and `_flsbuf`; `_iob`, `_fmode`, `_environ`, `__argc` and their kin are real variables a program reads directly; `__getmainargs` expands wildcards, quoted or not, as that runtime does; and `printf` under those names formats as msvcrt does, with three digits in an exponent. With it come the calls such programs lean on: the `_spawn` and `_exec` families, `_popen`, `_findfirst`, `_splitpath` and `_fullpath`, descriptors (`_dup`, `_pipe`, `_sopen`), `_ecvt` and `_gcvt`, the multibyte string calls, and the error, gamma and Bessel functions. The text calls of user32, shlwapi and ntdll are there too (`lstrcmp`, `CharUpper`, `wsprintf`, the `Path` and `Str` functions), with `GetDateFormat` and `GetTimeFormat` and imports that are delay-loaded, and `CompareString` orders text the way Windows does for people in place of by code unit: symbols, digits, then letters with case as a tie-break, a hyphen or an apostrophe set aside unless a string sort is asked for. Three published programs run as downloaded, zstd (MinGW on msvcrt), jq (MinGW on the UCRT) and the NASM assembler with its disassembler, and so do two of Windows' own tools, `findstr.exe` and `sort.exe`, copied from the machine that builds the tests.

A program's resources are read as Windows reads them. `FindResource` walks the tree in an image's `.rsrc` section by type, name and language, choosing a language by Windows' rules (the one asked for, else the neutral one; with none asked for, the thread's, then whatever is there), and `LoadString`, `FormatMessage` with a module, the `EnumResource` calls and the version calls (`GetFileVersionInfo`, `VerQueryValue`) are built on it. `LoadLibraryEx` opens a file for its data alone, as it lies on disk or laid out as an image, the low bits of the handle saying which, as on Windows. What a module does not have is looked for in its language file, `en-US\name.exe.mui` beside it, which is where Windows' own tools keep every word they print: with that, `where.exe`, `choice.exe`, `timeout.exe` and `hostname.exe` run, and `findstr.exe` and `sort.exe` print their help and their errors.

Windows' command interpreter runs: `cmd.exe`, the binary from System32, with its built-in commands (`echo`, `set`, `if`, `for` in its forms, `dir`, `type`, `copy`, `ren`, `move`, `del`, `mkdir`, `rd`, `pushd`, `call`, `goto`, `set /a`), batch files with arguments, labels and `exit /b`, redirection to and from files, pipes between programs and between its own commands, `&&` and `||`, and the programs it starts. A program that asks for a command gets it: `system` and `_popen` run `%ComSpec%`, or a `cmd.exe` found as any program is, and `CreateProcess` given a `.cmd` or `.bat` file runs the interpreter on it, as on Windows. Alloy ships no interpreter, so `ComSpec` names the `cmd.exe` beside the program being run when there is one. Windows' own components reach the C runtime by names of their own (`_o_malloc` for `malloc`), which bind to the plain functions, and take the C++ exception runtime from it too, which the host does not have: those functions come from Microsoft's `vcruntime140.dll` when it is beside the program, so `cmd.exe` needs that file there.

The older tools in System32 are built on a library of their own, `ulib.dll`, and run with it copied beside them: `find.exe`, `fc.exe`, `comp.exe`, `attrib.exe`, `tree.com` and `more.com` (a program is one by what is in the file, whatever its name ends in). `more.com` takes arguments only when the registry says command extensions are on, which it does.

There is a registry. Each process starts with the keys a Windows program expects to find, made as it first asks for one: the version of Windows under `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion`, the command interpreter's settings, the code pages, the machine's environment and name, the processors as they describe themselves, the file types `assoc` and `ftype` list, and under `HKEY_CURRENT_USER` a user's `Environment`, `Software` and international settings. What programs write over them is kept in `/etc/registry.reg`, a text file in the manner of a `.reg` file that holds only what differs from the start, a deleted key or value included, and every process reads it again when another has written: what one program sets is there for the next one, and after a restart. A process that changes the registry holds `/etc/registry.lock` open for writing while it does, the kernel letting one process at a time write a file. Volatile keys live in the process that made them. Nobody is told of a change (`RegNotifyChangeKeyValue` never signals), keys have no security, and a 32-bit view of the registry is the same as the 64-bit one. Windows' `reg.exe` works on it: `reg query` with its searches, `add`, `delete`, `copy`, `compare`, `export` and `import`; `save`, `restore`, `load` and `unload` say they are not supported, there being no token to take their privilege with, and `reg flags` shows every flag clear and sets none.

A program started from the terminal has a console. The terminal gives every program it starts three pipes, one of them for what is typed, and tells a Windows program so in its start data with the size of its screen; the host answers the console calls over them. A line is edited and echoed in the terminal and sent when Enter is pressed, so `ReadConsole` and `ReadFile` read lines; Ctrl+Z on a line ends the input as it does on Windows, and Ctrl+D closes it. A program that wants keys (`ReadConsoleInput` and `PeekConsoleInput`, `_getch`, `ReadConsole` with line input off, a wait on the input handle) gets the keys of the line, which is enough for `choice`, `pause`, `timeout` and `more`. What is written with `WriteConsole` or to the standard handles goes out by one pipe, in the order it was written, as UTF-8, and the terminal draws it: carriage returns, backspaces, tabs every eight columns, and the escape sequences for color and for clearing the screen or the rest of a line, which is how `SetConsoleTextAttribute`, `cls` and a line redrawn in place reach it. The host keeps the modes, the size, the cursor's place as its own output moved it, the title and the control handlers. `CONIN$`, `CONOUT$` and `CON` open the console and are devices to the file calls as they are on Windows, in any directory (`copy con file`, `type con`, `echo text > con`). A program started by one that has a console shares it. `cmd.exe` runs at its prompt this way, with the programs started from it. When the terminal's end of the input has gone a read finds nothing more, and a program that reads the console again regardless is told of the close and ended, as Windows ends one whose console window was closed. Not there yet: keys as they are pressed, and so Ctrl+C; the cursor moved anywhere but along its own line; and a console for a program whose streams are all redirected.

`NUL` is the null device, so `> nul`, `2> nul` and `< nul` do what scripts mean by them and leave no file of that name behind. The kernel has the device itself, opened by a call of its own: what is written to it is taken and gone, a read finds its end, and a handle to it is passed to a child like any other. The file calls know its name as Windows 11 does: on its own, with a colon, with a device's prefix or at the end of a path whose directory exists, which is how an old script asks whether a directory is there (`if exist dir\nul`). Its full path is `\\.\nul`, it has a device's attributes, a search finds it as one empty file, `copy nul file` makes an empty file, and it refuses what Windows has it refuse: being emptied, having its end set, a flush, the facts asked of a file by handle, deletion. It is a character device, so the C runtime takes it for a terminal, as on Windows. A child is told which of its streams are the null device, and which are the kernel log, a stream the kernel cannot pass as a handle: untold, a program's errors followed its output to wherever that had been sent.

A handle is a multiple of four, as on Windows, where the two low bits of a handle are the program's own to keep flags in and every call that takes a handle passes them over. The kernel's handle table gives out its slots shifted past those two bits and ignores them in a handle it is given, for every program on Alloy. `cmd.exe` is why: it marks the handle of a program it has started in those bits, and with handles numbered one, two, three it took a program for one it need not wait for.

`scripts\wintest.ps1` builds the programs in `tests\WinApps` with the stock MSVC tools, runs them on the VM and compares each one's output, with that of the programs it starts, and its exit code with what the same binary printed on Windows (`-Capture` records that). `tests\WinApps\fetch.ps1` downloads the published programs the tests also run (ripgrep, shfmt, yq, zstd, jq and NASM, each checked against a pinned SHA-256) into `build\winapps`, where `build.ps1` also copies a few of this machine's own Windows tools (`findstr.exe`, `sort.exe`, `where.exe`, `choice.exe`, `timeout.exe`, `hostname.exe`, `cmd.exe`, and `find.exe`, `fc.exe`, `comp.exe`, `attrib.exe`, `tree.com` and `more.com` with the `ulib.dll` they share, and `reg.exe`) with their language files; none of them is in the repository, a test whose program is absent is skipped, and `-Offline` downloads nothing.

Whether a program has a chance can be asked before it is run. `dotnet run --project tools\ImportCheck -- program.exe` reads the program's import tables and says which functions the host does not have, resolving each DLL as the host's loader would: the host for the system's names, a file for a DLL the program brings, which is then checked too. `-guess` adds the system functions the image merely names, which a program that calls `GetProcAddress` (Go, .NET) may look up as it runs. It reads files and runs nothing, and exits with 1 when something is missing.

## Requirements

- Windows with Hyper-V; being in the Hyper-V Administrators group is enough, no elevation
- .NET 10 SDK (see [global.json](global.json))
- Visual Studio 2022 with the C++ x64 tools (for `ml64` and `link`)

## Build and run

```powershell
scripts\build.ps1                                       # images, then build\Alloy.vhdx: an EFI system partition and the Alloy partition
scripts\new_vm.ps1                                      # once: Gen2 VM 'Alloy', COM1 on \\.\pipe\alloy_com1
scripts\boot_test.ps1 -Until 'Alloy Kernel: ready'  # boot, check COM1, power off
dotnet test tests\Alloy.Tests                         # host tests
scripts\wintest.ps1                                     # Windows programs on the VM, against their output on Windows
```

`scripts\stop_vm.ps1` asks the guest to shut down and turns the VM off if it doesn't. `scripts\read_com1.ps1` dumps raw serial output and `scripts\screenshot.ps1` saves the VM's screen, both useful when a boot hangs before printing a full line. `scripts\send_input.ps1 -Keys Ctrl+Esc,Enter -Click 960,540 -Drag 1200,511,500,200` types, clicks and drags in the running VM. `dotnet run --project tools\PageProbe -- <url>` loads a page on the host with the SDK's parser, cascade, scripts and layout and reports script errors and timings. `tools\UnwindCheck\build.ps1` builds a harness that runs the Win32 layer's RtlVirtualUnwind and Windows' own over every instruction of an image (`unwindcheck.exe <image.exe> <addresses>`, addresses from `dumpbin /DISASM`) and reports where they disagree; the runtime walks managed stacks with it, so it must match exactly.

## Layout

| Path | Contents |
|---|---|
| `src/CoreLib` | The system module compiled into the loader and kernel: `System.*` types, runtime helpers ILC calls, platform layers |
| `src/Arch/x64` | Privileged CPU instructions (MASM) for the loader and kernel |
| `src/Abi` | Contracts shared between the images, the SDK and host tools: syscalls, boot info, PE and symbol formats |
| `src/Shared` | Device code shared by the loader and kernel |
| `src/Boot` | The UEFI loader, `BOOTX64.EFI` |
| `src/Kernel` | The kernel, `kernel.exe`; `Platform` holds the Hyper-V drivers, `Io` the GPT reader, sector cache and FAT32, which the host tests compile too |
| `src/Win32` | The freestanding C and MASM layer that gives NativeAOT's runtime the Win32 imports it expects, on top of syscalls |
| `src/WinHost` | `winhost.exe`, which runs Windows programs: a PE loader, exception dispatch and unwinding, and the Win32 and C runtime functions it exports to them, on top of `src/Win32` |
| `src/Apps` | The ring-3 programs, stock .NET published with NativeAOT, and `Alloy.Sdk` they share |
| `src/User` | Doom (doomgeneric linked into a C# user image with its own small C runtime), the user-mode runtime pieces, and a kernel test image |
| `src/Graphics` | Surfaces, the bitmap font, icons and the theme shared by the kernel console and the apps |
| `src/Root` | Files that go at the Alloy partition's root; `build.ps1` adds `bin` and Doom's data |
| `external` | MetalOS.Doom, the doomgeneric port |
| `tools/BuildImage` | Builds the VHDX: a FAT32 EFI system partition from `build\esp` and a FAT32 Alloy partition from `build\os` |
| `tools/ImportCheck` | Lists the imports of a Windows program that `winhost.exe` does not provide |
| `tools/PageProbe` | Loads real pages on the host through the SDK's web stack |
| `tests/Alloy.Tests` | Host tests over code shared with the images |
| `tests/WinApps` | Windows programs built for Windows, and what each prints there; `scripts\wintest.ps1` runs them on the VM |
