# smooth.ps1 -Game dir -Before dir : does the game stutter more than an older program? A match with 7 computer players and one observer, measured with
#   pictures from the first frame on: the first ten seconds, the start, and 20 seconds each from the logic frames in -Frames on. The camera visits the
#   bases and the fights. Both programs play the same match at the same time beside other tests, so both have the same load. Compared is the work of the
#   main thread (time in which it really had a processor): not more than 10 percent more, not more pictures above 50 ms. The program before needs the
#   recorder too (0.2.2 or newer).
# smooth.ps1 -Game dir : only this program. A picture with more than 50 ms of work after the first ten seconds is an error.
# smooth.ps1 -Game dir -Quiet : absolute numbers, stops all other tests with pictures (lock.sh quiet), only if they are asked for. The limits are: average
#   above 120, slowest percent above 60 pictures per second, no picture above 50 ms after the first ten seconds.
# Printed for every part: average, slowest percent and longest picture without what other programs took away (waiting for the graphics card counts), the
#   work, and the causes of all pictures above 50 ms. Every value is the median of -Runs matches. The exit code is the number of broken limits.
# -Read only judges the results of an earlier call again.
param([string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Before='',[string]$Name='smooth',[int]$Runs=0,[string]$Frames='',
	$Map='maps\destruction station\destruction station.map',[int]$AI=7,[int]$Seed=78,$Opt='gla4',[int]$X=2560,[int]$Y=1440,[int]$Net=180,[int]$Sec=600,
	[string]$Out="$PSScriptRoot\..\..\build\tests",[switch]$Quiet,[switch]$Read,[int]$Single=0)
$ErrorActionPreference='Stop'; [Threading.Thread]::CurrentThread.CurrentCulture=[Globalization.CultureInfo]::InvariantCulture
New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
if(-not $Runs){ $Runs=if($Before){ 3 } else { 1 } }; if(-not $Frames){ $Frames=if($Before){ '3000-6000-12000' } else { '3000-6000' } }
$programs=[ordered]@{ now=(Resolve-Path $Game).Path }; if($Before){ $programs.before=(Resolve-Path $Before).Path }

if($Single){ # one match with each program, both at the same time
	$env:DEFINITIVE_OFFSCREEN='1'; $env:DEFINITIVE_NO_VSYNC='1'; $all=@(); $t=Get-Date; $k=0
	foreach($w in $programs.Keys){
		$f="$Out\${Name}_$w$Single"; Remove-Item "$f.log*","$f.stalls" -ErrorAction Ignore; New-Item -ItemType Directory -Force "$f.user\Replays" | Out-Null
		$env:DEFINITIVE_USER_DATA="$f.user"; $env:DEFINITIVE_STALLS="$f.stalls"
		$p=Start-Process "$($programs[$w])\ZHDefinitive.exe" -WorkingDirectory $programs[$w] -PassThru -RedirectStandardError "$f.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart -noshellmap -lanSelfTest `"simhost,$Map,$AI,1000000,$Seed,$f.log,humans1observersnet$($Net+$k)smooth$Frames$Opt`""
		$null=$p.Handle; try{ $p.PriorityClass='BelowNormal' }catch{}; $all+=$p; $k++ }
	while(@($all | Where-Object { -not $_.HasExited }).Count -and ((Get-Date)-$t).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 500 }
	$all | Where-Object { -not $_.HasExited } | ForEach-Object { $_.Kill(); "stopped after $Sec s" }
	"match $Single took $([int]((Get-Date)-$t).TotalSeconds) s"; exit 0
}

$lock='F:\ZH-LAN-Build\lock.sh' # several tests on one computer wait for each other here
if(-not $Read){ foreach($i in 1..$Runs){
	$call=@('-NoProfile','-File',$PSCommandPath,'-Single',$i,'-Name',$Name,'-Game',$programs.now,'-Frames',$Frames,'-Map',$Map,'-AI',$AI,'-Seed',$Seed,'-X',$X,'-Y',$Y,'-Net',$Net,'-Sec',$Sec,'-Out',$Out)
	if($Opt){ $call+='-Opt',$Opt }; if($Before){ $call+='-Before',$programs.before }
	$kind=if($Quiet){ 'quiet' } else { 'gpu' }
	if(Test-Path $lock){ & "$env:ProgramFiles\Git\bin\bash.exe" ($lock -replace '\\','/') $kind pwsh @call 2>$null | Tee-Object -FilePath "$Out\${Name}_$i.txt" } else { pwsh @call | Tee-Object -FilePath "$Out\${Name}_$i.txt" }
} }
$alone=$Quiet -and -not $Before -and -not @(1..$Runs | Where-Object { Select-String -Path "$Out\${Name}_$_.txt" -Pattern '^NOT QUIET' -ErrorAction Ignore }).Count

function Get-Median($v){ $v=@($v | Sort-Object); if($v.Count){ $v[[int][Math]::Floor(($v.Count-1)/2)] } else { [double]::NaN } }
$bad=@(); $parts=@{}; $stalls=@{}
foreach($w in $programs.Keys){ foreach($i in 1..$Runs){
	$f="$Out\${Name}_$w$i"; $lines=@(Get-Content "$f.log" -ErrorAction Ignore)
	if(-not ($lines -match '^RESULT OK')){ $bad+="$w ${i}: the match did not reach its end, $f.log"; continue }
	foreach($l in $lines -match '^SMOOTH '){ $h=@{}; [regex]::Matches($l,'(\w+)=(\S+)') | ForEach-Object { $h[$_.Groups[1].Value]=$_.Groups[2].Value }
		$parts["$w $(($l -split ' ')[1])"]=@($parts["$w $(($l -split ' ')[1])"])+$h }
	$stalls["$w$i"]=@(Get-Content "$f.stalls" -ErrorAction Ignore | Where-Object { $_ -match '^SLOW (\S+) t=(\S+) frame=(\d+) own=(\S+)' -and [double]$Matches[4] -gt 50 -and $Matches[1] -notin 'all','fast','settle','first10' })
} }
$rows=foreach($part in @('first10','start')+@($Frames -split '-' | ForEach-Object { "frame$_" })){ foreach($w in $programs.Keys){
	$v=@($parts["$w $part"] | Where-Object { $_ }); if(-not $v.Count){ continue }; $m=@{}; foreach($k in 'own','ownslow1','ownworst','own50','busy','busyslow1','busyworst','busy50','objects'){ $m[$k]=Get-Median ($v | ForEach-Object { [double]$_[$k] }) }
	[pscustomobject]@{ Part=$part; Program=$w; Runs=$v.Count; Objects=$m.objects; 'Average/s'=[Math]::Round(1000/$m.own); 'Slowest 1%/s'=[Math]::Round(1000/$m.ownslow1); 'Longest ms'=[Math]::Round($m.ownworst); 'Above 50 ms'=$m.own50
		'| Work ms'=[Math]::Round($m.busy,1); 'Work slowest 1% ms'=[Math]::Round($m.busyslow1,1); 'Work longest ms'=[Math]::Round($m.busyworst); 'Work above 50 ms'=$m.busy50 } } }
($rows | Format-Table * -AutoSize | Out-String -Width 260).Trim(); ''
foreach($r in $rows | Where-Object { $_.Program -eq 'now' -and $_.Part -ne 'first10' }){ $limits=@()
	if($r.'Average/s' -lt 120){ $limits+="$($r.Part): average $($r.'Average/s') pictures per second, wanted 120" }
	if($r.'Slowest 1%/s' -lt 60){ $limits+="$($r.Part): slowest percent $($r.'Slowest 1%/s') pictures per second, wanted 60" }
	if($r.'Above 50 ms' -gt 0){ $limits+="$($r.Part): $($r.'Above 50 ms') pictures above 50 ms, longest $($r.'Longest ms') ms" }
	if($alone){ $bad+=$limits; continue }
	$limits | ForEach-Object { "does not count, the computer had other work: $_" }
	if(-not $Before){ if($r.'Work above 50 ms' -gt 0){ $bad+="$($r.Part): $($r.'Work above 50 ms') pictures with more than 50 ms of work, longest $($r.'Work longest ms') ms" }; continue }
	$o=$rows | Where-Object { $_.Program -eq 'before' -and $_.Part -eq $r.Part }; if(-not $o -or -not $o.'| Work ms'){ $bad+="$($r.Part): the program before did not measure its work, it is older than this test"; continue }
	foreach($k in '| Work ms','Work slowest 1% ms'){ if($r.$k -gt $o.$k*1.1+0.2){ $bad+="$($r.Part): $($k.Trim('| ')) $($r.$k), before $($o.$k)" } }
	if($r.'Work above 50 ms' -gt $o.'Work above 50 ms'){ $bad+="$($r.Part): $($r.'Work above 50 ms') pictures with more than 50 ms of work, before $($o.'Work above 50 ms')" } }
foreach($w in $programs.Keys){ $sum=@{}; $count=0; foreach($i in 1..$Runs){ foreach($l in $stalls["$w$i"]){ $count++; $busy=if($l -match '# busy:(.*?)( \||$)'){ $Matches[1] } else { ($l -split '\|')[0] }
		foreach($m in [regex]::Matches($busy,'(\w+)=([\d.]+)')){ if($m.Groups[1].Value -notin 't','frame','own','ms','busy'){ $sum[$m.Groups[1].Value]+=[double]$m.Groups[2].Value } } } }
	if($count){ "$w, causes of the $count pictures above 50 ms in all matches (ms of work): " + (($sum.GetEnumerator() | Sort-Object Value -Descending | Select-Object -First 8 | ForEach-Object { "$($_.Key) $([Math]::Round($_.Value))" }) -join ', ')
		$stalls.Keys | Where-Object { $_ -like "$w*" } | Sort-Object | ForEach-Object { $stalls[$_] } | Sort-Object { [double]($_ -replace '.* own=(\S+).*','$1') } -Descending | Select-Object -First 5 | ForEach-Object { '  ' + $_.Substring(0,[Math]::Min(260,$_.Length)) } } }
if($bad){ $bad | ForEach-Object { "FAILED $_" } } else { 'OK' }
exit $bad.Count
