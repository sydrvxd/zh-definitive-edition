# effects_fps.ps1 : speed in a big battle with 8 players, new effects and those of the original by turns (same match, same frozen moment)
param([int]$Rounds=2,[int]$Frame=9000,[int]$Seed=78,[int]$Gla=4,[int]$X=2560,[int]$Y=1440,[int]$Net=24,[int]$Sec=280,[string]$Map='maps\destruction station\destruction station.map',[string]$Kinds='old,new',
	[string]$Set='IdealStaticGameLOD=VeryHigh;StaticGameLOD=VeryHigh',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path; $env:DEFINITIVE_OFFSCREEN='1'
$user="$Out\userfps$Net"; New-Item -ItemType Directory -Force "$user\Replays" | Out-Null; $env:DEFINITIVE_USER_DATA=$user
[IO.File]::WriteAllText("$user\Options.ini",((($Set -split ';' | ForEach-Object { ($_ -split '=',2 | ForEach-Object Trim) -join ' = ' }) -join "`r`n")+"`r`n"))
foreach($i in 1..$Rounds){ foreach($k in $Kinds -split ','){ $env:DEFINITIVE_EFFECTS=if($k -eq 'old'){'0'}else{'1'}; $log="$Out\fps_$k$i.log"; Remove-Item "$log*" -ErrorAction Ignore; $t=Get-Date
 $p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$log.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"simhost,$Map,7,999999,$Seed,$log,fasthumans1observersnet${Net}fps${Frame}gla$Gla`""
 $null=$p.Handle; $go=$false; while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 400; if(-not $go -and (Select-String 'FPS READY' $log -Quiet -ErrorAction Ignore)){ Start-Sleep 2; Set-Content "$log.go" go; $go=$true } }
 if(-not $p.HasExited){ $p.Kill(); "$k$i KILLED" }; "$k$i | $((Select-String '\[Definitive\] effects' "$log.err" | ForEach-Object Line) -join ' ')"; Select-String '^FPS|^RESULT' $log | ForEach-Object { "$k$i | $($_.Line)" }
 $n=0; Get-ChildItem $user -Recurse -Filter 'sshot_*.png' | Where-Object LastWriteTime -ge $t | Sort-Object Name | ForEach-Object { Move-Item $_.FullName "$Out\fps_$k${i}_$n.png" -Force; $n++ } } }
