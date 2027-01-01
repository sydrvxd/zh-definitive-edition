# conditions.ps1 : the same match under different conditions that must not matter. Every one is compared with the stored values of Tests/Replays/matches.txt,
# and pairs of players ("pair-...") with different conditions are compared with each other. Windows are kept out of sight (DEFINITIVE_OFFSCREEN).
#   -Only name*    -Match defcon6    -Buildings file with Buildings.pack, it is not a part of every version
#   Conditions with a window need the graphics card: bash /f/ZH-LAN-Build/lock.sh gpu pwsh -File Tests/Lan/conditions.ps1 -Only window*
#   All conditions without a window, no lock needed: -Only [a-v]*   (not [!w]*, that would be the windows)
param([string]$Only = '*', [string]$Match = 'defcon6', [int]$Frames = 0, [int]$Max = 4, [int]$Net = 200, [string]$PairOptions = 'fastorderscash50000', [string]$Buildings = 'F:\ZH-LAN-Build\model\hq\Buildings.pack',
	[string]$Game = "$PSScriptRoot\..\..\build\stage", [string]$Out = "$PSScriptRoot\..\..\build\tests\conditions")
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\games.ps1"
$Game = (Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path

# copies of the program with fewer and with more packs, hard links need no space
function New-Copy($name, [scriptblock]$wanted, $extra) {
	$folder = "$Out\$name"; if (Test-Path $folder) { Remove-Item $folder -Recurse -Force }
	foreach ($file in Get-ChildItem $Game -Recurse -File) {
		$target = $folder + $file.FullName.Substring($Game.Length)
		if ($file.Extension -eq '.pack' -and -not (& $wanted $file.BaseName)) { continue }
		New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null; New-Item -ItemType HardLink -Path $target -Target $file.FullName | Out-Null
	}
	if ($extra -and (Test-Path $extra)) { Copy-Item $extra "$folder\Packs" }
	$folder
}
$plain = New-Copy 'plain' { param($n) $n -in 'Core', 'AdvancedAI' }
$full = New-Copy 'full' { $true } $Buildings

$high = @{ StaticGameLOD = 'VeryHigh'; AntiAliasing = 4; TextureFilter = 'Anisotropic'; AnisotropyLevel = 16; EnablePostProcessing = 'yes'; PostProcessBloom = 'yes'; PostProcessFXAA = 'yes'; PostProcessHDR = 'yes'; AdvancedShadows = 'yes'; AdvancedLighting = 'yes'; WaterReflections = 'yes'; VehicleHeadlights = 'yes'; ExplosionDynamicLights = 'yes'; FPSLimit = 'no' }
$low = @{ StaticGameLOD = 'Low'; DynamicLOD = 'yes'; EnablePostProcessing = 'no'; AdvancedShadows = 'no'; AdvancedLighting = 'no'; WaterReflections = 'no'; TextureReduction = 2 }
$custom = @{ StaticGameLOD = 'Custom'; DynamicLOD = 'yes'; UseShadowVolumes = 'yes'; UseShadowDecals = 'no'; ShowTrees = 'no'; MaxParticleCount = 100; ExtraAnimations = 'no'; HeatEffects = 'no'; BuildingOcclusion = 'no'; ShowSoftWaterEdge = 'no'; UseCloudMap = 'no'; UseLightMap = 'no'; TextureReduction = 1; UseSystemMapDir = 'no'; MaxCameraHeight = 700; TickRate = 60; NativeSimulationRate = 60; SkirmishTickRate = 60; GameSpeed = 60 }
# Units that strike back on their own are a decision of the player and an order for everybody: the match is another one, but it must be the same one on both sides.
$orders = $custom + @{ Retaliation = 'no' }
$window = @{ Window = $true; X = 1280; Y = 720 }
$all = [ordered]@{
	'plain' = @{ Game = $plain }
	'full' = @{ Game = $full }
	'options' = @{ Settings = $custom }
	'dirt-host' = @{ Options = 'dirt' }
	'busy' = @{ Affinity = 1 }
	'before' = @{ Options = 'before2400' }
	'real-time' = @{ Options = 'slow'; Frames = 2400 }
	'window' = $window
	'window-high' = @{ Window = $true; X = 2560; Y = 1440; Settings = $high; Game = $full }
	'window-low' = @{ Window = $true; X = 800; Y = 600; Settings = $low; Game = $plain }
	'window-custom' = @{ Window = $true; X = 1024; Y = 768; Settings = $custom }
	'window-action' = $window + @{ Options = 'action' }
	'window-vulkan' = $window + @{ Driver = 'vulkan' }
	'window-opengl' = $window + @{ Driver = 'opengl' }
	'pair-before' = @(@{}, @{ Options = 'before1500' })
	'pair-before-both' = @(@{ Options = 'before4000' }, @{ Options = 'before900' })
	'pair-dirt' = @(@{ Options = 'dirt' }, @{ Options = 'dirt' })
	'pair-packs' = @(@{ Game = $plain }, @{ Game = $full })
	'pair-options' = @(@{ Settings = $custom }, @{ Settings = $low })
	'pair-retaliation' = @(@{ Settings = $orders }, @{})
	'pair-retaliation-join' = @(@{ Settings = $high }, @{ Settings = $orders })
	'pair-busy' = @(@{}, @{ Affinity = 1 })
	'pair-riders' = @(@{ Options = 'ridersarmyi'; Game = $plain }, @{ Options = 'ridersarmyi'; Game = $full; Settings = $low })
	'pair-loss' = @(@{ Options = 'loss10' }, @{ Options = 'loss10' })
	'window-pair' = @(@{}, $window)
	'window-pair-packs' = @(($window + @{ Game = $plain }), ($window + @{ Game = $full }))
	'window-pair-high' = @(@{ Window = $true; X = 2560; Y = 1440; Settings = $high; Game = $full }, @{ Window = $true; X = 800; Y = 600; Settings = $low; Game = $plain })
}

$line = [IO.File]::ReadAllLines("$PSScriptRoot\..\Replays\matches.txt") | Where-Object { $_ -match "^$([regex]::Escape($Match)) \|" }
$c = @($line -split '\|' | ForEach-Object Trim); $old = @($c[5] -split ' decided ')[0] -split ' '
$jobs = foreach ($name in $all.Keys) {
	if ($name -notlike $Only) { continue }
	$sides = @($all[$name]); $pair = $sides.Count -gt 1; $slots = if ($pair) { $c[2].Substring(0, [Math]::Max(0, $c[2].Length - 3)) } else { $c[2] } # one place for the second person
	$arguments = for ($i = 0; $i -lt $sides.Count; $i++) {
		$s = $sides[$i]; $log = "$Out\$name$(if ($pair) { ".$i" }).log"; $frames_ = if ($s.Frames) { $s.Frames } elseif ($Frames) { $Frames } else { $c[4] }
		$options = "$(if ($pair) { $PairOptions } else { "$(if ($s.Options -ne 'slow') { 'fast' })humans1" })log600$($s.Options)"
		(Get-MatchArgs $(if ($i) { 'simjoin' } else { 'simhost' }) $c[1] $slots $frames_ $c[3] $log $options -Window:([bool]$s.Window)) + $(if ($s.Window) { " -win -xres $($s.X) -yres $($s.Y)" }) + $(if ($s.Driver) { " -graphicsDriver $($s.Driver)" })
	}
	@{ Name = $name; Args = @($arguments); Sides = $sides; Game = @($sides | ForEach-Object { if ($_.Game) { $_.Game } else { $Game } }); Seconds = 240
		Prepare = { param($user, $i, $job) $s = $job.Sides[$i]; if ($s.Settings) { [IO.File]::WriteAllLines("$user\Options.ini", @($s.Settings.Keys | ForEach-Object { "$_ = $($s.Settings[$_])" })) } } }
}
if (-not $jobs) { "nothing with the name $Only"; exit 1 }
Get-ChildItem $Out -File | Where-Object { $_.Name -replace '(\.\d)?\.\w+$' -in $jobs.Name } | Remove-Item -Force
$script:bad = 0
$done = {
	param($job)
	$pair = $job.Sides.Count -gt 1; $a = Read-Match "$Out\$($job.Name)$(if ($pair) { '.0' }).log"
	if ($pair) { $b = Read-Match "$Out\$($job.Name).1.log"; $first = Get-FirstDifference $a $b; $results = "$($a.Result) $($b.Result)"; $count = $a.Frames.Count; $ok = $a.Result -in 'OK', 'GAMEOVER' -and $b.Result -in 'OK', 'GAMEOVER' -and -not (Select-String -Quiet 'REPAIR (?!FILE)|MISMATCH' "$Out\$($job.Name).*.log") }
	else { $new = @($a.Frames.Values); $k = 0; while ($k -lt $new.Count -and $new[$k] -ceq $old[$k]) { $k++ }; $first = if ($k -lt $new.Count) { $k * 600 }; $results = $a.Result; $count = $new.Count; $ok = $a.Result -in 'OK', 'GAMEOVER' }
	for ($i = 0; $i -lt $job.Sides.Count; $i++) { # settings that the game did not read would prove nothing
		$wanted = $job.Sides[$i].Settings; if (-not $wanted) { continue }
		$used = "$(Select-String -List '^OPTIONS ' "$Out\$($job.Name)$(if ($pair) { ".$i" }).log")"
		if ($used -notmatch "lod=$($wanted.StaticGameLOD) " -or ($wanted.Retaliation -and $used -notmatch 'retaliation=0') -or ($wanted.MaxParticleCount -and $used -notmatch "particles=$($wanted.MaxParticleCount) ")) { $ok = $false; $results += ", SETTINGS NOT USED: $($used -replace '.*OPTIONS ')" }
	}
	$ok = $ok -and $null -eq $first -and $count -gt 1; if (-not $ok) { $script:bad++ }
	"{0,-20} {1} {2} checksums, {3}, {4} s, {5} MB{6}" -f $job.Name, $(if ($ok) { 'same     ' } else { 'DIFFERENT' }), $count, $results, [int]$job.Took, [int]$job.Memory, $(if ($null -ne $first) { ", first difference in frame $first" }) | Out-Host
	if ($job.Hung) { 'stopped, it took too long' | Out-Host }; if ($job.Crash) { $job.Crash | Out-Host }
}
$jobs | ForEach-Object { $_.Done = $done }
$seconds = Invoke-Games $jobs -Max $Max -Net $Net -Out $Out -Game $Game
"$(@($jobs).Count) conditions, $bad different, $([int]$seconds) s"
exit $bad
