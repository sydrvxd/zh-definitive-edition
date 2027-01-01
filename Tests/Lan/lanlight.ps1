# lanlight.ps1 -Name x -Host on|off|headless -Join on|off|headless : a LAN match in which the two sides draw differently, the checksums must stay equal
#   -HostEnv, -JoinEnv 'NAME=value;NAME=value': environment of only one side, for example DEFINITIVE_CPU_SKIN=1 or DEFINITIVE_LEVELS=0. The line DRAWN proves the difference.
#   on = window with all effects, off = window with the light of the original, headless = no pictures. "FRAME" lines of both logs are compared.
param($Name='light',$HostSide='on',$JoinSide='off',$Frames=5400,[int[]]$Seeds=@(78),$Opt='fasteveryframebase',$Sec=400,$AI=6,$Map='maps\defcon6\defcon6.map',[int]$Net=20,[int]$X=1280,[int]$Y=720,[string]$HostEnv='',[string]$JoinEnv='',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path; $env:DEFINITIVE_OFFSCREEN='1'; $n=$Net; $bad=0
foreach($s in $Seeds){ $n++; $t=Get-Date
 $ps=foreach($role in 'host','join'){ $side=if($role -eq 'host'){$HostSide}else{$JoinSide}; $f="$Out\${Name}_${s}_$role"; Remove-Item "$f.*","${f}_*.png" -ErrorAction Ignore
  # every side has its own folder for settings, so the effects can differ
  $u="$Out\user_${Name}_$role"; New-Item -ItemType Directory -Force "$u\Replays" | Out-Null; $env:DEFINITIVE_USER_DATA=$u; $yes=if($side -eq 'on'){'yes'}else{'no'}
  # beside other running games the options come from Options_InstanceNN.ini instead of Options.ini
  $o="IdealStaticGameLOD = High","StaticGameLOD = High","AdvancedLighting = $yes","AdvancedShadows = $yes","CornerShade = $yes","Reflections = $yes","SunShadows = 2"
  $o | Set-Content "$u\Options.ini"; 2..60 | ForEach-Object { $o | Set-Content ("$u\Options_Instance{0:00}.ini" -f $_) }
  $how=if($side -eq 'headless'){'-headless'}else{"-win -xres $X -yres $Y -noshellmap"}
  $own=@((($role -eq 'host') ? $HostEnv : $JoinEnv) -split ';' | Where-Object { $_ }); if($HostEnv -or $JoinEnv){ Remove-Item "$f.csv" -ErrorAction Ignore; $own+='DEFINITIVE_PERF_STATS=1',"DEFINITIVE_PERF_CSV=$f.csv" }
  foreach($v in $own){ $k,$w=$v -split '=',2; Set-Item "env:$k" $w }
  $p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "$how -noaudio -quickstart -lanSelfTest `"sim$role,$Map,$AI,$Frames,$s,$f.log,${Opt}net$n`""; $null=$p.Handle; $p
  foreach($v in $own){ Remove-Item "env:$(($v -split '=',2)[0])" } }
 while(((Get-Date)-$t).TotalSeconds -lt $Sec -and @($ps|Where-Object{-not $_.HasExited}).Count){ Start-Sleep -Milliseconds 500 }
 $e=($ps|ForEach-Object{ if($_.HasExited){ "exit $($_.ExitCode)" } else { $_.Kill(); 'KILLED' } }) -join ', '
 foreach($role in 'host','join'){ $i=0; Get-ChildItem "$Out\user_${Name}_$role" -Recurse -Filter 'sshot_*.png' -ErrorAction Ignore | Where-Object LastWriteTime -ge $t | Sort-Object Name | ForEach-Object { Move-Item $_.FullName "$Out\${Name}_${s}_${role}_$i.png" -Force; $i++ } }
 foreach($role in 'host','join'){ $side=if($role -eq 'host'){$HostSide}else{$JoinSide}; $wrong=@(Get-ChildItem "$Out\user_${Name}_$role\Options*.ini" | Where-Object { $side -ne 'headless' -and -not (Select-String -Path $_.FullName -Pattern "^AdvancedLighting = $(if($side -eq 'on'){'yes'}else{'no'})" -Quiet) }); if($wrong.Count){ "WARNING ${role}: options were changed in $($wrong.Name -join ' ')"; $bad++ } }
 foreach($role in 'host','join'){ $f="$Out\${Name}_${s}_$role.csv"; if(($HostEnv -or $JoinEnv) -and (Test-Path $f)){ $v=@(Import-Csv $f); $n1=($v|Measure-Object frames -Sum).Sum; if($n1){ "DRAWN ${role}: $n1 pictures, vertices moved by the processor $([long](($v|Measure-Object skin_bend_vertices -Sum).Sum/$n1)), triangles $([long](($v|Measure-Object triangles -Sum).Sum/$n1)) per picture" } } }
 $a=@{}; $h="$Out\${Name}_${s}_host.log"; $j="$Out\${Name}_${s}_join.log"; if(-not (Test-Path $h) -or -not (Test-Path $j)){ "seed ${s}: no log, $e"; $bad++; continue }
 Select-String '^FRAME (\d+) crc=(\w+)' $h | ForEach-Object { $a[$_.Matches[0].Groups[1].Value]=$_.Matches[0].Groups[2].Value }
 $c=0;$d=0;$first='';$last=0; Select-String '^FRAME (\d+) crc=(\w+)' $j | ForEach-Object { $k=$_.Matches[0].Groups[1].Value; if($a[$k]){ $c++; $last=$k; if($a[$k] -ne $_.Matches[0].Groups[2].Value){ $d++; if(-not $first){$first=$k} } } }
 if($d -or -not $c){ $bad++ }
 "seed ${s} ($HostSide against $JoinSide): $c compared up to frame $last, $d different, first $first | $e | $([int]((Get-Date)-$t).TotalSeconds) s | " + ((Select-String '^RESULT|MISMATCH|repaired after' $h,$j | Select-Object -First 8 | ForEach-Object Line) -join ' | ') }
exit $bad
