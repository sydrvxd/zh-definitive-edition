# effects.ps1 -Show FX_Name,ParticleSystem,... -Moments 3,10,25 -Out <folder> : takes series of pictures of effects, the same random numbers every time
#   -Old draws them with the pictures of the original.   effects.ps1 -Battle [-Map ..] : the greatest fights of computer players in fixed logic frames
#   The window lies outside of the screen and does not take the focus. Only one test per folder for settings may run at the same time.
param([string]$Show='',[string]$Moments='3,10,25,60',[string]$View='0:0.5',[switch]$Battle,[switch]$Old,[string]$Map='',[int]$AI=7,[int]$Frames=7200,[int]$Seed=78,
	[int]$X=1920,[int]$Y=1080,[int]$Net=91,[int]$Sec=150,[string]$Options='',[string]$Set='IdealStaticGameLOD=VeryHigh;StaticGameLOD=VeryHigh',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
$user="$Out\user$Net"; New-Item -ItemType Directory -Force "$user\Replays" | Out-Null; $env:DEFINITIVE_USER_DATA=$user; $env:DEFINITIVE_OFFSCREEN='1'
$text=(($Set -split ';' | Where-Object { $_ } | ForEach-Object { ($_ -split '=',2 | ForEach-Object Trim) -join ' = ' }) -join "`r`n")+"`r`n"; [IO.File]::WriteAllText("$user\Options.ini",$text); foreach($k in 2..60){ [IO.File]::WriteAllText(("$user\Options_Instance{0:00}.ini" -f $k),$text) } # older versions read these beside other games
$env:DEFINITIVE_EFFECTS=if($Old){'0'}else{'1'}; $kind=if($Old){'old'}else{'new'}; $log="$Out\effects$Net.log"; Remove-Item $log -ErrorAction Ignore
if($Battle){ if(-not $Map){ $Map='maps\destruction station\destruction station.map' }; $spec="simhost,$Map,$AI,$Frames,$Seed,$log,fastbattlehumans1observers${Options}net$Net" }
else{ if(-not $Map){ $Map='maps\defcon6\defcon6.map' }; $env:DEFINITIVE_SHOW="fx:$Show;$View;$Moments"; $spec="simhost,$Map,1,100000,5,$log,showhumans1${Options}net$Net" }
$t=Get-Date; $p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\effects$Net.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"$spec`""
$null=$p.Handle; try{ $p.PriorityClass='BelowNormal' }catch{}; while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300 }
if(-not $p.HasExited){ $p.Kill(); "stopped after $Sec s" } else { "exit $($p.ExitCode) after $([int]((Get-Date)-$t).TotalSeconds) s" }
Start-Sleep -Milliseconds 500; Select-String -Path $log -Pattern 'SHOW|RESULT' | ForEach-Object Line; Select-String -Path "$Out\effects$Net.err" -Pattern 'effects|shader' | ForEach-Object Line
$shots=@(Select-String -Path $log -Pattern 'SHOT (\S+)' | ForEach-Object { $_.Matches[0].Groups[1].Value })
$new=@(Get-ChildItem $user -Recurse -Filter 'sshot_*.png' -ErrorAction Ignore | Where-Object LastWriteTime -ge $t | Sort-Object Name)
if($new.Count -ne $shots.Count){ "WARNING: $($shots.Count) pictures taken, $($new.Count) found" }
for($i=0;$i -lt [Math]::Min($new.Count,$shots.Count);$i++){ Move-Item $new[$i].FullName "$Out\$($shots[$i])_$kind.png" -Force }; "$([Math]::Min($new.Count,$shots.Count)) pictures in $Out"
