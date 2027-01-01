# Packs a staged game into one setup file for all players: pwsh setup.ps1 -Stage build/stage
# Only files of the lists below get into the setup. Anything else in the folder stops the script, and the original game is never part of it.
# -Private also packs the picture packs, which are made from pictures of the original game. Only for the own computers, never pass it on.
param([Parameter(Mandatory)][string]$Stage, [string]$Out = "$PSScriptRoot\build\setup", [switch]$Private)
$ErrorActionPreference = 'Stop'
$game = 'ZHDefinitive.exe', 'SDL3.dll', 'SDL3_image.dll', 'avcodec-61.dll', 'avformat-61.dll', 'avutil-59.dll', 'swresample-5.dll', 'swscale-8.dll', 'zlib1.dll',
	'Splash.bmp', 'LICENSE.md', 'CREDITS.md', 'Packs\Core.pack', 'Packs\AdvancedAI.pack', 'Packs\Effects.pack',
	'fonts\arial.ttf', 'fonts\arialbold.ttf', 'fonts\couriernew.ttf', 'fonts\timesnewroman.ttf', 'fonts\fa-brands-400.ttf', 'fonts\LICENSE.liberation', 'fonts\LICENSE.fontawesome'
$pictures = 'Packs\Pictures.pack', 'Packs\MyPictures.pack', 'Packs\Textures.pack', 'Packs\Buildings.pack', 'Packs\BuildingsUSA.pack', 'Packs\BuildingsChina.pack', 'Packs\BuildingsNeutral.pack', 'Packs\MapObjects.pack', 'Packs\Vehicles.pack', 'Packs\Figures.pack' # made from the original game
$local = 'ZHDefinitive.ini' # belongs to this computer, the setup writes its own
$runtime = 'msvcp140.dll', 'msvcp140_atomic_wait.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'

