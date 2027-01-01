# games.ps1 : functions for the test scripts, to be loaded with ". games.ps1". They start games without pictures (at most $Max at once, low priority, every
# game with its own folder for settings and recordings) and read the logs of -lanSelfTest.

# A game hangs when it has used up its processor time, when it has done nothing for a minute or when it takes six times as long as it may.
function Test-Hung($job, $alive) {
	$now = Get-Date; $wall = ($now - $job.Start).TotalSeconds; if ($wall -le $job.Seconds) { return $false }
	$cpu = 0; foreach ($p in $alive) { try { $cpu += $p.TotalProcessorTime.TotalSeconds } catch {} }
	if ($cpu -gt $job.Seconds * $alive.Count -or $wall -gt 6 * $job.Seconds) { return $true }
	if (-not $job.Mark) { $job.Mark = $now; $job.MarkUsed = $cpu; return $false }
	if (($now - $job.Mark).TotalSeconds -lt 60) { return $false }
	if ($cpu - $job.MarkUsed -lt 1) { return $true }
	$job.Mark = $now; $job.MarkUsed = $cpu; $false
}

# All test scripts of this computer together run at most 14 games: more only makes everybody slower. A game keeps a file open as its place, so the
# place is free again when the script ends, however it ends. The first six places belong to the merge into main (DEFINITIVE_MERGE=1).
function Get-Places([int]$count) {
	$list = @(); foreach ($k in $(if ($env:DEFINITIVE_MERGE) { 1..14 } else { 7..14 })) {
		if ($list.Count -ge $count) { break }
		try { $list += [IO.File]::Open("$([IO.Path]::GetTempPath())zh-definitive-place-$k", 'OpenOrCreate', 'ReadWrite', 'None') } catch [Management.Automation.MethodInvocationException] {}
	}
	if ($list.Count -lt $count) { $list | ForEach-Object { $_.Dispose() }; return $null }
	, $list
}

# "net{0}" in the arguments becomes a free number from $Net on: all games of a job have the same one, two jobs that run together never do, also not
# those of another script that runs at the same time (an open file in the temporary folder keeps the number, it is free again when the script ends).
# Seconds is the processor time a game may use: on a busy computer it takes longer without being stopped (see Test-Hung).
# One job: @{ Name; Args = one list of arguments per process; Game = folder or one per process; Env = @{} or one per process; Seconds }. The log is $Out\Name.log or $Out\Name.0.log ...
function Invoke-Games($Jobs, [int]$Max = 8, [int]$Net = 180, [string]$Out, [string]$Game) {
	$todo = [Collections.Generic.List[object]]::new(); $Jobs | ForEach-Object { $todo.Add($_) }; $running = @(); $begin = Get-Date
	try {
		while ($todo.Count -or $running.Count) {
			$used = ($running | ForEach-Object { $_.Procs.Count } | Measure-Object -Sum).Sum
			while ($todo.Count -and ($used + @($todo[0].Args).Count -le $Max -or -not $running.Count)) {
				$places = Get-Places ([Math]::Min(8, @($todo[0].Args).Count)); if (-not $places) { break }
				$job = $todo[0]; $todo.RemoveAt(0); $job.Places = $places; $job.Procs = @(); $job.Memory = 0; $job.Start = Get-Date
				$free = Open-NetNumber $Net; $job.Net = $free.Net; $job.Keep = $free.Keep
				$count = @($job.Args).Count
				for ($i = 0; $i -lt $count; $i++) {
					$suffix = if ($count -gt 1) { ".$i" } else { '' }
					$user = "$Out\user\$($job.Name)$suffix"; if (Test-Path $user) { Remove-Item $user -Recurse -Force }; New-Item -ItemType Directory -Force $user | Out-Null
					if ($job.Prepare) { & $job.Prepare $user $i $job }
					$environment = @{ DEFINITIVE_USER_DATA = $user; DEFINITIVE_OFFSCREEN = '1' }; $own = @($job.Env)[[Math]::Min($i, @($job.Env).Count - 1)]
					if ($own) { $own.Keys | ForEach-Object { $environment[$_] = $own[$_] } }
					$folder = if ($job.Game) { @($job.Game)[[Math]::Min($i, @($job.Game).Count - 1)] } else { $Game }
					$p = Start-Process "$folder\ZHDefinitive.exe" -WorkingDirectory $folder -PassThru -Environment $environment -ArgumentList (@($job.Args)[$i].Replace('net{0}', "net$($job.Net)")) -RedirectStandardError "$Out\$($job.Name)$suffix.err" -RedirectStandardOutput "$Out\$($job.Name)$suffix.out"
					$null = $p.Handle; try { $p.PriorityClass = 'BelowNormal'; if (@($job.Sides)[$i].Affinity) { $p.ProcessorAffinity = [IntPtr]1 } } catch {}; $job.Procs += $p
				}
				$running += $job; $used += $count
			}
			Start-Sleep -Milliseconds 200
			$still = @()
			foreach ($job in $running) {
				$alive = @($job.Procs | Where-Object { -not $_.HasExited })
				foreach ($p in $alive) { try { $p.Refresh(); $job.Memory = [Math]::Max($job.Memory, $p.PrivateMemorySize64 / 1MB) } catch {} }
				if ($job.Sample) { & $job.Sample $job }
				if ($alive.Count -and (Test-Hung $job $alive)) { $alive | ForEach-Object { try { $_.Kill() } catch {} }; $job.Hung = $true; $alive | ForEach-Object { $_.WaitForExit() }; $alive = @() }
				if ($alive.Count) { $still += $job } else { $job.Keep.Dispose(); $job.Places | ForEach-Object { $_.Dispose() }; $job.Took = ((Get-Date) - $job.Start).TotalSeconds; $job.Exit = @($job.Procs | ForEach-Object ExitCode); $job.Crash = Get-Crash $job $Out $Game; if ($job.Done) { & $job.Done $job } }
			}
			$running = $still
		}
	} finally { $running | ForEach-Object { $_.Procs } | Where-Object { -not $_.HasExited } | ForEach-Object { $_.Kill() }; $running | ForEach-Object { if ($_.Keep) { $_.Keep.Dispose() }; $_.Places | ForEach-Object { if ($_) { $_.Dispose() } } } } # also after Ctrl+C
	((Get-Date) - $begin).TotalSeconds
}

