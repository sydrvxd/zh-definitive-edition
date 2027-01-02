# Lets the game find, load and start a new version, with a server and a key that are only for this test:
# pwsh Tests/Setup/update.ps1 -Setup <setup file with its data files beside it> -Original <folder of the original game> -Work <empty test folder>
# The server announces the same setup as version 99.0.0. It also breaks off, sends wrong data, older versions and texts with a wrong signature. Nothing goes to
# the internet, and the windows are outside of the screen. Ten games run at the same time for about a minute. -Net: see Tests/Lan/regression.ps1
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Original, [Parameter(Mandatory)][string]$Work, [int]$Net = 150)
$ErrorActionPreference = 'Stop'
$Setup = (Resolve-Path $Setup).Path; $Original = (Resolve-Path $Original).Path
if ((Test-Path $Work) -and (Get-ChildItem $Work -Force)) { throw "$Work is not empty" }
New-Item -ItemType Directory -Force $Work, "$Work\s" | Out-Null; $Work = (Resolve-Path $Work).Path; $script:failed = 0; $script:passed = 0
function Test($name, $ok, $detail = '') { if ($ok) { $script:passed++; "ok      $name" } else { $script:failed++; "FAILED  $name $detail" } }
function Tree($dir) { (Get-ChildItem $dir -Recurse -File | ForEach-Object { "$($_.FullName.Substring($dir.Length + 1)) $((Get-FileHash $_.FullName).Hash)" } | Sort-Object) -join "`n" }
function Stop-Games { Get-CimInstance Win32_Process -Filter "Name='ZHDefinitive.exe'" | Where-Object { $_.ExecutablePath -like "$Work\*" } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction Ignore } }
function Install($dir) { $p = Start-Process $Setup -ArgumentList "/S /NOREG /NOLINK /OFFLINE `"/LOG=$Work\first.log`" `"/GAME=$Original`" `"/D=$dir`"" -PassThru; $p.WaitForExit(); if ($p.ExitCode) { throw "The setup ends with $($p.ExitCode), see $Work\first.log" } }

Install "$Work\game"; $right = Tree "$Work\game"
Copy-Item "$Work\game" "$Work\old" -Recurse; Set-Content "$Work\old\CREDITS.md" 'an old version'; Remove-Item "$Work\old\zlib1.dll.new" -ErrorAction Ignore # this one gets the update
$name = 'ZH-Definitive-Edition-Setup-99.0.0-123456.exe'; $sign = "$PSScriptRoot\..\..\Tools\Setup\update.ps1"
$null = New-Item -ItemType HardLink "$Work\s\$name" -Target $Setup; $null = New-Item -ItemType HardLink "$Work\s\$($name -replace '99', '0')" -Target $Setup
$public = & $sign -NewKey "$Work\key.pem"; $otherPublic = & $sign -NewKey "$Work\other.pem"

