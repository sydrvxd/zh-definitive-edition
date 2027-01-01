# endurance.ps1 : long matches with 8 players without pictures. Shows memory and speed over the time, so that leaks and things that get slower are seen.
#   -Frames 60000   -Only name*   -Max 4   -Pair: two persons that give orders, with a repair every 15000 frames (a big state must be sent)
param([int]$Frames = 60000, [string]$Only = '*', [int]$Max = 4, [int]$Net = 190, [switch]$Pair, [int]$Seconds = 1500, [string]$Game = "$PSScriptRoot\..\..\build\stage", [string]$Out = "$PSScriptRoot\..\..\build\tests\endurance")
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\games.ps1"
$Game = (Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
$matches_ = 'whiteout|Ha-He-Hi-Hd-Hf-Hj-Hh-|4001', 'twilight flame|Hb-Hg-Hk-Hc-Hl-He-Hi-|4002', 'iron dragon|Hl-Hh-Ha-Hj-Hd-Hf-Hk-|4003', 'fortress avalanche|He-Hi-Hc-Hg-Hl-Hb-Hj-|4004'
$jobs = foreach ($m in $matches_) {
	$map, $slots, $seed = $m -split '\|'; $name = ($map -replace ' ', '-') + $(if ($Pair) { '-pair' }); if ($name -notlike $Only) { continue }
	$options = if ($Pair) { 'fastorderscash50000log1000' } else { 'fasthumans1log1000' }
	$a = if ($Pair) { (Get-MatchArgs simhost $map $slots.Substring(3) $Frames $seed "$Out\$name.0.log" $options), (Get-MatchArgs simjoin $map $slots.Substring(3) $Frames $seed "$Out\$name.1.log" "${options}desync15000again15000") }
		else { , (Get-MatchArgs simhost $map $slots $Frames $seed "$Out\$name.log" $options) }
	@{ Name = $name; Args = @($a); Seconds = $Seconds; Samples = [Collections.Generic.List[object]]::new() }
}
Get-ChildItem $Out -File | Where-Object { $_.Name -replace '(\.\d)?\.\w+$' -in $jobs.Name } | Remove-Item -Force
$sample = { param($job) $log = "$Out\$($job.Name)$(if ($Pair) { '.0' }).log"
	if (-not (Test-Path $log)) { return }
	$last = Get-Content $log -Tail 12 -ErrorAction Ignore | Select-String '^FRAME (\d+) crc=\w+ objects=(\d+)' | Select-Object -Last 1; if (-not $last) { return }
	$frame = [int]$last.Matches[0].Groups[1].Value; $before = if ($job.Samples.Count) { $job.Samples[-1].Frame } else { -1 }
	if ($frame -gt $before) { $job.Samples.Add(@{ Frame = $frame; Objects = [int]$last.Matches[0].Groups[2].Value; Memory = [int](($job.Procs | ForEach-Object { $_.Refresh(); $_.PrivateMemorySize64 } | Measure-Object -Maximum).Maximum / 1MB); Time = ((Get-Date) - $job.Start).TotalSeconds }) } }
$done = { param($job) $r = @(Read-Match "$Out\$($job.Name)$(if ($Pair) { '.0' }).log"); if ($Pair) { $r += Read-Match "$Out\$($job.Name).1.log" }
	"== $($job.Name): $($r.Result -join ' ') after $([int]$job.Took) s, exit $($job.Exit -join ' ')$(if ($job.Hung) { ', STOPPED: too long' })$(if ($r[0].Decided) { ", decided in frame $($r[0].Decided)" })$(if ($Pair) { ", first difference: $(Get-FirstDifference $r[0] $r[1])" })" | Out-Host
	$step = [Math]::Max(1, [int]($job.Samples.Count / 10)); $p = $null
	for ($i = 0; $i -lt $job.Samples.Count; $i += $step) { $s = $job.Samples[$i]; "   frame {0,6}  {1,5} objects  {2,5} MB  {3,5} frames/s" -f $s.Frame, $s.Objects, $s.Memory, $(if ($p) { [int](($s.Frame - $p.Frame) / ($s.Time - $p.Time)) } else { '' }) | Out-Host; $p = $s }
	if ($Pair) { Select-String 'repaired after|state saved|state loaded|still different|gave up|received after' "$Out\$($job.Name).*.log" | ForEach-Object { "   $($_.Filename) $($_.Line)" } | Out-Host }
	if ($job.Crash) { $job.Crash | Out-Host } }
$jobs | ForEach-Object { $_.Done = $done; $_.Sample = $sample }
"$([int](Invoke-Games $jobs -Max $Max -Net $Net -Out $Out -Game $Game)) s"