$Stage = (Resolve-Path $Stage).Path.TrimEnd('\')
$there = Get-ChildItem $Stage -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($Stage.Length + 1) }
if ($unknown = $there | Where-Object { $_ -notin $game + $pictures + $local }) { throw "Not on the list of allowed files, nothing was built:`n  $($unknown -join "`n  ")" }
if ($missing = $game | Where-Object { $_ -notin $there }) { throw "Missing in ${Stage}:`n  $($missing -join "`n  ")" }
$packed = @($there | Where-Object { $_ -in $pictures })
if ($packed -and -not $Private) { "Left out, because they are made from the original game: $($packed -join ', ')"; $packed = @() }
if ($Private -and -not $packed) { throw '-Private, but there are no picture packs in the folder.' }

New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
$work = "$Out\work"; if (Test-Path $work) { Remove-Item $work -Recurse -Force }; New-Item -ItemType Directory $work | Out-Null
$exe = "$Stage\ZHDefinitive.exe"; $info = (Get-Item $exe).VersionInfo
$version = '{0}.{1}.{2}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart

# The number that all players compare: six digits from the SHA-256 of all files of the game. FileList.NumberOf in Setup.cs has the same rule.
function Get-Sha($file) { (Get-FileHash $file -Algorithm SHA256).Hash.ToLowerInvariant() }
$items = [Collections.Generic.List[object]]::new()
function Add-Item($kind, $path, $file) { $items.Add([pscustomobject]@{ Kind = $kind; Path = $path; File = $file; Size = (Get-Item $file).Length; Hash = Get-Sha $file }) }
foreach ($p in $game) { Add-Item 'G' $p "$Stage\$p" }
$lines = [string[]]($items | ForEach-Object { "$($_.Path) $($_.Hash)`n" }); [Array]::Sort($lines, [StringComparer]::Ordinal)
$h = [Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes(-join $lines))
$number = '{0:000000}' -f (([uint32]$h[0] * 16777216 + [uint32]$h[1] * 65536 + [uint32]$h[2] * 256 + $h[3]) % 1000000)
foreach ($p in $packed) { Add-Item 'P' $p "$Stage\$p" }

# The game shows the texts of Data\Patch.str. This is how the number gets into its options menu. The file hides one with the same name in
# the original game, which has two labels of its own.
$text = "Version:ProductVersion`r`n`"$version-$number`"`r`nEND`r`n`r`nGUI:CustomMission`r`n`"CUSTOM MISSION`"`r`nEND`r`n`r`nGUI:StartCustomMission`r`n`"START GAME`"`r`nEND`r`n"
[IO.File]::WriteAllText("$work\Patch.str", $text, [Text.Encoding]::ASCII); Add-Item 'V' 'Data\Patch.str' "$work\Patch.str"

# The Visual C++ runtime, which Microsoft allows to pass on with programs. The setup only uses it if Windows does not have it.
$redist = Get-Item 'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT' | Where-Object { $d = $_.FullName; -not ($runtime | Where-Object { -not (Test-Path "$d\$_") }) } |
	Sort-Object { (Get-Item "$($_.FullName)\msvcp140.dll").VersionInfo.FileVersionRaw } | Select-Object -Last 1
if (-not $redist) { throw 'The folder VC\Redist of Visual Studio with the Visual C++ runtime was not found.' }
foreach ($p in $runtime) {
	$f = "$($redist.FullName)\$p"; $s = Get-AuthenticodeSignature $f
	if ($s.Status -ne 'Valid' -or $s.SignerCertificate.Subject -notmatch 'O=Microsoft Corporation') { throw "Not signed by Microsoft: $f" }
	Add-Item 'R' $p $f
}
$v = (Get-Item "$($redist.FullName)\msvcp140.dll").VersionInfo; $runtimeVersion = '{0}.{1}.{2}' -f $v.FileMajorPart, $v.FileMinorPart, $v.FileBuildPart

# ---- compile
$csc = "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe"; $src = "$PSScriptRoot\Tools\Setup"
[IO.File]::WriteAllText("$work\Version.cs", @"
using System.Reflection;
[assembly: AssemblyTitle("ZH Definitive Edition Setup")] [assembly: AssemblyProduct("ZH Definitive Edition")] [assembly: AssemblyDescription("Unofficial, not made or supported by EA")]
[assembly: AssemblyCompany("ZH Definitive Edition")] [assembly: AssemblyCopyright("GPL version 3 or later")] [assembly: AssemblyVersion("$version.0")] [assembly: AssemblyFileVersion("$version.0")] [assembly: AssemblyInformationalVersion("$version-$number")]
[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.6.2")]
"@)
$define = if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe)).Contains('activeCodePage')) { '/define:UTF8GAME' }
function Invoke-Compiler($target, $more) {
	$rsp = "$work\$([IO.Path]::GetFileNameWithoutExtension($target)).rsp"
	Set-Content $rsp (@('/nologo /optimize+ /target:winexe /platform:anycpu /codepage:65001 /warnaserror+ /nowarn:649', "/out:`"$target`"", "/win32icon:`"$PSScriptRoot\Game\Code\Main\Product.ico`"", "/win32manifest:`"$src\Setup.manifest`"", $define,
		'/r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:Microsoft.CSharp.dll /r:Microsoft.VisualBasic.dll') + $more + "`"$src\Setup.cs`"", "`"$work\Version.cs`"") -Encoding utf8BOM
	& $csc /noconfig "@$rsp"; if ($LASTEXITCODE) { throw 'The compiler reports errors.' }
}
Invoke-Compiler "$work\Uninstall.exe" @('/define:UNINSTALLER')
Add-Item 'U' 'Setup\Uninstall.exe' "$work\Uninstall.exe"

$list = @('ZH Definitive Edition', "version $version", "number $number", "runtime $runtimeVersion", "private $([int][bool]$packed)") + ($items | ForEach-Object { "$($_.Kind) $($_.Size) $($_.Hash) $($_.Path)" })
[IO.File]::WriteAllLines("$work\Files.txt", [string[]]$list)
$resources = @("/resource:`"$work\Files.txt`",Files.txt"); $n = 0
foreach ($i in $items) {
	$gz = "$work\$((++$n)).gz"; $in = [IO.File]::OpenRead($i.File); $zip = [IO.Compression.GZipStream]::new([IO.File]::Create($gz), [IO.Compression.CompressionLevel]::Optimal)
	$in.CopyTo($zip); $zip.Dispose(); $in.Dispose(); $resources += "/resource:`"$gz`",`"$($i.Path)`""
}
$name = "ZH-Definitive-Edition-Setup-$version-$number$(if ($packed) { '-PRIVAT-nicht-weitergeben' }).exe"
Invoke-Compiler "$Out\$name" $resources
Remove-Item $work -Recurse -Force
$items | Format-Table Kind, Size, Path | Out-String -Width 120
"$Out\$name"
"$([Math]::Round((Get-Item "$Out\$name").Length / 1MB, 1)) MB, version number $version-$number, SHA-256 $(Get-Sha "$Out\$name")"
