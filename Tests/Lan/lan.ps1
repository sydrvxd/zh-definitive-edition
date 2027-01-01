# lan.ps1 -Name x -Frames 3600 -Seeds 78,11,42 -Opt fast : pairs of games without pictures play LAN matches; the checksums are compared afterwards
#   -HostSet 'AdvancedLighting=yes;StaticGameLOD=VeryHigh' -JoinSet 'AdvancedLighting=no' : every side gets a folder and an Options.ini of its own
param($Name='t',$Frames=3600,[int[]]$Seeds=@(78),$Opt='fast',$JoinOpt='',[string]$HostSet='',[string]$JoinSet='',$Sec=90,$AI=5,$Map='maps\defcon6\defcon6.map',[int]$Net=20,[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$L=$Out; $n=$Net; $own=@{host=$env:DEFINITIVE_USER_DATA;join=$env:DEFINITIVE_USER_DATA}; $before=$env:DEFINITIVE_USER_DATA
# Older versions read Options_InstanceNN.ini when several games are running, so the same content is written there too.
if($HostSet -or $JoinSet){ foreach($side in 'host','join'){ $own[$side]="$before\$side"; New-Item -ItemType Directory -Force "$before\$side\Replays" | Out-Null
 $text=($(if($side -eq 'host'){$HostSet}else{$JoinSet}) -split ';' | Where-Object { $_ } | ForEach-Object { ($_ -split '=',2 | ForEach-Object Trim) -join ' = ' }) -join "`r`n"
 [IO.File]::WriteAllText("$before\$side\Options.ini","$text`r`n"); foreach($k in 2..60){ [IO.File]::WriteAllText(("$before\$side\Options_Instance{0:00}.ini" -f $k),"$text`r`n") }; "${side}: $($text -replace '\s+',' ')" } }
$ps=foreach($s in $Seeds){ $n++; foreach($role in 'host','join'){ $f="$L\${Name}_${s}_$role"; Remove-Item "$f.*" -ErrorAction Ignore; $env:DEFINITIVE_USER_DATA=$own[$role]
 Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "-headless -noaudio -quickstart -lanSelfTest `"sim$role,$Map,$AI,$Frames,$s,$f.log,${Opt}$(if($role -eq 'join'){$JoinOpt})net$n`"" } }; $env:DEFINITIVE_USER_DATA=$before
$mem=0; $t=Get-Date; while(((Get-Date)-$t).TotalSeconds -lt $Sec -and @($ps|Where-Object{-not $_.HasExited}).Count){ Start-Sleep -Milliseconds 500; $ps|ForEach-Object{ $_.Refresh(); if(-not $_.HasExited){ $mem=[Math]::Max($mem,$_.PrivateMemorySize64) } } }
"$([int]((Get-Date)-$t).TotalSeconds) s, max $([int]($mem/1MB)) MB"; $ps|ForEach-Object{ if($_.HasExited){ "exit $($_.ExitCode)" } else { $_.Kill(); 'KILLED' } }
foreach($s in $Seeds){ $a=@{}; $h="$L\${Name}_${s}_host.log"; $j="$L\${Name}_${s}_join.log"; if(-not (Test-Path $h) -or -not (Test-Path $j)){ "seed ${s}: no log"; continue }
 Select-String '^FRAME (\d+) crc=(\w+)' $h | ForEach-Object { $a[$_.Matches[0].Groups[1].Value]=$_.Matches[0].Groups[2].Value }
 $c=0;$d=0;$first=''; Select-String '^FRAME (\d+) crc=(\w+)' $j | ForEach-Object { $k=$_.Matches[0].Groups[1].Value; if($a[$k]){ $c++; if($a[$k] -ne $_.Matches[0].Groups[2].Value){ $d++; if(-not $first){$first=$k} } } }
 "seed ${s}: $c compared, $d different, first $first | " + ((Select-String '^RESULT|MISMATCH|repaired after' $h | Select-Object -First 8 | ForEach-Object Line) -join ' | ') }
