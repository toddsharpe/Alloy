# Downloads the published Windows programs the host is also tested with into build\winapps: each is the file its project released, checked against the SHA-256 recorded here, and none of them is in the repository
param([string]$Output = (Join-Path $PSScriptRoot "..\..\build\winapps"))

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

# name in build\winapps, the archive, its SHA-256, the file inside it
$downloads = @(
	@("rg.exe", "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-x86_64-pc-windows-msvc.zip", "f418ae83e63046a94a7b5f3a44bf3a169f66e689164856ecee02547131c73931", "ripgrep-16.0.0-x86_64-pc-windows-msvc\rg.exe")
)

New-Item -ItemType Directory -Force $Output | Out-Null
$Output = (Resolve-Path $Output).Path
$cache = Join-Path $Output "obj\downloads"
New-Item -ItemType Directory -Force $cache | Out-Null
foreach ($download in $downloads)
{
	$name, $url, $hash, $member = $download
	$archive = Join-Path $cache ([IO.Path]::GetFileName($url))
	if (!(Test-Path $archive) -or (Get-FileHash $archive -Algorithm SHA256).Hash -ne $hash) { Invoke-WebRequest -Uri $url -OutFile $archive -UseBasicParsing }
	if ((Get-FileHash $archive -Algorithm SHA256).Hash -ne $hash) { throw "fetch: $archive does not have the SHA-256 recorded for it" }
	$unpacked = Join-Path $cache ([IO.Path]::GetFileNameWithoutExtension($archive))
	if (!(Test-Path (Join-Path $unpacked $member))) { Expand-Archive -Path $archive -DestinationPath $unpacked -Force }
	Copy-Item (Join-Path $unpacked $member) (Join-Path $Output $name) -Force
	"fetched $name"
}
