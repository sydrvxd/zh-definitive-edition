# duel.ps1 : computer players against each other without pictures, one map per pair and both orders of the places. Says who won. For changes of the computer players.
#   -A X -B H     the two grades: E easy, M normal, H hard, X Maverick Hard, F Maverick (without money from the scripts)
#   -Armies ...   sides a-l as in LanSelfTest.cpp, both have the same one    -Maps ...   -Frames 27000 = 15 minutes of the match    -Seed 1
param([string]$A = 'X', [string]$B = 'H', [string]$Armies = 'abcdefghijkl', [string[]]$Maps = @('tournament desert', 'winter wolf'), [int]$Frames = 27000, [int]$Seed = 1, [int]$Max = 8, [int]$Net = 180,
	[string]$Game = "$PSScriptRoot\..\..\build\stage", [string]$Out = "$PSScriptRoot\..\..\build\tests\duel")
$env:DEFINITIVE_OFFSCREEN = '1'; $ErrorActionPreference = 'Stop'; . "$PSScriptRoot\games.ps1"
$Game = (Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
$jobs = @(); $n = 0
foreach ($army in $Armies.ToCharArray()) { foreach ($order in 0, 1) {
	$first, $second = if ($order) { $B, $A } else { $A, $B }; $map = $Maps[$n % $Maps.Count]; if ($order) { $n++ }
	$name = "$army-$first$second-$Seed"
	$jobs += @{ Name = $name; Army = $army; Map = $map; Seconds = 300; Args = @(Get-MatchArgs simhost $map "$first$army-$second$army-" $Frames ($Seed * 1000 + [int]$army) "$Out\$name.log" 'fasthumans1observerstallylog3600') }
} }
$took = Invoke-Games $jobs $Max $Net $Out $Game
$sum = @{ $A = 0; $B = 0; open = 0 }
foreach ($job in $jobs) {
	$log = "$Out\$($job.Name).log"; $end = @{}; $result = (Read-Match $log)
	foreach ($line in Select-String '^TALLY ' $log) { $v = @{}; foreach ($m in [regex]::Matches($line.Line, '(\w+)=(\S+)')) { $v[$m.Groups[1].Value] = $m.Groups[2].Value }; $end[$v.ai] = $v }
	$winner = if ($end[$A].alive -eq '1' -and $end[$B].alive -eq '0') { $A } elseif ($end[$B].alive -eq '1' -and $end[$A].alive -eq '0') { $B } else { 'open' }; $sum[$winner]++
	$t = foreach ($g in $A, $B) { $v = $end[$g]; "$g built $($v.built) lost $($v.lost) destroyed $($v.destroyed) razed $($v.razed) earned $($v.earned)" }
	"{0,-8} {1,-18} {2,-5} {3,5:0.0} min {4} | {5} | {6}" -f $job.Name, $job.Map, $winner, ([int]$end[$A].frame / 1800), $result.Result, $t[0], $t[1]
}
"$A wins $($sum[$A]), $B wins $($sum[$B]), undecided $($sum.open), {0:0} s" -f $took
