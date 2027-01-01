# places.ps1 -Map 'maps\defcon6\defcon6.map' -Places '1200:1300:0:1.0,1200:1300:0:0.4' -Levels '0,3' -Game <staged folder> -Out <folder>
#   takes pictures of places of a map, each with several levels of the landscape (Ground in Options.ini, 0 = like the original), always with the same camera
#   -Step 4 -Levels '3,3,3,3'  takes a series, one picture every 4 frames of the match
#   -Places  x:y:angle:zoom[:pitch],...   The window lies outside of the screen and does not take the focus.
param([Parameter(Mandatory)][string]$Name,[Parameter(Mandatory)][string]$Places,[string]$Levels='0,3',[int]$Step=50,[string]$Map='maps\defcon6\defcon6.map',[int]$X=2560,[int]$Y=1440,[int]$Net=160,[int]$Sec=150,
	[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user$Net" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$user=$env:DEFINITIVE_USER_DATA; $log="$Out\$Name.log"; Remove-Item $log -ErrorAction Ignore; $env:DEFINITIVE_PLACES="$Places;$Levels;$Step"; $env:DEFINITIVE_OFFSCREEN='1'; $t=Get-Date
$p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\$Name.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"simhost,$Map,1,100000,5,$log,placeshumans1net$Net`""
$null=$p.Handle; try { $p.PriorityClass='BelowNormal' } catch {}
while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300 }
if(-not $p.HasExited){ $p.Kill(); "stopped after $Sec s" } else { "exit $($p.ExitCode) after $([int]((Get-Date)-$t).TotalSeconds) s" }
Start-Sleep -Milliseconds 500; Select-String -Path $log -Pattern 'PLACE|RESULT' | ForEach-Object Line; Select-String -Path "$Out\$Name.err" -Pattern 'Landscape|ground shader' | ForEach-Object Line
$shots=@(Select-String -Path $log -Pattern 'PLACE (\d+) level=(\d+)' | ForEach-Object { '{0}_{1:00}_{2}' -f $Name,[int]$_.Matches[0].Groups[1].Value,$_.Matches[0].Groups[2].Value })
$new=@(Get-ChildItem $user -Recurse -Filter 'sshot_*.png' -ErrorAction Ignore | Where-Object LastWriteTime -ge $t | Sort-Object Name)
if($new.Count -ne $shots.Count){ "WARNING: $($shots.Count) pictures taken, $($new.Count) found" }
for($i=0;$i -lt [Math]::Min($new.Count,$shots.Count);$i++){ Move-Item $new[$i].FullName "$Out\$($shots[$i]).png" -Force; "$($shots[$i]).png" }
