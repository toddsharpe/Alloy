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
	@("seh.exe", "seh.c", "/MT"),
	@("except.exe", "except.cpp", "/MT /EHsc"),
	@("except_md.exe", "except.cpp", "/MD /EHsc"),
	@("threads.exe", "threads.c", "/MT"),
	@("locks.exe", "locks.c synchronization.lib", "/MD"),
	@("plugin.dll", "plugin.c user32.lib", "/MT /LD"),
	@("usedll.exe", "usedll.c `"$Output\plugin.lib`"", "/MT")
)

$lines = @("@echo off", "call `"$vcvars`" >nul 2>&1", "cd /d `"$PSScriptRoot`"")
foreach ($program in $programs)
{
	$lines += "cl /nologo /W3 /O2 $($program[2]) /Fo`"$objects\\`" /Fe`"$Output\$($program[0])`" $($program[1]) >`"$objects\$($program[0]).log`" 2>&1 || (type `"$objects\$($program[0]).log`" & exit /b 1)"
}
# A stock .NET program published with NativeAOT, linked by the same tools since the publish runs in their environment
$lines += "dotnet publish aot\aot.csproj -c Release -p:IlcUseEnvironmentalTools=true -o `"$objects\aot`" --nologo -v:quiet >`"$objects\aot.log`" 2>&1 || (type `"$objects\aot.log`" & exit /b 1)"
$lines += "copy /y `"$objects\aot\aot.exe`" `"$Output\aot.exe`" >nul"
$batch = Join-Path $objects "build.cmd"
Set-Content -Path $batch -Value $lines -Encoding ascii
& cmd.exe /c $batch
if ($LASTEXITCODE -ne 0) { throw "building the Windows test programs failed" }
Get-ChildItem $Output -Include *.exe, *.dll -Name -Recurse -Depth 0 | ForEach-Object { "built $_" }