# Each case has a server of its own, because each needs another mode: menu to go through, mode of the server, text for the game
$cases = [ordered]@{
	update = 'update', 'cut', 'good'; stop = 'updatestop', 'slow60', 'good'; wrong = 'update', 'bad', 'good'; gone = 'update', 'gone', 'good'; off = 'update', 'ok', 'good'
	hang = 'updatestop', 'hang', 'good'; older = 'update', 'ok', 'older'; other = 'update', 'ok', 'other'; changed = 'update', 'ok', 'changed'; endless = 'update', 'ok', 'endless'
}
$servers = @{}; $runs = @{}; $n = $Net
try {
	foreach ($c in $cases.Keys) { $servers[$c] = Start-Process python -ArgumentList "`"$PSScriptRoot\server.py`" `"$Work\s`" `"$Work\$c.port`"" -PassThru -WindowStyle Hidden }
	foreach ($c in $cases.Keys) {
		for ($i = 0; $i -lt 100 -and -not (Test-Path "$Work\$c.port"); $i++) { Start-Sleep -Milliseconds 100 }
		$base = "http://127.0.0.1:$(Get-Content "$Work\$c.port")"; $menu, $mode, $kind = $cases[$c]; $text = "$Work\s\$c.txt"
		$null = & $sign -Setup "$Work\s\$($kind -eq 'older' ? ($name -replace '99', '0') : $name)" -Key "$Work\$($kind -eq 'other' ? 'other' : 'key').pem" -Public ($kind -eq 'other' ? $otherPublic : $public) -From "$base/release" -Out $text
		if ($kind -eq 'changed') { [IO.File]::WriteAllText($text, [IO.File]::ReadAllText($text).Replace('version 99.0.0', 'version 99.0.1')) }
		if ($kind -eq 'endless') { [IO.File]::WriteAllText($text, [IO.File]::ReadAllText($text) + 'x' * 50000000) }
		$null = Invoke-RestMethod "$base/control?mode=$mode"
		$null = New-Item -ItemType Directory "$Work\$c\temp", "$Work\$c\user"; if ($c -eq 'off') { Set-Content "$Work\$c\user\Options.ini" 'LookForUpdates = no' }
		$game = "$Work\$($c -eq 'update' ? 'old' : 'game')"
		$more = "/S /NOREG /NOLINK /OFFLINE /LOG=$Work\$c\setup.log"
		$runs[$c] = Start-Process pwsh -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\$c\run.txt" -ArgumentList "-NoProfile -File `"$PSScriptRoot\..\Lan\interface.ps1`" -Side -1 -Menus $menu -Name $c -Net $((++$n)) -Sec 100 -X 1280 -Y 720 -Game `"$game`" -Out `"$Work\$c`"" -Environment @{
			DEFINITIVE_UPDATE_TEST = "$base/files/$c.txt $public $more"; DEFINITIVE_USER_DATA = "$Work\$c\user"; DEFINITIVE_NO_VSYNC = '1'; TEMP = "$Work\$c\temp"; TMP = "$Work\$c\temp" }
	}
	foreach ($c in $cases.Keys) { $runs[$c].WaitForExit() }
	function States($c) { (Select-String "$Work\$c\$c.log" -Pattern 'UPDATE (\w+)' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ' ' }
	function Asked($c) { Invoke-RestMethod "http://127.0.0.1:$(Get-Content "$Work\$c.port")/control?count" } # bytes of files, number of requests
	function Left($c) { (Get-ChildItem "$Work\$c\temp\ZHDefinitive-Update" -ErrorAction Ignore).Name -join ' ' }

	for ($i = 0; $i -lt 300 -and -not ((Test-Path "$Work\update\setup.log") -and (Get-Content "$Work\update\setup.log" -Raw) -match 'exit code'); $i++) { Start-Sleep -Milliseconds 200 }
	$log = (Get-Content "$Work\update\setup.log" -Raw -ErrorAction Ignore) ?? ''; Start-Sleep 2
	$started = @(Get-CimInstance Win32_Process -Filter "Name='ZHDefinitive.exe'" | Where-Object ExecutablePath -eq "$Work\old\ZHDefinitive.exe").Count
	Stop-Games; $now = Tree "$Work\old"
	Test 'every second connection breaks: everything is loaded, the setup starts' ((States 'update') -eq 'none available loading ready') (States 'update')
	Test 'the setup waits for the end of the game and replaces it' ($log -match 'exit code 0' -and $now -eq $right) ($log -split "`n" | Select-Object -Last 3)
	Test 'the new version is started' ($started -eq 1) "$started games"
	Test 'stopped and begun again: goes on' ((States 'stop') -match '^none available loading available loading ready$' -and (Test-Path "$Work\stop\stop_03_stopped.png") -and [long](Asked 'stop').Split(' ')[0] -lt (Get-Item $Setup).Length * 1.1) "$(States 'stop'), $(Asked 'stop')"
	Test 'stopped while the line is dead and begun again at once: goes on' ((States 'hang') -match '^none available loading( available loading)? ready$' -and (Test-Path "$Work\hang\hang_03_stopped.png") -and [int](Asked 'hang').Split(' ')[1] -eq 3) "$(States 'hang'), $(Asked 'hang')"
	Test 'another file than announced: deleted, nothing is started' ((States 'wrong') -eq 'none available loading damaged' -and -not (Left 'wrong') -and -not (Test-Path "$Work\wrong\setup.log")) "$(States 'wrong') $(Left 'wrong')"
	Test 'the setup is not there: says so' ((States 'gone') -eq 'none available loading offline' -and -not (Test-Path "$Work\gone\setup.log")) (States 'gone')
	Test 'switched off: the server is not asked' ((States 'off') -eq 'none' -and (Asked 'off') -eq '0 0') "$(States 'off'), $(Asked 'off')"
	foreach ($c in 'older', 'other', 'changed', 'endless') {
		$what = @{ older = 'an older version'; other = 'a signature with another key'; changed = 'a changed text with a real signature'; endless = 'a text that is much too long' }[$c]
		Test "${what}: nothing is offered" ((States $c) -eq 'none' -and [int](Asked $c).Split(' ')[1] -eq 1 -and -not (Left $c)) "$(States $c), $(Asked $c)"
	}
	Test 'the game is unchanged in all other cases' ((Tree "$Work\game") -eq $right)
} finally { Stop-Games; foreach ($s in $servers.Values) { if (-not $s.HasExited) { $s.Kill() } } }
"$($script:passed) passed, $($script:failed) failed"; exit [int][bool]$script:failed
