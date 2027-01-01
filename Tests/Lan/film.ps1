# film.ps1 -Scene <file> [-Old] [-Map ..] -Out <folder> : films a scene of ShowDemo.cpp, the commands are explained at the top of that file. Writes <scene>_new.mkv or <scene>_old.mkv
#   Every picture is one fixed step of the match (60 for each second), so the film is smooth on every computer, and old and new are the same moment in every picture.
#   -Old      looks like the original: everything that was added is off. New models and pictures come from packs, for the old ones -Game needs a folder without them
#   -Encoder  options of ffmpeg for the pictures. Without a card of NVIDIA: '-c:v libx264 -preset veryfast -crf 12'
#   -Set      more lines for Options.ini, separated by ;
#   The window lies outside of the screen and does not take the focus, nothing is heard. The sound of the film has no music.
param([Parameter(Mandatory)][string]$Scene,[switch]$Old,[string]$Map='maps\tournament desert\tournament desert.map',[int]$X=2560,[int]$Y=1440,[int]$Net=170,[int]$Sec=300,[string]$Set='',
	[string]$Encoder='-c:v hevc_nvenc -preset p4 -rc constqp -qp 10',[string]$Ffmpeg='ffmpeg',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$ErrorActionPreference='Stop'
$program=(Get-Command $Ffmpeg -ErrorAction Ignore).Source; if(-not $program){ 'ffmpeg was not found, -Ffmpeg <file>'; exit 1 }
$Scene=(Resolve-Path $Scene).Path; $Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
$name=[IO.Path]::GetFileNameWithoutExtension($Scene)+($Old ? '_old' : '_new'); $user="$Out\user$Net"; New-Item -ItemType Directory -Force "$user\Replays" | Out-Null
$log="$Out\$name.log"; $pictures="$Out\$name.pictures.mkv"; $sound="$Out\$name.f32"; $film="$Out\$name.mkv"; Remove-Item $log,$pictures,$sound,$film -ErrorAction Ignore
$options='IdealStaticGameLOD=High;StaticGameLOD=High;DynamicLOD=no;MusicVolume=0;NetworkLatencyFontSize=0;RenderFpsFontSize=0;SystemTimeFontSize=0;GameTimeFontSize=0;PlayerInfoListFontSize=0'
if($Old){ $options+=';AdvancedLighting=no;AdvancedShadows=no;EnablePostProcessing=no;PicturePhysics=no;WaterReflections=no;ExplosionDynamicLights=no;VehicleHeadlights=no;SunShadows=1;CornerShade=no;Reflections=no;ExtraWeather=no;Ground=0;Trees=0;Weather=0;Grass=0;AntiAliasing=0;TextureFilter=Bilinear;BridgeShadows=no;ShadowsForProps=no;ShadowsForProjectiles=no'
	[IO.File]::WriteAllText("$user\scene.txt","levels 0`n"+[IO.File]::ReadAllText($Scene)); $Scene="$user\scene.txt" }
[IO.File]::WriteAllText("$user\Options.ini",((("$options;$Set" -split ';' | Where-Object { $_ } | ForEach-Object { ($_ -split '=',2 | ForEach-Object Trim) -join ' = ' }) -join "`r`n")+"`r`n"))
$env:DEFINITIVE_USER_DATA=$user; $env:DEFINITIVE_OFFSCREEN='1'; $env:DEFINITIVE_NO_VSYNC='1'; $env:DEFINITIVE_SPREAD='0'; $env:DEFINITIVE_DEMO=$Scene; $env:DEFINITIVE_FILM_SOUND=$sound
$env:DEFINITIVE_FILM="`"$program`" -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgra -s %wx%h -r 60 -i - -vf scale=out_color_matrix=bt709:out_range=tv,format=yuv444p $Encoder -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv `"$pictures`""
try{
	$t=Get-Date; $p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$Out\$name.err" -ArgumentList "-win -xres $X -yres $Y -quickstart -noshellmap -lanSelfTest `"simhost,$Map,1,1000000,5,$log,demohumans1net$Net`""
	$null=$p.Handle; try{ $p.PriorityClass='BelowNormal' }catch{}; while(-not $p.HasExited -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300 }
	if(-not $p.HasExited){ $p.Kill(); "stopped after $Sec s"; exit 1 }
}finally{ $env:DEFINITIVE_FILM=$env:DEFINITIVE_FILM_SOUND=$env:DEFINITIVE_DEMO=$null }
$lines=@(Select-String -Path $log -Pattern 'DEMO|FILM|RESULT' | ForEach-Object Line); $lines | Group-Object | ForEach-Object { $_.Count -gt 1 ? "$($_.Count)x $($_.Name)" : $_.Name }
if(-not ($lines -match 'DEMO film [1-9]') -or -not (Test-Path $pictures)){ "no film, see $log and $Out\$name.err"; exit 1 }
& $program -hide_banner -loglevel error -y -i $pictures -f f32le -ar 48000 -ac 2 -i $sound -c:v copy -c:a flac $film; if($LASTEXITCODE){ exit 1 }
Remove-Item $pictures,$sound; "$film, $([int]((Get-Date)-$t).TotalSeconds) s"
