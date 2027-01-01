# mixed.ps1 : a LAN match with pictures, the host draws the new effects and the guest those of the original (-Swap: the other way round).
#   -JoinOpt desync1500 makes the guest wrong on purpose, so it gets repaired with the state of the host, which contains all particle systems by name.
#   -JoinGame <folder>: the guest runs another version of the game. The windows lie outside of the screen.
param($Name='mixed',$Frames=3600,[int]$Seed=78,$Opt='fast',$JoinOpt='desync1500',$Sec=170,$AI=5,$Map='maps\defcon6\defcon6.map',[int]$Net=20,[switch]$Swap,[string]$Set='IdealStaticGameLOD=VeryHigh;StaticGameLOD=VeryHigh',
	[int]$X=1280,[int]$Y=720,[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$JoinGame='',[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; if($JoinGame){ $JoinGame=(Resolve-Path $JoinGame).Path }else{ $JoinGame=$Game }; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
$env:DEFINITIVE_OFFSCREEN='1'; $ps=foreach($role in 'host','join'){ $f="$Out\${Name}_$role"; Remove-Item "$f.*" -ErrorAction Ignore; $new=($role -eq 'host') -ne [bool]$Swap
 $env:DEFINITIVE_USER_DATA="$Out\user${Net}$role"; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
 $text=(($Set -split ';' | Where-Object { $_ } | ForEach-Object { ($_ -split '=',2 | ForEach-Object Trim) -join ' = ' }) -join "`r`n")+"`r`n"; [IO.File]::WriteAllText("$env:DEFINITIVE_USER_DATA\Options.ini",$text)
 $env:DEFINITIVE_EFFECTS=if($new){'1'}else{'0'}; $env:DEFINITIVE_EFFECTS_STATS="$f.stats"
 $folder=if($role -eq 'host'){$Game}else{$JoinGame}
 $p=Start-Process "$folder\ZHDefinitive.exe" -WorkingDirectory $folder -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"sim$role,$Map,$AI,$Frames,$Seed,$f.log,${Opt}$(if($role -eq 'join'){$JoinOpt})net$Net`""
 $null=$p.Handle; try{ $p.PriorityClass='BelowNormal' }catch{}; $p }
$t=Get-Date; while(((Get-Date)-$t).TotalSeconds -lt $Sec -and @($ps|Where-Object{-not $_.HasExited}).Count){ Start-Sleep -Milliseconds 500 }
"$([int]((Get-Date)-$t).TotalSeconds) s"; $ps|ForEach-Object{ if($_.HasExited){ "exit $($_.ExitCode)" } else { $_.Kill(); 'KILLED' } }
$a=@{}; Select-String '^FRAME (\d+) crc=(\w+)' "$Out\${Name}_host.log" | ForEach-Object { $a[$_.Matches[0].Groups[1].Value]=$_.Matches[0].Groups[2].Value }; $c=0; $d=@()
Select-String '^FRAME (\d+) crc=(\w+)' "$Out\${Name}_join.log" | ForEach-Object { $k=$_.Matches[0].Groups[1].Value; if($a[$k]){ $c++; if($a[$k] -ne $_.Matches[0].Groups[2].Value){ $d+=$k } } }
"$c checksums compared, $($d.Count) different: $($d -join ' ')"
foreach($role in 'host','join'){ "$role | "+((Select-String '^RESULT|MISMATCH|repaired after|REPAIR RESULT' "$Out\${Name}_$role.log" | Select-Object -First 8 | ForEach-Object Line) -join ' | ')+' | '+((Select-String '\[Definitive\] effects' "$Out\${Name}_$role.err" | ForEach-Object Line) -join ' | ')+" | systems seen: $(if(Test-Path "$Out\${Name}_$role.stats"){ (Get-Content "$Out\${Name}_$role.stats").Count-1 })" }
