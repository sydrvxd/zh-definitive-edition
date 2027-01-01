# menus.ps1 : shows several menus and takes a picture of each; -Pc is the test address
param($Name='menus',[int]$X=2560,[int]$Y=1440,$Shots='9,17,28,36',$Map='x',[int]$Net=90,$Extra='',[string]$Game="$PSScriptRoot\..\..\build\stage",[string]$Out="$PSScriptRoot\..\..\build\tests")
$env:DEFINITIVE_OFFSCREEN='1' # no window on the screen, no sound
$Game=(Resolve-Path $Game).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out=(Resolve-Path $Out).Path
# The tests get a folder of their own for settings and replays, those of the user stay as they are.
if(-not $env:DEFINITIVE_USER_DATA){ $env:DEFINITIVE_USER_DATA="$Out\user" }; New-Item -ItemType Directory -Force "$env:DEFINITIVE_USER_DATA\Replays" | Out-Null
$o=$Out; Add-Type -AssemblyName System.Drawing
Add-Type 'using System; using System.Runtime.InteropServices; public class W { public struct R { public int L,T,R_,B; } delegate bool F(IntPtr h,IntPtr l); [DllImport("user32.dll")] static extern bool EnumWindows(F f,IntPtr l); [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h,out int p); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h); public static IntPtr Of(int pid){ IntPtr b=IntPtr.Zero; int m=0; EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); R r; if(p==pid&&IsWindowVisible(h)&&GetClientRect(h,out r)&&r.R_*r.B>m){ m=r.R_*r.B; b=h; } return true; },IntPtr.Zero); return b; } [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out R r); [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f); [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }'
[W]::SetProcessDPIAware()|Out-Null
$p=Start-Process "$Game\ZHDefinitive.exe" -WorkingDirectory $Game -PassThru -RedirectStandardError "$o\$Name.err" -ArgumentList "-win -xres $X -yres $Y -noaudio -quickstart $Extra -lanSelfTest `"menus,$Map,0,100,1,$Out\$Name.log,net$Net`""; $t=Get-Date; $i=0
foreach($s in $Shots -split ','){ while(((Get-Date)-$t).TotalSeconds -lt [int]$s){ Start-Sleep -Milliseconds 200 }; $p.Refresh(); if($p.HasExited){ "EXITED $($p.ExitCode)"; break }
 $q=New-Object W+R; [W]::GetClientRect([W]::Of($p.Id),[ref]$q)|Out-Null; $b=New-Object Drawing.Bitmap $q.R_,$q.B; $g=[Drawing.Graphics]::FromImage($b); $dc=$g.GetHdc(); [W]::PrintWindow([W]::Of($p.Id),$dc,3)|Out-Null; $g.ReleaseHdc($dc); $b.Save("$o\${Name}_$i.png"); $i++ }
if(-not $p.HasExited){ $p.Kill() }; "$i pictures"
