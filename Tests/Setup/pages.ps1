# Takes a picture of every page of the setup and the uninstaller, without a click on the desktop: the windows lie outside of the screen,
# the pages are changed from inside. Needs Windows PowerShell, the programs are loaded into it:
# powershell -Sta -File Tests/Setup/pages.ps1 -Setup <setup file> -Original <folder of the original game> -Work <test folder> -Out <pictures> [-Language en]
# Installs to -Work without a shortcut and without an entry in "Apps" and removes it again.
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Original, [Parameter(Mandatory)][string]$Work, [Parameter(Mandatory)][string]$Out, [string]$Language = 'de')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type 'using System; using System.Runtime.InteropServices; public class P { [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f); }'
$null = New-Item -ItemType Directory -Force $Out, $Work; $Work = (Resolve-Path $Work).Path; $Original = (Resolve-Path $Original).Path; $Setup = (Resolve-Path $Setup).Path; $Out = (Resolve-Path $Out).Path; $any = [Reflection.BindingFlags]'Public,NonPublic,Instance,Static'
[Windows.Forms.Application]::EnableVisualStyles()
function Field($o, $name) { $o.GetType().GetField($name, $any).GetValue($o) }
function Open-Window($file, $settings) {
	$script:program = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes($file))
	$p = $program.GetType('Program'); $p.GetField('German').SetValue($null, $Language -eq 'de'); $p.GetField('LogFile').SetValue($null, "$Out\pages.log")
	$o = [Activator]::CreateInstance($program.GetType('Options')); foreach ($k in $settings.Keys) { $o.GetType().GetField($k).SetValue($o, $settings[$k]) }
	$w = [Activator]::CreateInstance($program.GetType('SetupWindow'), @($o)); $w.StartPosition = 'Manual'; $w.Location = New-Object Drawing.Point -32000, 100; $w.ShowInTaskbar = $false
	$w.Icon = New-Object Drawing.Icon "$PSScriptRoot\..\..\Game\Code\Main\Product.ico"
	$w.Show(); $w
}
function Wait-Fade { 1..45 | ForEach-Object { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 20 } } # buttons change their colour slowly
function Wait-Window($w) { do { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 20 } while (Field $w 'busy'); Wait-Fade }
function Save-Picture($w, $name) {
	if ($name -ne '2-progress') { Wait-Fade }; $w.Refresh(); [Windows.Forms.Application]::DoEvents()
	$b = New-Object Drawing.Bitmap $w.Width, $w.Height; $g = [Drawing.Graphics]::FromImage($b); $dc = $g.GetHdc(); $null = [P]::PrintWindow($w.Handle, $dc, 2); $g.ReleaseHdc($dc)
	$b.Save("$Out\${name}_$Language.png"); $g.Dispose(); $b.Dispose(); "$name $($w.Width) x $($w.Height)"
}
$empty = "$Work\empty"; $null = New-Item -ItemType Directory -Force $empty; $dir = "$Work\ZH Definitive Edition"

$w = Open-Window $Setup @{ Game = $Original; Dir = $dir; Links = $false; Registry = $false }; Wait-Window $w; Save-Picture $w '1-start'
(Field $w 'main').PerformClick(); $taken = $false
while (Field $w 'busy') { [Windows.Forms.Application]::DoEvents(); if (-not $taken -and ((Field $w 'page').Controls | Where-Object { $_ -is [Windows.Forms.ProgressBar] -and $_.Value -gt 30 })) { Save-Picture $w '2-progress'; $taken = $true }; Start-Sleep -Milliseconds 5 }
Wait-Window $w; Save-Picture $w '3-done'; $w.Close()
$w = Open-Window $Setup @{ Game = $Original; Dir = $dir; Links = $false; Registry = $false }; Wait-Window $w; Save-Picture $w '4-update'; $w.Close()
$w = Open-Window $Setup @{ Game = $Original; Dir = "$Original\sub" }; Wait-Window $w; Save-Picture $w '5-folder'; $w.Close()
$null = New-Item -ItemType Directory -Force "$empty\ZH_Generals"; Set-Content "$empty\INIZH.big" 'cut off'
$w = Open-Window $Setup @{ Game = $empty; Dir = $dir }; Wait-Window $w; Save-Picture $w '5-incomplete'

# the last page with a changed original game, and the page for errors
$r = [Activator]::CreateInstance($program.GetType('CheckResult')); $r.GetType().GetField('Name').SetValue($r, '0.1.0-000000'); $r.GetType().GetField('Count').SetValue($r, 23)
foreach ($t in 'different version: PatchINI.big', 'not part of the game (mod?): !OtherMod.big', 'additional files (mod?): Maps\x\x.map') { $r.GetType().GetField('Original').GetValue($r).Add($t) }
$w.GetType().GetMethod('Done', $any).Invoke($w, @($r, $false)); Save-Picture $w '6-done-original-differs'
$w.GetType().GetMethod('Failed', $any).Invoke($w, @([Exception](New-Object IO.IOException "Example: The device is not ready.`r`n$dir"))); Save-Picture $w '7-error'; $w.Close()

$un = "$dir\Setup\Uninstall.exe"
$w = Open-Window $un @{ Dir = $dir; Check = $true }; Wait-Window $w; Save-Picture $w '8-check'; $w.Close()
$w = Open-Window $un @{ Dir = $dir }; Wait-Window $w; Save-Picture $w '9-uninstall'
(Field $w 'main').PerformClick(); Wait-Window $w; Save-Picture $w '10-uninstalled'; $w.Close()
for ($i = 0; $i -lt 40 -and (Test-Path $dir); $i++) { Start-Sleep -Milliseconds 250 }
if (Test-Path $dir) { "FAILED  left over: $dir" } else { 'ok      nothing left over' }
Remove-Item $empty -Recurse
