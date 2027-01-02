# Writes the small text on the website that tells the installed games about a new version, see Core/Definitive/Platform/Include/Platform/Update.h
#   pwsh update.ps1 -Setup <setup of the new version> -Key <private key> -Out update.txt
#   pwsh update.ps1 -NewKey <file>     makes a private key and shows the public one for Update.cpp
# The private key must never get to the website or into the sources. Whoever has it can give any program to all players.
# Without it the installed games can no longer be told about new versions, so keep a copy at a safe place.
# -From and -Public are for tests.
param([string]$Setup, [string]$Key, [string]$Out, [string]$NewKey, [string]$From = 'https://github.com/sydrvxd/zh-definitive-edition/releases/download', [string]$Public)
$ErrorActionPreference = 'Stop'
function Get-Hex([byte[]]$bytes) { [Convert]::ToHexString($bytes).ToLowerInvariant() }
function Get-PublicKey($ec) { $q = $ec.ExportParameters($false).Q; Get-Hex ($q.X + $q.Y) }

if ($NewKey) {
	if (Test-Path $NewKey) { throw "There is already a key in $NewKey, it stays." }
	$ec = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
	$null = New-Item $NewKey; icacls $NewKey /inheritance:r /grant:r "${env:USERNAME}:F" | Out-Null; if ($LASTEXITCODE) { throw 'The file could not be closed for others.' }
	[IO.File]::WriteAllText($NewKey, $ec.ExportPkcs8PrivateKeyPem() + "`n")
	Get-PublicKey $ec; exit
}

$name = Split-Path $Setup -Leaf
if ($name -notmatch '^ZH-Definitive-Edition-Setup-(\d+\.\d+\.\d+-\d{6})\.exe$') { throw "This is not a setup: $name" }
$version = $Matches[1]
$ec = [Security.Cryptography.ECDsa]::Create(); $ec.ImportFromPem([IO.File]::ReadAllText($Key))
if (-not $Public) { $Public = ([regex]::Matches(([regex]::Match([IO.File]::ReadAllText("$PSScriptRoot\..\..\Core\Definitive\Platform\SDL3\Source\Update.cpp"), 'KEY\[64\] = \{([^}]+)\}').Groups[1].Value), '0x(..)') | ForEach-Object { $_.Groups[1].Value }) -join '' }
if ((Get-PublicKey $ec) -ne $Public) { throw 'The game would not accept this key.' }
$text = @('ZH Definitive Edition update 1', "version $version", "setup $From/v$version/$name", "size $((Get-Item $Setup).Length)", "sha256 $((Get-FileHash $Setup -Algorithm SHA256).Hash.ToLowerInvariant())") -join "`n"
$text += "`n"
$signature = Get-Hex $ec.SignData([Text.Encoding]::ASCII.GetBytes($text), [Security.Cryptography.HashAlgorithmName]::SHA256)
[IO.File]::WriteAllText($Out, "$signature`n$text")
"${Out}: $version"
