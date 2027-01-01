# view.ps1 -Name x -Rep battle.rep|none -Shots 14,30 : plays a replay (or shows the menu) in a window and takes pictures at the given seconds
param($Name='view',$Rep='none',$Shots='10,20',[int]$X=2560,[int]$Y=1440,$Options='-noshellmap',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type 'using System; using System.Runtime.InteropServices; public class W { public struct R { public int L,T,R_,B; } delegate bool F(IntPtr h,IntPtr l); [DllImport("user32.dll")] static extern bool EnumWindows(F f,IntPtr l); [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h,out int p); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h); public static IntPtr Of(int pid){ IntPtr b=IntPtr.Zero; int m=0; EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); R r; if(p==pid&&IsWindowVisible(h)&&GetClientRect(h,out r)&&r.R_*r.B>m){ m=r.R_*r.B; b=h; } return true; },IntPtr.Zero); return b; } [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out R r); [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f); [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }'
[W]::SetProcessDPIAware() | Out-Null
if(Test-Path $Rep){ Copy-Item $Rep "$env:DEFINITIVE_USER_DATA\Replays"; $Rep=Split-Path $Rep -Leaf }
$a="-win -xres $X -yres $Y -quickstart $Options"+$(if($Rep -ne 'none'){" -ignoreReplaySyncErrors -loadreplay $Rep"})
$p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardOutput "$Out\$Name.txt" -RedirectStandardError "$Out\$Name.err" -ArgumentList $a; $t=Get-Date; $i=0; $max=[long]0
foreach($s in ($Shots -split ',')){ while(((Get-Date)-$t).TotalSeconds -lt [int]$s -and -not $p.HasExited){ Start-Sleep -Milliseconds 300; $p.Refresh(); if(-not $p.HasExited){ $max=[Math]::Max($max,$p.PrivateMemorySize64) } }
 if($p.HasExited){ "EXITED code $($p.ExitCode)"; break }
 $h=[W]::Of($p.Id); $q=New-Object W+R; [W]::GetClientRect($h,[ref]$q)|Out-Null; if($q.R_ -lt 10){ 'no window'; continue }
 $b=New-Object Drawing.Bitmap $q.R_,$q.B; $g=[Drawing.Graphics]::FromImage($b); $dc=$g.GetHdc(); [W]::PrintWindow($h,$dc,3)|Out-Null; $g.ReleaseHdc($dc); $b.Save("$Out\${Name}_$i.png"); $g.Dispose(); $b.Dispose(); "picture $i at $s s"; $i++ }
if(-not $p.HasExited){ $p.Kill() }; "max $([int]($max/1MB)) MB"
