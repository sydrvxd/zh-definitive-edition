# interface.ps1 -Side 0 -Game <staged folder> -Out <folder> : a match with a real player, takes a picture of each part of the interface
#   -Side 0 America, 1 China, 2 GLA, -1 the menus instead of a match (-Menus all, weak, defaults, grades or share, see ShowInterface.cpp).  The window lies outside of the screen and does not take the focus.
param([int]$Side=0,[string]$Name='interface',[string]$Map='maps\defcon6\defcon6.map',[int]$X=1920,[int]$Y=1080,[int]$Net=90,[int]$Sec=100,[int]$AI=3,[string]$Menus='all',[string]$Extra='',[switch]$Visible,[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$user=$env:DEFINITIVE_USER_DATA; $log="$Out\$Name.log"; Remove-Item $log -ErrorAction Ignore
if(-not $Visible){ $env:DEFINITIVE_OFFSCREEN='1' }; $t=Get-Date
$p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\$Name.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart $(if($Side -ge 0){'-noshellmap'}) $Extra -lanSelfTest `"$(if($Side -ge 0){"simhost,$Map,$AI,100000,5,$log,interfaceside${Side}humans1net$Net"}else{"menus,$Menus,0,100,1,$log,net$Net"})`""
$null=$p.Handle; while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300 }
if(-not $p.HasExited){ $p.Kill(); "stopped after $Sec s" } else { "exit $($p.ExitCode) after $([int]((Get-Date)-$t).TotalSeconds) s" }
Start-Sleep -Milliseconds 500; Select-String -Path $log -Pattern 'RESULT|^GRAPHICS|^SLOTS' | ForEach-Object Line
$shots=@(Select-String -Path $log -Pattern 'SHOT (\d+) (\S+)' | ForEach-Object { '{0}_{1:00}_{2}' -f $Name,[int]$_.Matches[0].Groups[1].Value,$_.Matches[0].Groups[2].Value })
$new=@(Get-ChildItem $user -Recurse -Filter 'sshot_*.png' -ErrorAction Ignore | Where-Object LastWriteTime -ge $t | Sort-Object Name)
if($new.Count -ne $shots.Count){ "WARNING: $($shots.Count) pictures taken, $($new.Count) found" }
for($i=0;$i -lt [Math]::Min($new.Count,$shots.Count);$i++){ Move-Item $new[$i].FullName "$Out\$($shots[$i]).png" -Force; "$($shots[$i]).png" }
