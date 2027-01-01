# return.ps1 -Scenarios join,host : games without pictures play LAN matches, players are killed, started again and return; the checksums of all processes are compared
# Every player has a list of lives. When a process kills itself (exit code 3), the next life starts after the delay.
param([string[]]$Scenarios=@(),[int]$Net=150,$Frames=5400,$Seed=78,$AI=5,$Sec=280,$Map='maps\defcon6\defcon6.map',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests\return")
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$all=[ordered]@{
 join     = @{ host=@('wait60');                    join=@('killat1500','comeback') }                                    # the second player crashes
 host     = @{ host=@('killat1500','comeback');     join=@('wait60') }                                                   # the host crashes, the other one gives the state
 three    = @{ host=@('wait60');                    join=@('killat1500','comeback'); third=@('wait60') }
 hostof3  = @{ host=@('killat1500','comeback');     join=@('wait60'); third=@('wait60') }
 both     = @{ host=@('wait60');                    join=@('killat1500','comeback'); third=@('killat1500','comeback') } # two players crash at the same time
 repair1  = @{ host=@('killstage1','comeback');     join=@('desync1500wait60') }                                         # the host crashes while it sends the state of a repair
 repair2  = @{ host=@('wait60');                    join=@('desync1500killstage2','comeback') }                          # the other one crashes after loading it
 repair3  = @{ host=@('killstage1','comeback');     join=@('desync1500wait60'); third=@('wait60') }
 again    = @{ host=@('wait60');                    join=@('killat1500','killat2400comeback','comeback') }               # crashes a second time after the return
 loading  = @{ host=@('wait60');                    join=@('killat1500','killstage2comeback','comeback'); third=@('wait60') } # crashes during the return
 source   = @{ host=@('killstage1wait60','comeback'); join=@('killat1500','comeback'); third=@('wait60') }               # the host crashes while it sends the state to the player who returns
 behind   = @{ host=@('wait60');                    join=@('killat1502','comeback'); third=@('wait60cut45') }             # one crashes and returns while the third has no connection, so that one misses the new session
 behind2  = @{ host=@('wait60cut45');               join=@('killat1500','comeback'); third=@('wait60') }                # the same with the host
 loss     = @{ host=@('wait60loss5');               join=@('killat1500loss5','comebackloss5') }
 loss3    = @{ host=@('wait60loss10');              join=@('killat1500loss10','comebackloss10'); third=@('wait60loss10') }
 badkey   = @{ host=@('wait10');                    join=@('killat1500','badkeycomeback'); third=@('wait10'); out='join' }
 nobody   = @{ host=@('wait10');                    join=@('killat1500'); third=@('wait10'); out='join' }                # nobody comes back
 nohost   = @{ host=@('killat1500');                join=@('wait10'); third=@('wait10'); out='host' }
 hostile  = @{ host=@('wait60');                    join=@('killat1500','comeback'); third=@('wait60'); hostile=$true }  # somebody else in the LAN sends broken and forged packets all the time
 badfile  = @{ host=@('wait10');                    join=@('killat1500','comeback'); third=@('wait10'); out='join'; break=$true } # the file for the return is damaged
 stop     = @{ host=@('wait240vote15');             join=@('killat1500'); third=@('wait240'); out='join' }               # the host does not want to wait any longer, then the old minute counts
 stop2    = @{ host=@('killat1500');                join=@('wait240vote15'); third=@('wait240vote15'); out='host' }      # the host is gone and the vote falls into the moment in which the others level their frames
 stop3    = @{ host=@('killat1500');                join=@('wait240vote30'); third=@('wait240vote30'); out='host' }      # both who are left press the button, that ends it at once like in the original game
 half     = @{ host=@('wait30');                    join=@('killat1500','comebackwait30'); third=@('killat1500'); out='third' } # two crash, only one returns
 late     = @{ host=@('wait240');                   join=@('killat1500','comeback'); delay=150 }                         # much later than the original game would wait
 cut      = @{ host=@('wait240');                   join=@('wait240cut100') }                                            # no crash, no connection for 100 seconds
}
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
if(-not $Scenarios.Count){ $Scenarios=@($all.Keys) }
$n=$Net
$runs=foreach($name in $Scenarios){ $s=$all[$name]; if(-not $s){ throw "unknown scenario $name" }
 Remove-Item "$Out\${name}_*" -Recurse -ErrorAction Ignore
 $roles='host','join','third' | Where-Object { $s[$_] }
 foreach($role in $roles){ [pscustomobject]@{ Name=$name; Role=$role; Lives=$s[$role]; Life=0; Net=$n; Humans=$roles.Count; Delay=[int]($s.delay ?? 3); Out=$s.out; Process=$null; EndedAt=$null; Codes=@() } }
 $n++ }
function Start-Life($r){
 $f="$Out\$($r.Name)_$($r.Role)$($r.Life)"
 # Every player has a folder of their own, like on real computers. The file for the return is in there.
 $env:DEFINITIVE_USER_DATA="$Out\$($r.Name)_$($r.Role)_user"; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
 $r.Process=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "-headless -noaudio -quickstart -lanSelfTest `"sim$($r.Role),$Map,$AI,$Frames,$Seed,$f.log,fast$($r.Lives[$r.Life])$(if($r.Humans -gt 2){'humans3'})net$($r.Net)`""
 $null=$r.Process.Handle # otherwise the exit code is lost
 $r.EndedAt=$null }
# Packets with a right header, so that they are not thrown away before the return looks at them: random sizes, forged questions, answers and sessions (108 bytes).
Add-Type 'using System; using System.Net; using System.Net.Sockets; using System.Threading; public static class Hostile {
 public static volatile bool Stop; public static long Sent;
 static void Send(Socket s, EndPoint to, byte[] data){ var p=new byte[6+data.Length]; p[4]=0x0D; p[5]=0xF0; data.CopyTo(p,6); uint c=0; for(int i=4;i<p.Length;++i){ uint h=c>>31; c=(c<<1)+p[i]+h; } BitConverter.GetBytes(c).CopyTo(p,0);
  uint m=0xFADE; for(int i=0;i+4<=p.Length;i+=4){ uint v=BitConverter.ToUInt32(p,i)^m; var b=BitConverter.GetBytes(v); Array.Reverse(b); b.CopyTo(p,i); m+=0x321; } s.SendTo(p,to); Interlocked.Increment(ref Sent); }
 public static void Run(string from, string[] targets){ new Thread(()=>{ var r=new Random(1); var s=new Socket(AddressFamily.InterNetwork,SocketType.Dgram,ProtocolType.Udp); s.Bind(new IPEndPoint(IPAddress.Parse(from),8088)); s.IOControl(-1744830452,new byte[4],null);
  while(!Stop){ foreach(var t in targets){ var to=new IPEndPoint(IPAddress.Parse(t),8088); int size=r.Next(2)==0?108:r.Next(5,470); var d=new byte[size]; r.NextBytes(d); d[0]=0xDE; d[1]=0x5A; d[2]=0x48; d[3]=1;
    if(size==108){ d[4]=(byte)r.Next(1,6); d[5]=(byte)r.Next(0,9); d[6]=(byte)r.Next(0,9); d[7]=(byte)r.Next(0,4); } try{ Send(s,to,d); }catch(SocketException){} } Thread.Sleep(3); } s.Close(); }){IsBackground=true}.Start(); } }'
$runs | ForEach-Object { Start-Life $_ }
foreach($r in $runs | Where-Object { $_.Role -eq 'host' -and $all[$_.Name].hostile }){ [Hostile]::Run("127.0.$($r.Net).9",@(1..$r.Humans | ForEach-Object { "127.0.$($r.Net).$_" })) }
$begin=Get-Date
while(((Get-Date)-$begin).TotalSeconds -lt $Sec){ Start-Sleep -Milliseconds 300; $open=0
 foreach($r in $runs){
  if($r.Process -and $r.Process.HasExited){ $r.Codes+=$r.Process.ExitCode; $r.EndedAt=Get-Date; $r.Process=$null }
  $more=$r.Codes.Count -gt 0 -and $r.Codes[-1] -eq 3 -and $r.Life+1 -lt $r.Lives.Count
  if(-not $r.Process -and $more -and ((Get-Date)-$r.EndedAt).TotalSeconds -ge $r.Delay){ $r.Life++
   if($all[$r.Name].break){ $file="$Out\$($r.Name)_$($r.Role)_user\Return.txt"; [IO.File]::WriteAllBytes($file,[byte[]](Get-Content $file -AsByteStream -Raw)[0..150]) }
   Start-Life $r }
  # A player who may not return waits until the others are finished.
  $isWaste=$r.Out -eq $r.Role -and -not @($runs | Where-Object { $_.Name -eq $r.Name -and $_.Role -ne $r.Role -and $_.Process }).Count
  if($r.Process -and $isWaste){ $r.Process.Kill(); $r.Process.WaitForExit() }
  if($r.Process -or $more){ $open++ } }
 if(-not $open){ break } }
$runs | Where-Object Process | ForEach-Object { if(-not $_.Process.HasExited){ $_.Process.Kill() }; $_.Codes+='TIMEOUT' }
"$([int]((Get-Date)-$begin).TotalSeconds) s$(if([Hostile]::Sent){", $([Hostile]::Sent) hostile packets"})"; [Hostile]::Stop=$true
$failed=0
foreach($name in $Scenarios){ $players=@($runs | Where-Object Name -eq $name); $sums=@{}
 # In the frame in which a state is loaded the sum is made new, everywhere else the last sum of the match is shown. 00000000: nothing was calculated yet since a state was loaded.
 $skip=@(Select-String 'Return: session \d+ .*frame (\d+),' "$Out\${name}_*.log" | ForEach-Object { [int]$_.Matches[0].Groups[1].Value })
 $compared=0; $different=0; $first=''; $last=0; $bad=@(); $facts=@()
 foreach($r in $players){ foreach($life in 0..$r.Life){ $log="$Out\${name}_$($r.Role)$life.log"
  $text=@(Get-Content $log -ErrorAction Ignore)
  foreach($line in $text){ if($line -match '^FRAME (\d+) crc=(\w+)'){ $k=[int]$Matches[1]; if($k -lt 2 -or $k -in $skip -or $Matches[2] -eq '00000000'){ continue }
   if($sums.ContainsKey($k)){ $compared++; $last=[Math]::Max($last,$k); if($sums[$k] -ne $Matches[2]){ $different++; if(-not $first){ $first=$k } } } else { $sums[$k]=$Matches[2] } } }
  $facts+=@($text | Where-Object { $_ -match '^VOTE|REPAIR (Return: (finished|session|a packet|not possible|the match)|Player|The host)|still different|Out of sync|NOT REPAIRED|MISMATCH' } | ForEach-Object { "   $($r.Role)${life}: $($_ -replace '^REPAIR ')" })
  $bad+=@($text | Where-Object { $_ -match 'still different|NOT REPAIRED|MISMATCH' }) }
  $result=@($text | Where-Object { $_ -match '^RESULT' })[-1]
  if($r.Out -eq $r.Role){ if($r.Lives.Count -gt 1 -and $text -match 'Return: finished'){ $bad+="$($r.Role) must not return" } }
  elseif($result -notmatch '^RESULT OK'){ $bad+="$($r.Role): $($result ?? 'no result')" }
  elseif($r.Lives.Count -gt 1 -and -not ($text -match 'Return: finished')){ $bad+="$($r.Role) did not return" }
  $facts+="   $($r.Role): exit $($r.Codes -join ',') $result" }
 $ok=$different -eq 0 -and $bad.Count -eq 0 -and $last -ge $Frames-600; if(-not $ok){ $failed++ }
 "$(if($ok){'OK    '}else{'FAILED'}) ${name}: $compared sums compared up to frame $last, $different different, first $first $(($bad | Select-Object -Unique) -join ' | ')"; $facts }
"$($Scenarios.Count-$failed) of $($Scenarios.Count) scenarios ok"
