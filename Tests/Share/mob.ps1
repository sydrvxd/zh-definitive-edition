# An angry mob selects its new men by itself. That order must have the form that the server takes (Tools/MatchLog/zhm.py):
#   pwsh Tests/Share/mob.ps1 -Game <folder of the game> -Out <folder for the log>      without a window, about ten seconds
param([string]$Game = "$PSScriptRoot\..\..\build\stage", [string]$Out = "$PSScriptRoot\..\..\build\tests\mob", [int]$Net = 180)
$ErrorActionPreference = 'Stop'; $env:DEFINITIVE_OFFSCREEN = '1'
. "$PSScriptRoot\..\Lan\games.ps1"
$Game = (Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
$job = @{ Name = 'mob'; Seconds = 60; Args = @(Get-MatchArgs simhost 'alpine assault' 'Ma-' 2400 7 "$Out\mob.log" 'fasthumans1mob') }
$null = Invoke-Games @($job) 1 $Net $Out $Game
$recording = Get-ChildItem "$Out\user\mob\Replays\*.rep" -ErrorAction Ignore | Select-Object -First 1
if ($job.Hung -or -not $recording -or -not (Select-String -Quiet 'MOB one man' "$Out\mob.log")) { "FAILED  the match was not played: $Out\mob.log"; exit 1 }
python "$PSScriptRoot\mob.py" $recording.FullName; exit $LASTEXITCODE
