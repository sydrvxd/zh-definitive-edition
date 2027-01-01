# Installs, updates, damages and removes the game silently in a test folder and compares the results:
# pwsh Tests/Setup/setup.ps1 -Setup <setup file> -Original <folder of the original game> -Work <empty test folder>
# Never asks for administrator rights. One part makes the entry in "Apps" and the shortcut in the start menu and removes them again;
# it is left out if the game is really installed for this user. Loading from the net is the matter of net.ps1.
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Original, [Parameter(Mandatory)][string]$Work)
$Setup = (Resolve-Path $Setup).Path; $Original = (Resolve-Path $Original).Path
if ((Test-Path $Work) -and (Get-ChildItem $Work -Force)) { throw "$Work is not empty" }
New-Item -ItemType Directory -Force $Work | Out-Null; $Work = (Resolve-Path $Work).Path
$script:failed = 0; $script:passed = 0; $log = "$Work\setup.log"; $key = 'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\ZHDefinitive'; $link = "$([Environment]::GetFolderPath('Programs'))\ZH Definitive Edition.lnk"
function Test($name, $ok, $detail = '') { if ($ok) { $script:passed++; "ok      $name" } else { $script:failed++; "FAILED  $name $detail" } }
function Run($file, $options) { $p = Start-Process $file -ArgumentList "/S /LOG=`"$log`" $options$(if ($file -notlike '*Uninstall.exe') { ' /OFFLINE' })" -PassThru -WorkingDirectory $env:TEMP; if (-not $p.WaitForExit(180000)) { $p.Kill(); return -1 }; $p.ExitCode }
function Install($dir, $options = '/NOREG /NOLINK', $game = $Original, $file = $Setup) { Run $file "$options `"/GAME=$game`" `"/D=$dir`"" }
function Tree($dir) { if (Test-Path -LiteralPath $dir) { Get-ChildItem -LiteralPath $dir -Recurse -File -Force | ForEach-Object { "$($_.FullName.Substring($dir.Length + 1)) $((Get-FileHash -LiteralPath $_.FullName).Hash)" } | Sort-Object } }
function Gone($dir) { for ($i = 0; $i -lt 40 -and (Test-Path -LiteralPath $dir); $i++) { Start-Sleep -Milliseconds 250 }; -not (Test-Path -LiteralPath $dir) }
function Entries { @(Get-ChildItem (Split-Path $key) | Select-Object -ExpandProperty PSChildName) -join '|' }
$parts = @(Get-ChildItem ($Setup -replace '\.exe$', '-Data-*.bin')); $packs = $parts.Count -gt 0 # the data files of a setup with models and pictures
$before = Tree $Original; $entries = Entries; $hadLink = Test-Path $link

