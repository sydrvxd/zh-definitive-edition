# fps.ps1 -Name x -Frame 9000 : plays a match against the computer without pictures until the given logic frame, stops there and
#   measures the time of the pictures over a base and over the biggest fight. Same seed = same scene, so two versions can be compared.
#   Exit code 1 if a texture was fetched back from the graphics card during the match: the processor waits for that. The log has the names.
param($Name='fps',[int]$Frame=9000,[int]$X=2560,[int]$Y=1440,[int]$AI=6,[int]$Seed=5,$Map='maps\defcon6\defcon6.map',[int]$Net=20,[int]$Sec=420,$Opt='',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
. "$PSScriptRoot\games.ps1"; $free=Open-NetNumber $Net; $Net=$free.Net # taken by another game: the next one
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$env:DEFINITIVE_OFFSCREEN='1'; $env:DEFINITIVE_NO_VSYNC='1'; $env:DEFINITIVE_PERF_CSV="$Out\$Name.csv"; $f="$Out\$Name.log"; Remove-Item "$Out\$Name.log*","$Out\${Name}_*.png" -ErrorAction Ignore; '' | Set-Content "$f.go"; $t=Get-Date
$p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\$Name.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"simhost,$Map,$AI,1000000,$Seed,$f,fasthumans1fps${Frame}net$Net$Opt`""
$null=$p.Handle; while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300 }
if(-not $p.HasExited){ $p.Kill(); "stopped after $Sec s" } else { "exit $($p.ExitCode) after $([int]((Get-Date)-$t).TotalSeconds) s" }
Start-Sleep -Milliseconds 500; Select-String -Path $f -Pattern '^FPS|^RESULT' | ForEach-Object Line
$n='base','base_near','fight','base_noshadow','fight_noshadow','base_live','fight_live'; $i=0
Get-ChildItem $env:DEFINITIVE_USER_DATA -Recurse -Filter 'sshot_*.png' -ErrorAction Ignore | Where-Object LastWriteTime -ge $t | Sort-Object Name | ForEach-Object { Move-Item $_.FullName "$Out\${Name}_$($n[$i]).png" -Force; $i++ }
if(Select-String -Path $f -Pattern '^FPS FETCHED fromcard=[1-9]' -Quiet){ 'FAILED: textures were fetched back from the graphics card during the match'; Select-String -Path $f -Pattern '^FETCHED FROM CARD' | ForEach-Object Line; exit 1 }
