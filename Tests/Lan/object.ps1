# object.ps1 -Object GLABarracks -Game <staged folder> -Out <folder> : shows one object in all its states and takes pictures of it
#   -Views  angle:zoom[:pitch],...   -States  names of model conditions joined by +, NONE, KILL (destroyed, after 11 seconds),
#           MORNING, EVENING, STEALTH, FLASH (just selected), LIGHT (an explosion beside it), FOG
#   -Place water  beside water, otherwise the flattest place of the map
#   The window lies outside of the screen and does not take the focus.
param([Parameter(Mandatory)][string]$Object,[string]$Views='0:0.5',[string]$States='NONE,DAMAGED,REALLYDAMAGED,NIGHT,NIGHT+DAMAGED,SNOW,SNOW+DAMAGED,SNOW+REALLYDAMAGED,NIGHT+SNOW,GARRISONED,KILL',
	[string]$Map='maps\defcon6\defcon6.map',[int]$X=1920,[int]$Y=1080,[int]$Net=90,[int]$Sec=100,[switch]$Visible,$Place='',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$user=$env:DEFINITIVE_USER_DATA; $log="$Out\$Object.log"; Remove-Item $log -ErrorAction Ignore
$env:DEFINITIVE_SHOW="$Object;$Views;$States;$Place"; if(-not $Visible){ $env:DEFINITIVE_OFFSCREEN='1' }; $t=Get-Date
$p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\$Object.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"simhost,$Map,1,100000,5,$log,showhumans1net$Net`""
$null=$p.Handle; while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300 }
if(-not $p.HasExited){ $p.Kill(); "stopped after $Sec s" } else { "exit $($p.ExitCode) after $([int]((Get-Date)-$t).TotalSeconds) s" }
Start-Sleep -Milliseconds 500; Select-String -Path $log -Pattern 'SHOW|RESULT' | ForEach-Object Line
$shots=@(Select-String -Path $log -Pattern 'SHOT (\d+) (\S+) angle=(\S+) zoom' | ForEach-Object { '{0}_{1:00}_{2}_{3}' -f $Object,[int]$_.Matches[0].Groups[1].Value,$_.Matches[0].Groups[2].Value.Replace('+','-'),$_.Matches[0].Groups[3].Value })
# the pictures have the number of the process neither in the name nor inside, so only one such test may run at the same time
$new=@(Get-ChildItem $user -Recurse -Filter 'sshot_*.png' -ErrorAction Ignore | Where-Object LastWriteTime -ge $t | Sort-Object Name)
if($new.Count -ne $shots.Count){ "WARNING: $($shots.Count) pictures taken, $($new.Count) found" }
for($i=0;$i -lt [Math]::Min($new.Count,$shots.Count);$i++){ Move-Item $new[$i].FullName "$Out\$($shots[$i]).png" -Force; "$($shots[$i]).png" }