# The place of a crash from the small dump. The complete one is deleted, it has hundreds of MB.
function Get-Crash($Job, $Out, $Game) {
	foreach ($dump in Get-ChildItem "$Out\user" -Directory | Where-Object { $_.Name -replace '\.\d$' -eq $Job.Name } | ForEach-Object { Get-ChildItem "$($_.FullName)\CrashDumps" -Filter *.dmp -ErrorAction Ignore }) {
		if ($dump.Name -like 'CrashFZ*') { Remove-Item $dump.FullName; continue }
		if (Get-Command python -ErrorAction Ignore) {
			$folder = if (Test-Path "$Game\ZHDefinitive.pdb") { $Game } else { "$PSScriptRoot\..\..\build\win64\Game" }
			(python "$PSScriptRoot\crash.py" $dump.FullName $folder 2>&1 | Select-Object -First 8) -join "`n"
		} else { $dump.FullName }
	}
}

# The arguments of one computer of a match. $Slots: three characters for every computer player, see LanSelfTest.cpp.
# The next number from $First on for the addresses 127.0.N.x that no game uses and no other test has reserved. Keep: Dispose() gives it back.
function Open-NetNumber([int]$First) {
	$used = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveUdpListeners() | ForEach-Object { "$($_.Address)" } | Where-Object { $_ -like '127.0.*' } | ForEach-Object { [int]$_.Split('.')[2] }
	for ($n = $First; $n -le 254; $n++) {
		if ($n -in $used) { continue }
		try { return @{ Net = $n; Keep = [IO.File]::Open("$([IO.Path]::GetTempPath())zh-definitive-net-$n", 'OpenOrCreate', 'ReadWrite', 'None') } } catch [Management.Automation.MethodInvocationException] {}
	}
	throw 'no free network number'
}
function Get-MatchArgs($Role, $Map, $Slots, $Frames, $Seed, $Log, $Options, [switch]$Window) {
	"$(if (-not $Window) { '-headless ' })-noaudio -quickstart -lanSelfTest `"$Role,maps\$Map\$Map.map,$([int]($Slots.Length / 3)),$Frames,$Seed,$Log,${Options}net{0}slots$Slots`""
}

function Read-Match($Log) {
	$result = @{ Frames = [ordered]@{}; Result = 'NO LOG'; Decided = 0; Rules = '' }
	if (-not (Test-Path $Log)) { return $result }
	$result.Result = 'CRASH'
	foreach ($line in [IO.File]::ReadLines($Log)) {
		if ($line -match '^FRAME (\d+) crc=(\w+)') { $result.Frames[$Matches[1]] = $Matches[2] }
		elseif ($line -match '^START .*ini=(\w+)') { $result.Rules = $Matches[1] }
		elseif ($line -match '^DECIDED frame=(\d+)') { $result.Decided = [int]$Matches[1] }
		elseif ($line -match '^RESULT (\w+)') { $result.Result = $Matches[1] }
	}
	$result
}

function Get-FirstDifference($A, $B) {
	foreach ($frame in $A.Frames.Keys) { if ($B.Frames.Contains($frame) -and $A.Frames[$frame] -ne $B.Frames[$frame]) { return $frame } }
}
