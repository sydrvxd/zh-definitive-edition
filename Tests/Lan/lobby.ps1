# lobby.ps1 : two windows meet in the real LAN lobby and play; the second one gets an error at frame 1500
#   -JoinGame <folder> : the second one starts from another folder, for example with other packs
param($Name='lobby',$Frames=2600,$Opt='fast',$JoinOpt='desync1500',$Role='lobby',$Sec=100,$Shots='30,55',[int]$Net=70,[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests",[string]$JoinGame=$Game)
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$Game=(Resolve-Path $Game).Path; $JoinGame=(Resolve-Path $JoinGame).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$L=$Out; $o=$Out; Add-Type -AssemblyName System.Drawing
Add-Type 'using System; using System.Runtime.InteropServices; public class W { public struct R { public int L,T,R_,B; } delegate bool F(IntPtr h,IntPtr l); [DllImport("user32.dll")] static extern bool EnumWindows(F f,IntPtr l); [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h,out int p); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h); public static IntPtr Of(int pid){ IntPtr b=IntPtr.Zero; int m=0; EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); R r; if(p==pid&&IsWindowVisible(h)&&GetClientRect(h,out r)&&r.R_*r.B>m){ m=r.R_*r.B; b=h; } return true; },IntPtr.Zero); return b; } [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out R r); [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f); [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }'
[W]::SetProcessDPIAware() | Out-Null
# Not $role: names are the same in upper and lower case, it would overwrite $Role and the lobby would be left out.
$ps=foreach($side in 'host','join'){ $f="$L\${Name}_$side"; $from=if($side -eq 'join'){$JoinGame}else{$Game}; Remove-Item "$f.*" -ErrorAction Ignore
 Start-Process "$from\ZHDefinitive.exe" -WorkingDirectory $from -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "-win -xres 1280 -yres 720 -noaudio -quickstart -lanSelfTest `"$Role$side,maps\defcon6\defcon6.map,5,$Frames,78,$f.log,${Opt}$(if($side -eq 'join'){$JoinOpt})net$Net`""; Start-Sleep -Milliseconds 400 }
$t=Get-Date; [long]$mem=0; $conn=@{}; $todo=[Collections.Generic.List[int]]@($Shots -split ',' | ForEach-Object {[int]$_}); $i=0
while(((Get-Date)-$t).TotalSeconds -lt $Sec -and @($ps|Where-Object{-not $_.HasExited}).Count){ Start-Sleep -Milliseconds 700
 foreach($p in $ps){ $p.Refresh(); if(-not $p.HasExited){ $mem=[Math]::Max($mem,$p.PrivateMemorySize64) } }
 Get-NetTCPConnection -OwningProcess $ps.Id -ErrorAction Ignore | ForEach-Object { $conn["TCP $($_.RemoteAddress):$($_.RemotePort) $($_.State)"]=1 }; Get-NetUDPEndpoint -OwningProcess $ps.Id -ErrorAction Ignore | ForEach-Object { $conn["UDP $($_.LocalAddress):$($_.LocalPort)"]=1 }
 if($todo.Count -and ((Get-Date)-$t).TotalSeconds -ge $todo[0]){ $todo.RemoveAt(0); $k=0; foreach($p in $ps){ if($p.HasExited){continue}; $q=New-Object W+R; [W]::GetClientRect([W]::Of($p.Id),[ref]$q)|Out-Null; if($q.R_ -lt 10){continue}
  $b=New-Object Drawing.Bitmap $q.R_,$q.B; $g=[Drawing.Graphics]::FromImage($b); $dc=$g.GetHdc(); [W]::PrintWindow([W]::Of($p.Id),$dc,3)|Out-Null; $g.ReleaseHdc($dc); $b.Save("$o\${Name}_${i}_$k.png"); $g.Dispose(); $b.Dispose(); $k++ }; $i++ } }
"$([int]((Get-Date)-$t).TotalSeconds) s, max $([int]($mem/1MB)) MB"; $conn.Keys | Sort-Object; $ps|ForEach-Object{ if(-not $_.HasExited){ $_.Kill(); 'KILLED' } }
foreach($side in 'host','join'){ "-- $side"; Get-Content "$L\${Name}_$side.log" -ErrorAction Ignore | Where-Object { $_ -notmatch 'REPAIR FILE|^MOVE' } | Select-Object -Last 24 }
