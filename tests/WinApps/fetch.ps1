# Downloads the published Windows programs the host is also tested with into build\winapps: each is the file its project released, checked against the SHA-256 recorded here, and none of them is in the repository
param([string]$Output = (Join-Path $PSScriptRoot "..\..\build\winapps"))

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

# name in build\winapps, the download, its SHA-256, and the file inside it when it is an archive
$downloads = @(
	@("rg.exe", "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-x86_64-pc-windows-msvc.zip", "f418ae83e63046a94a7b5f3a44bf3a169f66e689164856ecee02547131c73931", "ripgrep-16.0.0-x86_64-pc-windows-msvc\rg.exe"),
	@("shfmt.exe", "https://github.com/mvdan/sh/releases/download/v3.15.0/shfmt_v3.15.0_windows_amd64.exe", "78a8d36b2e43fb791f47e34a8185f0252da0111dba89f86bc66482d0815859a5", ""),
	@("yq.exe", "https://github.com/mikefarah/yq/releases/download/v4.54.3/yq_windows_amd64.exe", "066ea0a09a282e47588ec1e1867280ff5ede458f7183617a2d99012e4e34f18a", ""),
	@("zstd.exe", "https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-v1.5.7-win64.zip", "acb4e8111511749dc7a3ebedca9b04190e37a17afeb73f55d4425dbf0b90fad9", "zstd-v1.5.7-win64\zstd.exe"),
	@("jq.exe", "https://github.com/jqlang/jq/releases/download/jq-1.8.1/jq-windows-amd64.exe", "23cb60a1354eed6bcc8d9b9735e8c7b388cd1fdcb75726b93bc299ef22dd9334", ""),
	@("nasm.exe", "https://www.nasm.us/pub/nasm/releasebuilds/2.16.03/win64/nasm-2.16.03-win64.zip", "3ee4782247bcb874378d02f7eab4e294a84d3d15f3f6ee2de2f47a46aa7226e6", "nasm-2.16.03\nasm.exe"),
	@("ndisasm.exe", "https://www.nasm.us/pub/nasm/releasebuilds/2.16.03/win64/nasm-2.16.03-win64.zip", "3ee4782247bcb874378d02f7eab4e294a84d3d15f3f6ee2de2f47a46aa7226e6", "nasm-2.16.03\ndisasm.exe")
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
	$source = $archive
	if ($member)
	{
		$unpacked = Join-Path $cache ([IO.Path]::GetFileNameWithoutExtension($archive))
		if (!(Test-Path (Join-Path $unpacked $member))) { Expand-Archive -Path $archive -DestinationPath $unpacked -Force }
		$source = Join-Path $unpacked $member
	}
	Copy-Item $source (Join-Path $Output $name) -Force
	"fetched $name"
}
