# regression.ps1 : plays the matches of Tests/Replays/matches.txt without pictures and compares the checksums with the values stored there, and recalculates
# the recorded matches in Tests/Replays/definitive. Whoever changes something that must not change the course of a match should see "0 different".
#   -Only name*   only these
#   -Accept       stores the new values and records the matches again. Only after a deliberate change of the rules or of the game logic!
#   -Max 8        games at the same time    -Net 180   first number for the addresses 127.0.N.x, as many as games run together
param([string]$Only = '*', [switch]$Accept, [int]$Max = 8, [int]$Net = 180, [string]$Game = "$PSScriptRoot\..\..\build\stage", [string]$Out = "$PSScriptRoot\..\..\build\tests\regression")
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\games.ps1"
$Game = (Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
$table = (Resolve-Path "$PSScriptRoot\..\Replays\matches.txt").Path; $recorded = "$(Split-Path $table)\definitive"
$lines = [IO.File]::ReadAllLines($table); $rules = ($lines -match '^rules ')[0] -replace '^rules '

$jobs = @(); $logEvery = 600
for ($i = 0; $i -lt $lines.Count; $i++) {
	if ($lines[$i] -notmatch '\|') { continue }
	if ($lines[$i] -match '^#') { continue }
	$c = @($lines[$i] -split '\|' | ForEach-Object Trim); $name = $c[0]
	if ($name -notlike $Only) { continue }
	$record = $c[5] -eq 'recorded'
	if ($record -and -not $Accept) {
		$jobs += @{ Name = $name; Line = $i; Replay = $true; Seconds = 100; Weight = [int]$c[4]; Args = @("-headless -noaudio -quickstart -replay `"$recorded\$name.rep`"") }
		continue
	}
	$log = "$Out\$name"
	if ($record) { # two persons, the computer of the first one records
		$options = 'fastorderscash50000'
		$jobs += @{ Name = $name; Line = $i; Record = $true; Seconds = 200; Weight = 3 * [int]$c[4]; Args = @((Get-MatchArgs simhost $c[1] $c[2] $c[4] $c[3] "$log.0.log" $options), (Get-MatchArgs simjoin $c[1] $c[2] $c[4] $c[3] "$log.1.log" $options)) }
	} else {
		$jobs += @{ Name = $name; Line = $i; Old = $c[5]; Seconds = 100; Weight = [int]$c[4] * ($c[2].Length + 3) / 6; Args = @(Get-MatchArgs simhost $c[1] $c[2] $c[4] $c[3] "$log.log" "fasthumans1log$logEvery") }
	}
}
if (-not $jobs) { "nothing with the name $Only"; exit 1 }
Get-ChildItem $Out -File | Where-Object { $_.Name -replace '(\.\d)?\.\w+$' -in $jobs.Name } | Remove-Item -Force

$script:bad = @(); $script:newRules = ''
function Report($job, $text) { $script:bad += $job.Name; "{0,-22} {1}" -f $job.Name, $text | Out-Host; if ($job.Crash) { $job.Crash | Out-Host } }
$done = {
	param($job)
	$name = $job.Name; $log = "$Out\$name.log"
	if ($job.Hung) { Report $job "HANGS, stopped after $([int]$job.Took) s: $Out\$name*"; return }
	if ($job.Replay) {
		$verified = (Select-String 'REPLAY_CRC_\w+.*' "$Out\$name.err", "$Out\$name.out" | Select-Object -First 1).Matches.Value
		if ($job.Exit[0] -ne 0 -or $verified -notmatch 'VERIFIED') { Report $job "recorded match: $(if ($verified) { $verified } else { "no result, exit code $($job.Exit[0])" })" }
		else { $job.Compared = [int]($verified -replace '.*=') }
		return
	}
	if ($job.Record) {
		$a = Read-Match "$Out\$name.0.log"; $b = Read-Match "$Out\$name.1.log"; $first = Get-FirstDifference $a $b
		if ($a.Result -notin 'OK', 'GAMEOVER' -or $first) { Report $job "not recorded: $($a.Result) $($b.Result) different from frame $first on"; return }
		New-Item -ItemType Directory -Force $recorded | Out-Null
		Copy-Item (Get-ChildItem "$Out\user\$name.0\Replays\*.rep" | Select-Object -First 1) "$recorded\$name.rep"
		return
	}
	$match = Read-Match $log; $script:newRules = $match.Rules
	if ($match.Result -notin 'OK', 'GAMEOVER' -or $job.Exit[0] -ne 0) { Report $job "$($match.Result) exit code $('{0:X}' -f $job.Exit[0]) after frame $(@($match.Frames.Keys)[-1]): $log"; return }
	$new = (@($match.Frames.Values) -join ' ') + $(if ($match.Decided) { " decided $($match.Decided)" })
	$job.Compared = $match.Frames.Count
	if ($Accept) { $lines[$job.Line] = ($lines[$job.Line] -split '\|')[0..4] -join '|'; $lines[$job.Line] += "| $new"; return }
	if ($new -ceq $job.Old) { return }
	$old = $job.Old -split ' '; $now = $new -split ' '; $k = 0; while ($k -lt $now.Count -and $old[$k] -ceq $now[$k]) { $k++ }
	Report $job "different from frame $($k * $logEvery) on: $($now[$k]) instead of $($old[$k])"
}
$jobs | ForEach-Object { $_.Done = $done }
$jobs = @($jobs | Sort-Object { -$_.Weight })
$seconds = Invoke-Games $jobs -Max $Max -Net $Net -Out $Out -Game $Game
if ($Accept) {
	if ($newRules -and $Only -eq '*') { for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match '^rules ') { $lines[$i] = "rules $newRules" } } }
	[IO.File]::WriteAllText($table, ($lines -join "`n") + "`n")
} elseif ($newRules -and $newRules -ne $rules) { "The rules are different (ini files $newRules instead of $rules), so all values are different. After a deliberate change: -Accept" }
"$($jobs.Count) matches, $(($jobs | ForEach-Object { $_.Compared } | Measure-Object -Sum).Sum) checksums compared, $($bad.Count) different or broken, $([int]$seconds) s, at most $([int]($jobs | ForEach-Object { $_.Memory } | Measure-Object -Maximum).Maximum) MB per game"
if ($bad) { "To find the first difference, play the match with both versions and the option log1, then with dumpatN: see README.md in Tests/Replays" }
exit $bad.Count
