# Everything that has to be right before a commit may go to main: builds the program and the unit tests from it, runs the unit tests, plays the matches of
# Tests/Lan/regression.ps1 and a LAN match with a repair. Takes one to two minutes besides building. What passed is noted in .git/checked, the hook
# Tests/Hooks/reference-transaction moves main to such a commit only.
#   -Install   puts the hook into its place, needed once after cloning. It holds for all worktrees.
#   -Packs     folder with Effects.pack and, if the matches need them, others    -GamePath  folder of the original game    -Net 240  first of the numbers for the addresses 127.0.N.x, 230 is used as well
param([switch]$Install, [string]$Packs = 'F:\ZH-LAN-Build\ih\packs_eigen', [string]$GamePath = 'F:\ZH-LAN-Build\test\E', [int]$Net = 240)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot; $out = "$root\build\check"; $watch = [Diagnostics.Stopwatch]::StartNew()
$common = git -C $root rev-parse --path-format=absolute --git-common-dir
if ($Install) { # sh does not understand the line ends that Git writes on Windows
	[IO.File]::WriteAllText("$common\hooks\reference-transaction", [IO.File]::ReadAllText("$root\Tests\Hooks\reference-transaction").Replace("`r`n", "`n"))
	'main is guarded now'; exit 0
}

function Stop-Check($text, $log) {
	if ($log -and (Test-Path $log)) { Get-Content $log | Where-Object { $_ -match 'error|FAILED|Failure|different|HANGS|exit code|KILLED|no log' } | Select-Object -First 12 | Out-Host }
	"NOT GOOD: $text$(if ($log) { ", all of it in $log" })" | Out-Host
	exit 1
}
function Get-State { "$(git -C $root rev-parse HEAD) $(git -C $root status --porcelain)" }

# New files that were forgotten count too: here it builds with them, in main they would be missing.
if (git -C $root status --porcelain) { git -C $root status --short | Out-Host; Stop-Check 'there are changes that are not committed' }
$commit = git -C $root rev-parse HEAD; $short = $commit.Substring(0, 7); $state = Get-State; $record = "$common\checked\$(git -C $root rev-parse 'HEAD^{tree}')"
if (Test-Path $record) { "$short is good already: $(Get-Content $record)"; exit 0 }
New-Item -ItemType Directory -Force $out, "$common\checked" | Out-Null

$cache = "$root\build\win64\CMakeCache.txt"; $preview = (Test-Path $cache) -and (Select-String -Quiet 'PRODUCT_PREVIEW:BOOL=ON' $cache)
& "$root\build.ps1" -Tests -Preview:$preview -Target z_generals, z_googletest, graphics_driver_test, physics_test *> "$out\build.log"
if ($LASTEXITCODE) { Stop-Check 'it does not build or a unit test fails' "$out\build.log" }
$units = (Select-String '\[  PASSED  \] (\d+) tests' "$out\build.log" | ForEach-Object { [int]$_.Matches[0].Groups[1].Value } | Measure-Object -Sum)
if ($units.Count -lt 3) { Stop-Check 'not all unit tests have run' "$out\build.log" }
& "$root\stage.ps1" -Out "$out\game" -Packs $Packs -GamePath $GamePath *> "$out\stage.log"
if (-not [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes("$out\game\ZHDefinitive.exe")).Contains($short)) { Stop-Check "the program was not built from $short" }
$built = [int]$watch.Elapsed.TotalSeconds

$pwsh = (Get-Process -Id $PID).Path
$matchesRun = Start-Process $pwsh -PassThru -NoNewWindow -RedirectStandardOutput "$out\matches.log" -RedirectStandardError "$out\matches.err" -ArgumentList "-NoProfile -File `"$root\Tests\Lan\regression.ps1`" -Net $Net -Game `"$out\game`" -Out `"$out\regression`""
$lanRun = Start-Process $pwsh -PassThru -NoNewWindow -RedirectStandardOutput "$out\lan.log" -RedirectStandardError "$out\lan.err" -ArgumentList "-NoProfile -File `"$root\Tests\Lan\lan.ps1`" -Name check -Frames 2400 -JoinOpt desync1500 -Net 230 -Game `"$out\game`" -Out `"$out\lan`""
$null = $matchesRun.Handle, $lanRun.Handle; $matchesRun.WaitForExit(); $lanRun.WaitForExit()
$played = Select-String '^\d+ matches, \d+ checksums compared, 0 different or broken' "$out\matches.log" | Select-Object -Last 1
if ($matchesRun.ExitCode -or -not $played) { Stop-Check 'matches go another way than before' "$out\matches.log" }
$lan = Get-Content "$out\lan.log" -Raw
if ($lan -notmatch '(\d+) compared, 0 different' -or [int]$Matches[1] -lt 5 -or $lan -notmatch 'repaired after' -or $lan -notmatch 'RESULT OK' -or ([regex]::Matches($lan, '(?m)^exit 0\r?$')).Count -ne 2) { Stop-Check 'the LAN match failed' "$out\lan.log" }
if ((Get-State) -ne $state) { Stop-Check 'something was changed during the check' }

$result = "$short $(Get-Date -Format 'yyyy-MM-dd HH:mm') $($units.Sum) unit tests, $($played.Matches.Value -replace ' or broken'), LAN match with repair"
Set-Content $record $result
"GOOD: $result ($built s until it was built, $([int]$watch.Elapsed.TotalSeconds) s in all)"
exit 0
