# The setting for the mouse: a click with the left or with the right button gives orders. Plays without it, switches it on in the options menu like a person, and plays again
# with the stored setting. In both matches the unit must be selected with the left button, only the chosen button moves it, and the other one ends the selection.
#   pwsh Tests/Lan/mouse.ps1 -Game <folder of the game> -Out <folder for logs and the picture of the menu>      no window on the screen, about 40 seconds
param([string]$Game = "$PSScriptRoot\..\..\build\stage", [string]$Out = "$PSScriptRoot\..\..\build\tests\mouse", [int]$Net = 170)
$ErrorActionPreference = 'Stop'; $env:DEFINITIVE_OFFSCREEN = '1'; $env:DEFINITIVE_NO_VSYNC = '1'
. "$PSScriptRoot\games.ps1"
$Game = (Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
$env:DEFINITIVE_USER_DATA = "$Out\user"; if (Test-Path "$Out\user\Options.ini") { Remove-Item "$Out\user\Options.ini" }; New-Item -ItemType Directory -Force "$Out\user\Replays" | Out-Null
$bad = 0
function Invoke-Game($Name, $Arguments) {
	$log = "$Out\$Name.log"; if (Test-Path $log) { Remove-Item $log }
	$p = Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\$Name.err" -ArgumentList "-win -xres 1920 -yres 1080 $($Arguments -f $log)"
	if (-not $p.WaitForExit(90000)) { $p.Kill(); "$Name hangs" | Out-Host }
	if (Test-Path $log) { Get-Content $log }
}
function Test-Clicks($Name, $Right) {
	$clicks = @(Invoke-Game $Name "-noaudio -quickstart -lanSelfTest `"simhost,maps\alpine assault\alpine assault.map,1,330,7,{0},humans1clicksnet$($Net + $Right)slotsEi-`"" | Where-Object { $_ -match '^CLICK' })
	$clicks | ForEach-Object { "  $_" } | Out-Host
	$moved = { param($line) [int]($line -replace '.*moved=', '') }
	$good = $clicks.Count -eq 5 -and $clicks[0] -match "right=$Right" -and $clicks[1] -match 'selected=1' -and $clicks[2] -match 'selected=0' -and (& $moved $clicks[2]) -lt 3 -and $clicks[3] -match 'selected=1' -and $clicks[4] -match 'selected=1' -and (& $moved $clicks[4]) -gt 20
	"$(if ($good) { 'ok    ' } else { 'FAILED' })  $(if ($Right) { 'right' } else { 'left' }) button gives the orders" | Out-Host
	if (-not $good) { $script:bad++ }
}
Test-Clicks left 0
$null = Invoke-Game menu "-noaudio -quickstart -lanSelfTest `"menus,mouse,0,100,1,{0},net$($Net + 2)`""
if (Select-String -Quiet '^UseAlternateMouse = yes' "$Out\user\Options.ini") { 'ok      the options menu stores it' } else { 'FAILED  the options menu does not store it'; $bad++ }
Test-Clicks right 1
exit $bad