# ---- new, in a folder with difficult characters
$a = "$Work\Müller & Söhne (100 %TEMP% ß)\ZH Definitive Edition"
$expected = Install $a; Test 'new installation' ($expected -eq 0) "exit code $expected"
$un = "$a\Setup\Uninstall.exe"; $files = Get-Content -LiteralPath "$a\Setup\Files.txt"; $number = "$(($files -match '^version ') -replace 'version ')-$(($files -match '^number ') -replace 'number ')"
Test 'files are those of the list' (-not ($files -match '^\w \d+ [0-9a-f]{64} ' | Where-Object { $p = $_.Split(' ', 4); (Get-FileHash -LiteralPath "$a\$($p[3])").Hash -ne $p[2] }))
Test 'no other files' ((Tree $a).Count -eq ($files -match '^\w \d+ [0-9a-f]{64} ').Count + 2)
Test 'paths of the original game' ([IO.File]::ReadAllText("$a\ZHDefinitive.ini") -match [regex]::Escape("AssetPath=$Original`r`n"))
Test 'number in the name of the setup, the list and the text for the game' ($Setup -match [regex]::Escape($number) -and (Get-Content -LiteralPath "$a\Data\Patch.str" -Raw) -match [regex]::Escape("`"$number`""))
$c = Run $un '/CHECK'; Test 'check' ($c -eq 0 -and (Get-Content $log -Raw) -match "checked \d+ files in .*: $([regex]::Escape($number)), all correct") "exit code $c"

# ---- over an older version
$first = Tree $a
Set-Content -LiteralPath "$a\Packs\Old.pack" 'old'; Set-Content -LiteralPath "$a\Packs\Pictures.pack" 'private'; Set-Content -LiteralPath "$a\mine.txt" 'mine'; Set-Content -LiteralPath "$a\zlib1.dll" 'older'; Set-ItemProperty -LiteralPath "$a\CREDITS.md" IsReadOnly $true
$l = ($files -replace '^version .*', 'version 0.0.9') + @('Old.pack', 'Pictures.pack' | ForEach-Object { "$($_ -eq 'Old.pack' ? 'G' : 'P') 5 $((Get-FileHash -LiteralPath "$a\Packs\$_").Hash.ToLower()) Packs\$_" }); Set-Content -LiteralPath "$a\Setup\Files.txt" $l
$c = Install $a; Test 'over an older version' ($c -eq 0 -and (Get-Content $log -Raw) -match 'replaces 0\.0\.9-') "exit code $c"
$now = Tree $a; Test 'all files are new, old ones gone' (-not ($first | Where-Object { $_ -notin $now -and $_ -notmatch 'Files\.txt' }) -and -not (Test-Path -LiteralPath "$a\Packs\Old.pack") -and -not ($now -match '\.(new|old) '))
Test 'packs stay with a setup of the program only' ((Test-Path -LiteralPath "$a\Packs\Pictures.pack") -ne $packs); Test 'files of the user stay' ( (Test-Path -LiteralPath "$a\mine.txt"))

# ---- the game is running, a file is in use
Copy-Item -LiteralPath "$env:windir\System32\PING.EXE" "$Work\ping.exe"; $real = [IO.File]::ReadAllBytes("$a\ZHDefinitive.exe"); [IO.File]::WriteAllBytes("$a\ZHDefinitive.exe", [IO.File]::ReadAllBytes("$Work\ping.exe"))
$p = Start-Process -FilePath "$a\ZHDefinitive.exe" -ArgumentList '-n 60 127.0.0.1' -PassThru -WindowStyle Hidden; $state = Tree $a
$c = Install $a; Test 'running game: setup refuses' ($c -eq 5) "exit code $c"; $c = Run $un ''; Test 'running game: uninstaller refuses' ($c -eq 5) "exit code $c"
Test 'running game: nothing changed' ("$(Tree $a)" -eq "$state"); $p.Kill(); $p.WaitForExit(); Start-Sleep -Milliseconds 300; [IO.File]::WriteAllBytes("$a\ZHDefinitive.exe", $real)
$state = Tree $a; $hold = [IO.File]::Open("$a\Packs\Core.pack", 'Open', 'Read', 'Read'); $c = Install $a; $hold.Dispose()
Test 'file in use: refused, nothing changed' ($c -eq 5 -and "$(Tree $a)" -eq "$state") "exit code $c"
$bytes = [IO.File]::ReadAllBytes("$a\Packs\Core.pack"); $bytes[5000000] = $bytes[5000000] -bxor 1; [IO.File]::WriteAllBytes("$a\Packs\Core.pack", $bytes)
$c = Run $un '/CHECK'; Test 'check finds a single changed bit' ($c -eq 7 -and (Get-Content $log -Raw) -match 'Packs\\Core\.pack') "exit code $c"
$bytes = [IO.File]::ReadAllBytes($Setup); $bytes[[int]($bytes.Length / 2)] = $bytes[[int]($bytes.Length / 2)] -bxor 1; [IO.File]::WriteAllBytes("$Work\damaged.exe", $bytes); foreach ($p in $parts) { $null = New-Item -ItemType HardLink "$Work\$($p.Name)" -Target $p.FullName }; $state = Tree $a
$c = Install $a -file "$Work\damaged.exe"; Test 'damaged setup: refused, nothing changed' ($c -eq 7 -and "$(Tree $a)" -eq "$state") "exit code $c"
$c = Install "$Work\d" -file "$Work\damaged.exe"; Test 'damaged setup: no new folder left over' ($c -eq 7 -and -not (Test-Path "$Work\d")) "exit code $c"

# ---- data files
if (-not $packs) { 'left out: data files, this is a setup of the program only' } else {
	New-Item -ItemType Directory "$Work\s" | Out-Null; $s = "$Work\s\$(Split-Path $Setup -Leaf)"; Copy-Item $Setup $s; $last = $parts[-1]
	foreach ($p in $parts | Select-Object -SkipLast 1) { $null = New-Item -ItemType HardLink "$Work\s\$($p.Name)" -Target $p.FullName }
	$c = Install "$Work\d" -file $s; Test 'data file missing: refused, nothing written' ($c -eq 11 -and -not (Test-Path "$Work\d") -and (Get-Content $log -Raw) -match [regex]::Escape($last.Name)) "exit code $c"
	$bytes = [IO.File]::ReadAllBytes($last.FullName); [IO.File]::WriteAllBytes("$Work\s\$($last.Name)", $bytes[0..([int]($bytes.Length / 2))])
	$c = Install "$Work\d" -file $s; Test 'data file cut off: refused, nothing written' ($c -eq 11 -and -not (Test-Path "$Work\d")) "exit code $c"
	$bytes[[int]($bytes.Length / 2)] = $bytes[[int]($bytes.Length / 2)] -bxor 1; [IO.File]::WriteAllBytes("$Work\s\$($last.Name)", $bytes)
	$c = Install "$Work\d" -file $s; Test 'data file damaged: refused, nothing left over' ($c -eq 7 -and -not (Test-Path "$Work\d") -and (Get-Content $log -Raw) -match [regex]::Escape($last.Name)) "exit code $c"
	Remove-Item "$Work\s\*.bin"; $c = Install $a -file $s; $x = Run $un '/CHECK'; Test 'packs already there: needs no data files' ($c -eq 0 -and $x -eq 0) "exit codes $c $x"; $state = Tree $a # the test before left a damaged Core.pack
	$pack = (($files -match '^P ') | Select-Object -Last 1).Split(' ', 4)[3]; $b = [IO.File]::ReadAllBytes("$a\$pack"); $b[-1] = $b[-1] -bxor 1; [IO.File]::WriteAllBytes("$a\$pack", $b)
	$c = Install $a -file $s; Test 'one pack changed: asks for its data files' ($c -eq 11) "exit code $c"
	foreach ($n in [regex]::Matches((Get-Content $log -Raw), '[\w.-]+-Data-\d+\.bin').Value | Sort-Object -Unique) { $null = New-Item -ItemType HardLink "$Work\s\$n" -Target "$(Split-Path $Setup)\$n" }
	$c = Install $a -file $s; Test 'one pack changed: replaced with these alone' ($c -eq 0 -and "$(Tree $a)" -eq "$state" -and (Get-ChildItem "$Work\s\*.bin").Count -lt $parts.Count) "exit code $c"
}

# ---- original game missing, incomplete, damaged, changed
New-Item -ItemType Directory "$Work\empty", "$Work\orig\Data\Scripts", "$Work\orig\ZH_Generals" | Out-Null
$c = Install "$Work\b" -game "$Work\empty"; Test 'no original game' ($c -eq 3 -and -not (Test-Path "$Work\b")) "exit code $c"
Copy-Item "$Original\*.big" "$Work\orig"; Copy-Item "$Original\Data\Scripts\*" "$Work\orig\Data\Scripts"; Copy-Item "$Original\ZH_Generals\*.big" "$Work\orig\ZH_Generals"
Move-Item "$Work\orig\TerrainZH.big" "$Work\t.big"; $c = Install "$Work\b" -game "$Work\orig"; Test 'original game incomplete' ($c -eq 3 -and -not (Test-Path "$Work\b") -and (Get-Content $log -Raw) -match 'TerrainZH\.big') "exit code $c"
$bytes = [IO.File]::ReadAllBytes("$Work\t.big"); [IO.File]::WriteAllBytes("$Work\orig\TerrainZH.big", $bytes[0..999999]); $c = Install "$Work\b" -game "$Work\orig"; Test 'original game cut off' ($c -eq 3 -and -not (Test-Path "$Work\b")) "exit code $c"
$bytes[500000] = $bytes[500000] -bxor 1; [IO.File]::WriteAllBytes("$Work\orig\TerrainZH.big", $bytes); Copy-Item "$Work\t.big" "$Work\orig\!OtherMod.big"; New-Item -ItemType Directory "$Work\orig\Maps\x" | Out-Null; Set-Content "$Work\orig\Maps\x\x.map" 'x'
$c = Install "$Work\b" -game "$Work\orig"; $t = Get-Content $log -Raw; Test 'original game changed: installed, but reported' ($c -eq 4 -and $t -match '(?m)^  \S.*TerrainZH\.big' -and $t -match '!OtherMod\.big' -and $t -match 'Maps\\x\\x\.map') "exit code $c"

# ---- folders that cannot be used
New-Item -ItemType Directory "$Work\other" | Out-Null; Set-Content "$Work\other\x.txt" 'x'
foreach ($d in "$Original\sub", "$Work\other", 'F:\', "$env:ProgramFiles\ZH Definitive Edition Test") { $c = Install $d; Test "refused: $d" ($c -eq 6) "exit code $c" }
Test 'nothing written there' (-not (Test-Path "$Original\sub") -and (Get-ChildItem "$Work\other").Count -eq 1 -and -not (Test-Path "$env:ProgramFiles\ZH Definitive Edition Test"))
$c = Install "$Work\Привет"; Test 'folder with letters of another language' ($c -eq 0 -and (Test-Path "$Work\Привет\ZHDefinitive.exe")) "exit code $c"
$c = Run $Setup '/XYZ'; Test 'unknown option' ($c -eq 2) "exit code $c"
$c = Run $Setup "/NOREG /NOLINK `"/GAME=$Original`" /D=$Work\not in quotes"; Test 'folder with spaces, not in quotes' ($c -eq 0 -and (Test-Path "$Work\not in quotes\ZHDefinitive.exe")) "exit code $c"
$c = Install "$Work\runtime" '/NOREG /NOLINK /RUNTIME'; Test 'with the Visual C++ runtime next to the game' ($c -eq 0 -and (Test-Path "$Work\runtime\msvcp140.dll") -and -not (Test-Path "$a\msvcp140.dll")) "exit code $c"

# ---- entry in Apps and start menu
if ((Test-Path $key) -or $hadLink) { 'left out: entry in Apps and shortcut, the game is installed for this user' } else {
	$c = Install "$Work\apps ä" ''; $e = Get-ItemProperty $key -ErrorAction Ignore; $target = if (Test-Path $link) { (New-Object -ComObject WScript.Shell).CreateShortcut($link).TargetPath }
	Test 'entry in Apps and shortcut' ($c -eq 0 -and $e.DisplayVersion -eq $number -and $e.InstallLocation -eq "$Work\apps ä" -and $target -eq "$Work\apps ä\ZHDefinitive.exe") "exit code $c, $target"
	$c = Install "$Work\second"; $x = Run "$Work\second\Setup\Uninstall.exe" ''; Test 'removing another copy leaves them alone' ($c -eq 0 -and $x -eq 0 -and (Test-Path $key) -and (Test-Path $link)) "exit codes $c $x"
	$quiet = $e.QuietUninstallString; $null = $quiet -match '^"(.+)" (.+)$'; $c = Run $Matches[1] $Matches[2]
	Test 'uninstalled as Windows does it, nothing left over' ($c -eq 0 -and -not (Test-Path $key) -and -not (Test-Path $link) -and (Gone "$Work\apps ä")) "exit code $c"
	Test 'list of Apps as before' ((Entries) -eq $entries)
}

# ---- remove
$saves = "$Work\saves\ZH Definitive Edition"; New-Item -ItemType Directory "$saves\Save" | Out-Null; Set-Content "$saves\Save\1.sav" 'x'
$c = Run $un "/DATA=`"$saves`""; Start-Sleep 2; Test 'removed, only the file of the user stays' ($c -eq 0 -and (Tree $a) -match '^mine\.txt ' -and @(Tree $a).Count -eq 1 -and @(Get-ChildItem -LiteralPath $a -Recurse -Directory).Count -eq 0) "exit code $c, $(Tree $a)"
Test 'saved games stay' (Test-Path "$saves\Save\1.sav")
$c = Run "$Work\runtime\Setup\Uninstall.exe" "/DELETEDATA /DATA=`"$Work\other`""; Test 'saved games: a folder with another name is refused' ($c -eq 2 -and (Test-Path "$Work\other\x.txt")) "exit code $c"
$c = Run "$Work\runtime\Setup\Uninstall.exe" "/DELETEDATA /DATA=`"$saves`""; Test 'removed with saved games' ($c -eq 0 -and -not (Test-Path $saves) -and (Gone "$Work\runtime")) "exit code $c"
foreach ($d in 'b', 'not in quotes') { $c = Run "$Work\$d\Setup\Uninstall.exe" ''; Test "nothing left over in '$d'" ($c -eq 0 -and (Gone "$Work\$d")) "exit code $c" }
Test 'original game unchanged' ("$(Tree $Original)" -eq "$before")
"$($script:passed) passed, $($script:failed) failed"; exit [int][bool]$script:failed
