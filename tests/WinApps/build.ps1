# Builds the Windows test programs with the stock MSVC tools, for Windows: nothing here knows about Alloy, which is the point
param([string]$Output = (Join-Path $PSScriptRoot "..\..\build\winapps"))

$ErrorActionPreference = "Stop"
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (!(Test-Path $vswhere)) { throw "vswhere.exe not found; install Visual Studio with the C++ x64 tools" }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
if (!(Test-Path $vcvars)) { throw "vcvars64.bat not found under $vs" }

New-Item -ItemType Directory -Force $Output | Out-Null
$Output = (Resolve-Path $Output).Path
$objects = Join-Path $Output "obj"
New-Item -ItemType Directory -Force $objects | Out-Null

# name, sources and libraries, compiler options
$programs = @(
	@("hello_mt.exe", "hello.c", "/MT"),
	@("hello_md.exe", "hello.c", "/MD"),
	@("crt.exe", "crt.c", "/MD"),
	@("oldcrt.exe", "oldcrt.c /link /NODEFAULTLIB /ENTRY:start /SUBSYSTEM:CONSOLE `"$objects\msvcrt.lib`"", "/GS- /Zl"),
	@("files.exe", "files.c", "/MD"),
	@("text.exe", "text.c user32.lib shlwapi.lib version.lib advapi32.lib", "/MD"),
	@("res.exe", "res.c `"$objects\res.res`" user32.lib version.lib", "/MD"),
	@("proc.exe", "proc.c", "/MD"),
	@("shell.exe", "shell.c", "/MD"),
	@("registry.exe", "registry.c advapi32.lib", "/MD"),
	@("handles.exe", "handles.c", "/MD"),
	@("devices.exe", "devices.c", "/MD"),
	@("ports.exe", "ports.c ws2_32.lib", "/MD"),
	@("seh.exe", "seh.c", "/MT"),
	@("except.exe", "except.cpp", "/MT /EHsc"),
	@("except_md.exe", "except.cpp", "/MD /EHsc"),
	@("cxx.exe", "cxx.cpp", "/MD /EHsc /std:c++17"),
	@("threads.exe", "threads.c", "/MT"),
	@("locks.exe", "locks.c synchronization.lib", "/MD"),
	@("plugin.dll", "plugin.c user32.lib", "/MT /LD"),
	@("usedll.exe", "usedll.c `"$Output\plugin.lib`"", "/MT")
)

$lines = @("@echo off", "call `"$vcvars`" >nul 2>&1", "cd /d `"$PSScriptRoot`"")
# msvcrt.dll has no import library in the SDK, so the one program linked against it brings a list of what it takes
$lines += "lib /nologo /machine:x64 /def:msvcrt.def /out:`"$objects\msvcrt.lib`" >`"$objects\msvcrt.lib.log`" 2>&1 || (type `"$objects\msvcrt.lib.log`" & exit /b 1)"
# The resource test's message tables come from mc.exe and its resources from rc.exe, both the SDK's; resdll.dll is resources and nothing else
$lines += "(mc -U -h `"$objects`" -r `"$objects`" resmsg.mc && mc -A -h `"$objects`" -r `"$objects`" dllmsg.mc && rc /nologo /i `"$objects`" /fo `"$objects\res.res`" res.rc && rc /nologo /i `"$objects`" /fo `"$objects\resdll.res`" resdll.rc && link /nologo /dll /noentry /machine:x64 /out:`"$Output\resdll.dll`" `"$objects\resdll.res`") >`"$objects\res.res.log`" 2>&1 || (type `"$objects\res.res.log`" & exit /b 1)"
foreach ($program in $programs)
{
	$lines += "cl /nologo /W3 /O2 $($program[2]) /Fo`"$objects\\`" /Fe`"$Output\$($program[0])`" $($program[1]) >`"$objects\$($program[0]).log`" 2>&1 || (type `"$objects\$($program[0]).log`" & exit /b 1)"
}
# A stock .NET program published with NativeAOT, linked by the same tools since the publish runs in their environment
$lines += "dotnet publish aot\aot.csproj -c Release -p:IlcUseEnvironmentalTools=true -o `"$objects\aot`" --nologo -v:quiet >`"$objects\aot.log`" 2>&1 || (type `"$objects\aot.log`" & exit /b 1)"
$lines += "copy /y `"$objects\aot\aot.exe`" `"$Output\aot.exe`" >nul"
# Microsoft's C++ runtime DLLs go beside the programs that need them, as an installer would put them: the host loads them like any DLL a program brings
$lines += "for %%f in (msvcp140.dll vcruntime140.dll vcruntime140_1.dll) do copy /y `"%VCToolsRedistDir%x64\Microsoft.VC143.CRT\%%f`" `"$Output\%%f`" >nul || exit /b 1"
# Some of Windows' own tools go along as this machine has them, built for msvcrt.dll like everything Windows ships, each with the language file its text is in: they are copied, never kept in the repository
$lines += "if not exist `"$Output\en-US`" mkdir `"$Output\en-US`""
$lines += "for %%f in (findstr.exe sort.exe where.exe choice.exe timeout.exe hostname.exe cmd.exe find.exe fc.exe more.com tree.com attrib.exe comp.exe ulib.dll reg.exe) do (copy /y `"%SystemRoot%\System32\%%f`" `"$Output\%%f`" >nul || exit /b 1) & if exist `"%SystemRoot%\System32\en-US\%%f.mui`" copy /y `"%SystemRoot%\System32\en-US\%%f.mui`" `"$Output\en-US\%%f.mui`" >nul"
# The files the programs search and read go beside them, the same tree on Windows and on the VM
$lines += "robocopy `"$PSScriptRoot\corpus`" `"$Output\corpus`" /mir /njh /njs /ndl /nfl /np >nul & if errorlevel 8 exit /b 1"
$lines += "robocopy `"$PSScriptRoot\data`" `"$Output\data`" /mir /njh /njs /ndl /nfl /np >nul & if errorlevel 8 exit /b 1"
$batch = Join-Path $objects "build.cmd"
Set-Content -Path $batch -Value $lines -Encoding ascii
& cmd.exe /c $batch
if ($LASTEXITCODE -ne 0) { throw "building the Windows test programs failed" }
Get-ChildItem $Output -Include *.exe, *.dll -Name -Recurse -Depth 0 | ForEach-Object { "built $_" }
