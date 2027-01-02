# Lets the setup load its data files from a server on this computer that also breaks off, sends wrong data or is not there:
# pwsh Tests/Setup/net.ps1 -Setup <setup file with its data files beside it> -Original <folder of the original game> -Work <empty test folder>
# Nothing goes to the internet, no window, no administrator rights. Can run beside setup.ps1.
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Original, [Parameter(Mandatory)][string]$Work)
$Setup = (Resolve-Path $Setup).Path; $Original = (Resolve-Path $Original).Path
if ((Test-Path $Work) -and (Get-ChildItem $Work -Force)) { throw "$Work is not empty" }
New-Item -ItemType Directory -Force $Work, "$Work\s" | Out-Null; $Work = (Resolve-Path $Work).Path; $log = "$Work\setup.log"; $script:failed = 0; $script:passed = 0
$parts = @(Get-ChildItem ($Setup -replace '\.exe$', '-Data-*.bin')); if (-not $parts) { 'left out: this setup has no data files'; exit 0 }
$s = "$Work\s\$(Split-Path $Setup -Leaf)"; Copy-Item $Setup $s; $all = ($parts | Measure-Object Length -Sum).Sum
$server = Start-Process python -ArgumentList "`"$PSScriptRoot\server.py`" `"$(Split-Path $Setup)`" `"$Work\port`"" -PassThru -WindowStyle Hidden
function Test($name, $ok, $detail = '') { if ($ok) { $script:passed++; "ok      $name" } else { $script:failed++; "FAILED  $name $detail" } }
function Start-Setup($dir, $options) { Remove-Item $log -ErrorAction Ignore; Start-Process $s -ArgumentList "/S /NOREG /NOLINK `"/LOG=$log`" `"/GAME=$Original`" `"/D=$dir`" $options" -PassThru -WorkingDirectory $env:TEMP }
function Install($dir, $options = $from) { $p = Start-Setup $dir $options; if (-not $p.WaitForExit(120000)) { $p.Kill(); return -1 }; $p.ExitCode }
function Tree($dir) { if (Test-Path $dir) { Get-ChildItem $dir -Recurse -File | ForEach-Object { "$($_.FullName.Substring($dir.Length + 1)) $((Get-FileHash $_.FullName).Hash)" } | Sort-Object } }
function Mode($m) { $null = Invoke-RestMethod "$base/control?mode=$m" }
function Sent { [long](Invoke-RestMethod "$base/control?count").Split(' ')[0] }
function PartSize($dir) { [long](Get-ChildItem "$dir\Packs\*.part" -ErrorAction Ignore | Measure-Object Length -Sum).Sum }
function Logged($text) { (Get-Content $log -Raw) -match $text }
try {
	for ($i = 0; $i -lt 100 -and -not (Test-Path "$Work\port"); $i++) { Start-Sleep -Milliseconds 100 }
	$base = "http://127.0.0.1:$(Get-Content "$Work\port")"; $from = "/FROM=$base/release /WAIT=2"; $dead = '/FROM=http://127.0.0.1:9/ /WAIT=1'

	$c = Install "$Work\a"; $n = Sent; $right = Tree "$Work\a"
	Test 'only the setup: everything loaded once' ($c -eq 0 -and $n -eq $all -and (PartSize "$Work\a") -eq 0) "exit code $c, $n of $all bytes"
	$c = Install "$Work\a"; Test 'again: nothing to load' ($c -eq 0 -and (Sent) -eq $n -and "$(Tree "$Work\a")" -eq "$right") "exit code $c"

	Mode 'cut'; $c = Install "$Work\b"; Test 'connections break in the middle: goes on behind the last byte' ($c -eq 0 -and "$(Tree "$Work\b")" -eq "$right" -and (Logged 'download of .* closed|ended') -and (Sent) -lt $all * 1.1) "exit code $c, $(Sent) bytes"
	Remove-Item "$Work\b" -Recurse; Mode 'wrong'; $c = Install "$Work\b"; Test 'wrong data: noticed and loaded again' ($c -eq 0 -and "$(Tree "$Work\b")" -eq "$right" -and (Logged 'wrong content')) "exit code $c"
	Remove-Item "$Work\b" -Recurse; Mode 'expired'; $c = Install "$Work\b"; Test 'the address of a file is no longer valid: asks for a new one' ($c -eq 0 -and "$(Tree "$Work\b")" -eq "$right") "exit code $c"

	Mode 'bad'; $c = Install "$Work\c"; Test 'always wrong data: refused' ($c -eq 7 -and -not (Test-Path "$Work\c\ZHDefinitive.exe")) "exit code $c"
	Mode 'gone'; $c = Install "$Work\d"; Test 'version no longer there: says so, nothing left over' ($c -eq 11 -and (Logged 'zh-definitive\.de') -and -not (Test-Path "$Work\d")) "exit code $c"
	Mode 'ok'; $c = Install "$Work\d" $dead; Test 'no connection: says so, nothing left over' ($c -eq 11 -and -not (Test-Path "$Work\d")) "exit code $c"
	$c = Install "$Work\d" "$from /OFFLINE"; Test 'not allowed to load: names the files' ($c -eq 11 -and (Logged 'Data-1\.bin') -and (Sent) -eq 0 -and -not (Test-Path "$Work\d")) "exit code $c"

	$late = [int]($all * 0.75 / 1e6); Mode "stop$late"; $c = Install "$Work\e"; $kept = PartSize "$Work\e"
	Test 'line dead in the middle: keeps what is there' <# four blocks are loaded at once and only whole ones stay, so not earlier #> ($c -eq 11 -and $kept -gt 0 -and -not (Get-ChildItem "$Work\e" -Recurse -File | Where-Object Extension -ne '.part')) "exit code $c, $kept bytes"
	$f = Get-ChildItem "$Work\e\Packs\*.part" | Sort-Object Length | Select-Object -Last 1; $w = [IO.File]::Open($f.FullName, 'Open', 'ReadWrite'); $w.Position = $w.Length; $w.Write([byte[]]::new(5000000), 0, 5000000); $w.Dispose() # half a block, as after a power failure
	Mode 'ok'; $c = Install "$Work\e"; Test 'next time: loads only the rest' ($c -eq 0 -and "$(Tree "$Work\e")" -eq "$right" -and (Sent) -lt $all) "exit code $c, $(Sent) of $all bytes"

	Mode 'slow20'; $p = Start-Setup "$Work\g" $from; for ($i = 0; $i -lt 300 -and (PartSize "$Work\g") -eq 0 -and -not $p.HasExited; $i++) { Start-Sleep -Milliseconds 100 }; $killed = -not $p.HasExited; $p.Kill(); $p.WaitForExit()
	Mode 'ok'; $c = Install "$Work\g"; Test 'killed during the first installation: goes on and is complete' ($killed -and $c -eq 0 -and "$(Tree "$Work\g")" -eq "$right" -and (Sent) -lt $all) "exit code $c, $(Sent) of $all bytes"

	# an update of an installed game is killed in the middle
	$packs = @((Get-Content "$Work\e\Setup\Files.txt") -match '^P ' | ForEach-Object { $_.Split(' ', 4)[3] }); foreach ($p in $packs) { $w = [IO.File]::Open("$Work\e\$p", 'Open', 'ReadWrite'); $w.Position = 99; $x = $w.ReadByte(); $w.Position = 99; $w.WriteByte($x -bxor 1); $w.Dispose() }
	$old = Tree "$Work\e"; Mode 'slow20'; $p = Start-Setup "$Work\e" $from; for ($i = 0; $i -lt 300 -and (PartSize "$Work\e") -eq 0 -and -not $p.HasExited; $i++) { Start-Sleep -Milliseconds 100 }; $killed = -not $p.HasExited; $p.Kill(); $p.WaitForExit()
	Test 'killed during an update: the installed game is as before' ($killed -and -not ($old | Where-Object { $_ -notin (Tree "$Work\e") }))
	Mode 'ok'; $c = Install "$Work\e"; Test 'started again: goes on and is complete, nothing left over' ($c -eq 0 -and "$(Tree "$Work\e")" -eq "$right" -and (Sent) -lt $all) "exit code $c, $(Sent) of $all bytes"

	# one changed pack, one damaged data file
	$w = [IO.File]::Open("$Work\e\$($packs[-1])", 'Open', 'ReadWrite'); $w.Position = 99; $w.WriteByte(255); $w.Dispose(); Mode 'ok'
	$c = Install "$Work\e"; $n = Sent; Test 'one pack changed: loads only this one' ($c -eq 0 -and "$(Tree "$Work\e")" -eq "$right" -and $n -gt 0 -and $n -lt $all) "exit code $c, $n of $all bytes"
	foreach ($p in $parts) { if ($p -ne $parts[0]) { $null = New-Item -ItemType HardLink "$Work\s\$($p.Name)" -Target $p.FullName } }; Mode 'ok'
	$bytes = [IO.File]::ReadAllBytes($parts[0].FullName); $bytes[1000] = $bytes[1000] -bxor 1; [IO.File]::WriteAllBytes("$Work\s\$($parts[0].Name)", $bytes)
	$c = Install "$Work\f"; $n = Sent; Test 'data files beside the setup: used, only the damaged block is loaded' ($c -eq 0 -and "$(Tree "$Work\f")" -eq "$right" -and $n -gt 0 -and $n -lt 70MB -and $n -lt $all / 2) "exit code $c, $n of $all bytes"

	# stopped update, then uninstalled
	Set-Content "$Work\f\Packs\Figures.pack.0123abcd.part", "$Work\f\zlib1.dll.new" 'x'; $p = Start-Process "$Work\f\Setup\Uninstall.exe" -ArgumentList "/S `"/LOG=$log`"" -PassThru; $p.WaitForExit(); for ($i = 0; $i -lt 40 -and (Test-Path "$Work\f"); $i++) { Start-Sleep -Milliseconds 250 }
	Test 'uninstaller removes the parts of a download' (-not (Test-Path "$Work\f"))
} finally { if (-not $server.HasExited) { $server.Kill() } }
"$($script:passed) passed, $($script:failed) failed"; exit [int][bool]$script:failed
