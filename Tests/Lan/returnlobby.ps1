# returnlobby.ps1 : two windows meet in the real LAN lobby and play, one of them crashes, is started again and accepts the offer in the main menu; takes pictures
# -Shots: seconds after the second start
param($Name='returnlobby',$Frames=2600,$KillAt=900,$Sec=200,$Opt='fastwait240',$Shots='10,15,22,26,30,40',[int]$Net=170,[ValidateSet('host','join')][string]$Crash='join',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests\return")
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
$env:DEFINITIVE_OFFSCREEN='1'; Add-Type -AssemblyName System.Drawing
Add-Type 'using System; using System.Runtime.InteropServices; public class W { public struct R { public int L,T,R_,B; } delegate bool F(IntPtr h,IntPtr l); [DllImport("user32.dll")] static extern bool EnumWindows(F f,IntPtr l); [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h,out int p); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h); public static IntPtr Of(int pid){ IntPtr b=IntPtr.Zero; int m=0; EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); R r; if(p==pid&&IsWindowVisible(h)&&GetClientRect(h,out r)&&r.R_*r.B>m){ m=r.R_*r.B; b=h; } return true; },IntPtr.Zero); return b; } [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out R r); [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f); [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }'
[W]::SetProcessDPIAware() | Out-Null
Remove-Item "$Out\${Name}_*" -Recurse -ErrorAction Ignore
function Start-Player($role,$life,$extra){ $f="$Out\${Name}_$role$life"
 # Every player has a folder of their own, like on real computers. The file for the return is in there.
 $env:DEFINITIVE_USER_DATA="$Out\${Name}_${role}_user"; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
 $p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$f.err" -RedirectStandardOutput "$f.out" -ArgumentList "-win -xres 1280 -yres 720 -noaudio -quickstart -lanSelfTest `"lobby$role,maps\defcon6\defcon6.map,5,$Frames,78,$f.log,${Opt}${extra}net$Net`""
 $null=$p.Handle; $p }
function Save-Picture($p,$file){ $h=[W]::Of($p.Id); $q=New-Object W+R; [W]::GetClientRect($h,[ref]$q)|Out-Null; if($q.R_ -lt 10){ return }
 $b=New-Object Drawing.Bitmap $q.R_,$q.B; $g=[Drawing.Graphics]::FromImage($b); $dc=$g.GetHdc(); [W]::PrintWindow($h,$dc,3)|Out-Null; $g.ReleaseHdc($dc); $b.Save($file); $g.Dispose(); $b.Dispose() }
$ps=[ordered]@{}; foreach($role in 'host','join'){ $ps[$role]=Start-Player $role 0 $(if($role -eq $Crash){"killat$KillAt"}); Start-Sleep -Milliseconds 400 }
$begin=Get-Date; $crashed=$null; $isBack=$false; $todo=[Collections.Generic.List[int]]@($Shots -split ',' | ForEach-Object {[int]$_}); $i=0
while(((Get-Date)-$begin).TotalSeconds -lt $Sec -and (@($ps.Values|Where-Object{-not $_.HasExited}).Count -or -not $isBack)){ Start-Sleep -Milliseconds 400
 if(-not $crashed -and $ps[$Crash].HasExited){ $crashed=Get-Date; "crashed after $([int]($crashed-$begin).TotalSeconds) s, exit $($ps[$Crash].ExitCode)"; if($ps[$Crash].ExitCode -ne 3){ break } }
 # Time for a picture of the players who wait, before the other one is started again.
 if($crashed -and -not $isBack -and ((Get-Date)-$crashed).TotalSeconds -ge 20){ foreach($role in $ps.Keys){ if($role -ne $Crash){ Save-Picture $ps[$role] "$Out\${Name}_waiting.png" } }; $isBack=$true; $ps[$Crash]=Start-Player $Crash 1 'comeback'; $second=Get-Date }
 if($isBack -and $todo.Count -and ((Get-Date)-$second).TotalSeconds -ge $todo[0]){ $todo.RemoveAt(0); foreach($role in $ps.Keys){ if(-not $ps[$role].HasExited){ Save-Picture $ps[$role] "$Out\${Name}_${i}_$role.png" } }; $i++ } }
"$([int]((Get-Date)-$begin).TotalSeconds) s"; $ps.Values | ForEach-Object { if(-not $_.HasExited){ $_.Kill(); 'KILLED' } }
Get-ChildItem "$Out\${Name}_*.log" | ForEach-Object { "-- $($_.BaseName)"; Get-Content $_ | Where-Object { $_ -notmatch 'REPAIR FILE' } | Select-Object -Last 24 }
