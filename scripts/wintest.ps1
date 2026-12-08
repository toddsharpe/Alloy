param(
	[switch]$Capture,
	[switch]$NoBuild,
	[switch]$Offline,
	[int]$Seconds = 120,
	[string]$Only = ''
)

# Runs the Windows test programs (tests\WinApps) on the VM and compares each one's output and exit code with what it does on Windows; -Capture records that from this machine, -Only names one test, -Offline downloads nothing
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$tests = Join-Path $root 'tests\WinApps'
$expected = Join-Path $tests 'expected'
$apps = Join-Path $root 'build\winapps'

if (-not $NoBuild)
{
	& (Join-Path $tests 'build.ps1') -Output $apps | Out-Null
	if (-not $Offline) { & (Join-Path $tests 'fetch.ps1') -Output $apps | Out-Null }
}

# A line of tests.txt is a command, or "name: command" when one program is run more than once; the name is the expected file's
$all = @()
foreach ($line in Get-Content (Join-Path $tests 'tests.txt'))
{
	$text = $line.Trim()
	if (-not $text -or $text.StartsWith('#')) { continue }
	$name = $null
	if ($text -match '^(\w+):\s+(.+)$') { $name = $Matches[1]; $text = $Matches[2] }
	$program = ($text -split ' ')[0]
	if (-not $name) { $name = [IO.Path]::GetFileNameWithoutExtension($program) }
	$all += [pscustomobject]@{ Name = $name; Program = $program; Command = $text }
}
if ($Only) { $all = @($all | Where-Object { $_.Name -like "$Only*" }) }
# A published program that has not been downloaded is left out, not failed
$commands = @()
foreach ($test in $all)
{
	if (Test-Path (Join-Path $apps $test.Program)) { $commands += $test } else { "wintest: skip  $($test.Name) ($($test.Program) is not in build\winapps; tests\WinApps\fetch.ps1 downloads it)" }
}
if ($commands.Count -eq 0) { throw 'wintest: no tests' }

if ($Capture)
{
	New-Item -ItemType Directory -Force $expected | Out-Null
	foreach ($test in $commands)
	{
		Push-Location $apps
		$output = & cmd.exe /c ".\$($test.Command) 2>&1"
		Pop-Location
		$lines = @($output | ForEach-Object { "$_".TrimEnd() }) + "exit $LASTEXITCODE"
		Set-Content -Path (Join-Path $expected "$($test.Name).txt") -Value $lines -Encoding ascii
		"wintest: captured $($test.Name) ($($lines.Count) lines)"
	}
	return
}

# The VM runs the list from the disk; init runs each command from the list's directory, so a program finds the DLLs and the files beside it
Set-Content -Path (Join-Path $apps 'tests.txt') -Value ($commands | ForEach-Object { "/winapps/$($_.Command)" }) -Encoding ascii
if (-not $NoBuild)
{
	& (Join-Path $PSScriptRoot 'build.ps1') -KernelArgs 'run=@/winapps/tests.txt' | Select-Object -Last 1
	if ($LASTEXITCODE -ne 0) { throw 'wintest: build failed' }
	# The compilers' servers stay resident after a build and can hold the memory the VM needs to start
	& dotnet build-server shutdown | Out-Null
}
$log = Join-Path $root 'build\wintest.log'
& (Join-Path $PSScriptRoot 'boot_test.ps1') -Seconds $Seconds -Until 'init: run done' -Log $log 6>$null | Out-Null
$bootFailed = $LASTEXITCODE -ne 0

# A run's lines are the kernel log's "[program] text" between "init: run <command>" and "init: run exited <code>", the runs being in the list's order. The program may be any in build\winapps, since a test may start others (a command interpreter does little else), and never one of the system's own
$started = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
Get-ChildItem $apps -File | ForEach-Object { [void]$started.Add($_.Name) }
$failures = 0
$index = -1
$program = $null
$actual = @{}
foreach ($line in Get-Content $log)
{
	$text = $line -replace '^\[[ 0-9.]+\] ', ''
	if ($text -match '^\[init\.exe\] init: run /winapps/') { $index++; $program = $commands[$index].Program; $actual[$index] = @(); continue }
	if ($null -eq $program) { continue }
	if ($text -match '^\[init\.exe\] init: run exited (-?\d+)') { $actual[$index] += "exit $([uint32]([int64]$Matches[1] -band 0xFFFFFFFFL))"; $program = $null; continue }
	if ($text -match '^\[([^\]]+)\](?: (.*))?$' -and $started.Contains($Matches[1])) { $actual[$index] += "$($Matches[2])".TrimEnd() }
}
for ($t = 0; $t -lt $commands.Count; $t++)
{
	$name = $commands[$t].Name
	$file = Join-Path $expected "$name.txt"
	$want = if (Test-Path $file) { @(Get-Content $file) } else { @('(no expected output recorded)') }
	$got = if ($actual[$t]) { @($actual[$t]) } else { @('(did not run)') }
	$difference = Compare-Object $want $got -SyncWindow 0
	if ($null -eq $difference -and $want.Count -eq $got.Count) { "wintest: pass  $name"; continue }
	$failures++
	"wintest: FAIL  $name"
	for ($i = 0; $i -lt [Math]::Max($want.Count, $got.Count); $i++)
	{
		if ($i -ge $want.Count) { "    unexpected: $($got[$i])" }
		elseif ($i -ge $got.Count) { "    missing:    $($want[$i])" }
		elseif ($want[$i] -cne $got[$i]) { "    expected:   $($want[$i])"; "    got:        $($got[$i])" }
	}
}
"wintest: $($commands.Count - $failures) of $($commands.Count) passed, log at $log"
if ($failures -ne 0 -or $bootFailed) { exit 1 }
