# Puts everything that belongs to the game into one folder, ready to be started.
# -Packs: folder with Effects.pack (Tools/EffectMaker) and, only for the own computer, the picture packs. -GamePath: folder of the original game,
# not needed when that game is installed normally.
# -Fill takes the program of build.ps1 -Fill.
param([switch]$Preview, [Parameter(Mandatory)][string]$Out, [string]$Packs, [string]$GamePath, [switch]$Fill)
$ErrorActionPreference = 'Stop'
$build = "$PSScriptRoot\build\win64$($Fill ? '-fill' : '')"
New-Item -ItemType Directory -Force $Out, "$Out\Packs", "$Out\fonts" | Out-Null
Copy-Item "$build\Game\*.exe", "$build\Game\*.dll", "$build\_deps\sdl3-build\SDL3.dll", "$build\_deps\sdl3_image-build\SDL3_image.dll" $Out
Copy-Item "$build\Game\Packs\Core.pack" "$Out\Packs"
Copy-Item "$PSScriptRoot\assets\fonts\*" "$Out\fonts"
Copy-Item "$PSScriptRoot\assets\brand\Splash.bmp", "$PSScriptRoot\LICENSE.md", "$PSScriptRoot\LICENSES.txt", "$PSScriptRoot\CREDITS.md", "$PSScriptRoot$($Preview ? '\assets\preview' : '')\Was ist drin.txt" $Out
# The target may be linked to a pack of another folder. Writing into it would change that one too, so the old link goes first.
if ($Packs) { foreach ($pack in Get-ChildItem "$Packs\*.pack") { $to = "$Out\Packs\$($pack.Name)"; if (Test-Path $to) { Remove-Item $to -Force }; try { New-Item -ItemType HardLink -Path $to -Target $pack.FullName -ErrorAction Stop | Out-Null } catch { Copy-Item $pack.FullName $to } } }
if ($GamePath) { Set-Content "$Out\ZHDefinitive.ini" "[Paths]`r`nAssetPath=$GamePath`r`nGeneralsAssetPath=$GamePath\ZH_Generals" }
