# lanpic.ps1 -Name x -HostSet 'Ground=3;Trees=3;Weather=3;Grass=3' -JoinSet 'Ground=0;Trees=0;Weather=0;Grass=0' : a LAN match with pictures on both sides
#   and other settings on each. The checksums must stay equal. What each side has drawn is shown as proof (lines [Landscape] of its log).
param($Name='pic',[string]$HostSet='',[string]$JoinSet='',$Frames=5400,[int]$Seed=78,$Opt='fasteveryframebase',$Sec=280,$AI=6,$Map='maps\defcon6\defcon6.map',[int]$Net=20,[int]$X=1280,[int]$Y=720,[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path; $env:DEFINITIVE_OFFSCREEN='1'; $n=$Net+1; $bad=0; $t=Get-Date
$ps=foreach($role in 'host','join'){ $f="$Out\${Name}_$role"; Remove-Item "$f.*" -ErrorAction Ignore; $u="$Out\user_${Name}_$role"; New-Item -ItemType Directory -Force "$u\Replays" | Out-Null; $env:DEFINITIVE_USER_DATA=$u
 $o=@($(if($role -eq 'host'){$HostSet}else{$JoinSet}) -split ';' | Where-Object { $_ } | ForEach-Object { ($_ -split '=',2 | ForEach-Object Trim) -join ' = ' }); $o | Set-Content "$u\Options.ini"; 2..60 | ForEach-Object { $o | Set-Content ("$u\Options_Instance{0:00}.ini" -f $_) }
 $p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "-win -xres $X -yres $Y -noshellmap -noaudio -quickstart -lanSelfTest `"sim$role,$Map,$AI,$Frames,$Seed,$f.log,${Opt}net$n`""; $null=$p.Handle; try{ $p.PriorityClass='BelowNormal' }catch{}; $p }
while(((Get-Date)-$t).TotalSeconds -lt $Sec -and @($ps|Where-Object{-not $_.HasExited}).Count){ Start-Sleep -Milliseconds 500 }
$e=($ps|ForEach-Object{ if($_.HasExited){ "exit $($_.ExitCode)" } else { $_.Kill(); 'KILLED' } }) -join ', '
foreach($role in 'host','join'){ "${role}: " + ((Select-String '^\[Landscape\]' "$Out\${Name}_$role.err","$Out\${Name}_$role.out" | ForEach-Object { $_.Line -replace '^\[Landscape\] ','' } | Select-Object -Unique) -join ' | ') }
$a=@{}; $h="$Out\${Name}_host.log"; $j="$Out\${Name}_join.log"; if(-not (Test-Path $h) -or -not (Test-Path $j)){ "no log, $e"; exit 1 }
Select-String '^FRAME (\d+) crc=(\w+)' $h | ForEach-Object { $a[$_.Matches[0].Groups[1].Value]=$_.Matches[0].Groups[2].Value }
$c=0;$d=0;$first='';$last=0; Select-String '^FRAME (\d+) crc=(\w+)' $j | ForEach-Object { $k=$_.Matches[0].Groups[1].Value; if($a[$k]){ $c++; $last=$k; if($a[$k] -ne $_.Matches[0].Groups[2].Value){ $d++; if(-not $first){$first=$k} } } }
if($d -or -not $c){ $bad=1 }
"$c compared up to frame $last, $d different, first $first | $e | $([int]((Get-Date)-$t).TotalSeconds) s | " + ((Select-String '^RESULT|MISMATCH|repaired after' $h,$j | Select-Object -First 8 | ForEach-Object Line) -join ' | ')
exit $bad
