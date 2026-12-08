param(
	[switch]$Capture,
	[switch]$NoBuild,
	[int]$Seconds = 120,
	[string]$Only = ''
)

# Runs the Windows test programs (tests\WinApps) on the VM and compares each one's output and exit code with what it does on Windows; -Capture records that from this machine, -Only names one test
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$tests = Join-Path $root 'tests\WinApps'
$expected = Join-Path $tests 'expected'
$apps = Join-Path $root 'build\winapps'

if (-not $NoBuild) { & (Join-Path $tests 'build.ps1') -Output $apps | Out-Null }
$commands = @(Get-Content (Join-Path $tests 'tests.txt') | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') })
if ($Only) { $commands = @($commands | Where-Object { ($_ -split ' ')[0] -like "$Only*" }) }
if ($commands.Count -eq 0) { throw 'wintest: no tests' }

if ($Capture)
{
	New-Item -ItemType Directory -Force $expected | Out-Null
	foreach ($command in $commands)
	{
		$name = ($command -split ' ')[0]
		Push-Location $apps
		$output = & cmd.exe /c ".\$command 2>&1"
		Pop-Location
		$lines = @($output | ForEach-Object { "$_".TrimEnd() }) + "exit $LASTEXITCODE"
		Set-Content -Path (Join-Path $expected ([IO.Path]::ChangeExtension($name, '.txt'))) -Value $lines -Encoding ascii
		"wintest: captured $name ($($lines.Count) lines)"
	}
	return
}

# The VM runs the list from the disk, each command from /winapps so a program finds the DLLs beside it
Set-Content -Path (Join-Path $apps 'tests.txt') -Value ($commands | ForEach-Object { "/winapps/$_" }) -Encoding ascii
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

# A program's lines are the kernel log's "[name] text" between "init: run <command>" and "init: run exited <code>"
$failures = 0
$current = $null
$actual = @{}
foreach ($line in Get-Content $log)
{
	$text = $line -replace '^\[[ 0-9.]+\] ', ''
	if ($text -match '^\[init\.exe\] init: run /winapps/(\S+)') { $current = $Matches[1]; $actual[$current] = @(); continue }
	if ($null -eq $current) { continue }
	if ($text -match '^\[init\.exe\] init: run exited (-?\d+)') { $actual[$current] += "exit $([uint32]([int64]$Matches[1] -band 0xFFFFFFFFL))"; $current = $null; continue }
	if ($text.StartsWith("[$current] ")) { $actual[$current] += $text.Substring($current.Length + 3).TrimEnd() }
	elseif ($text -eq "[$current]") { $actual[$current] += '' }
}
foreach ($command in $commands)
{
	$name = ($command -split ' ')[0]
	$want = @(Get-Content (Join-Path $expected ([IO.Path]::ChangeExtension($name, '.txt'))))
	$got = @($actual[$name])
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
