Add-Type -AssemblyName System.Drawing
$code=@"
using System;using System.Runtime.InteropServices;
public class M2{
 [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h,uint msg,IntPtr wp,IntPtr lp);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr hdc,uint flags);
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out RECT r);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls,string title);
 [DllImport("user32.dll")] public static extern IntPtr FindWindowExW(IntPtr p,IntPtr c,string cls,string title);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [StructLayout(LayoutKind.Sequential)] public struct RECT{public int l,t,r,b;}
}
"@
Add-Type -TypeDefinition $code
$exe = Join-Path $PSScriptRoot "build_v\Release\qingxinotepad.exe"
$doc = Join-Path $PSScriptRoot "dist\mdtest.md"
$p = Get-Process qingxinotepad -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { Start-Process -FilePath $exe -ArgumentList "`"$doc`""; Start-Sleep -Seconds 3; $p = Get-Process qingxinotepad | Select-Object -First 1 }
$h = $p.MainWindowHandle
[void][M2]::SetForegroundWindow($h)
[void][M2]::PostMessageW($h,0x111,[IntPtr]41027,[IntPtr]0)
Start-Sleep -Seconds 2
$pv = [M2]::FindWindowExW($h,[IntPtr]0,"QnpMdPreview",$null)
"mdPanel=$pv visible=$([M2]::IsWindowVisible($pv))"
$r=New-Object M2+RECT
[M2]::GetWindowRect($h,[ref]$r) | Out-Null
$bm = New-Object System.Drawing.Bitmap(($r.r-$r.l),($r.b-$r.t))
$g = [System.Drawing.Graphics]::FromImage($bm)
$hdc=$g.GetHdc()
[void][M2]::PrintWindow($h,$hdc,2)
$g.ReleaseHdc($hdc); $g.Dispose()
$bm.Save((Join-Path $PSScriptRoot "shot_md.png")); $bm.Dispose()
[void][M2]::PostMessageW($h,0x111,[IntPtr]41026,[IntPtr]0)
Start-Sleep -Seconds 2
$mw = [M2]::FindWindowW($null,"数学公式渲染")
"mathWin=$mw"
if($mw -ne [IntPtr]0){
  $r2=New-Object M2+RECT
  [void][M2]::GetWindowRect($mw,[ref]$r2)
  $bm2 = New-Object System.Drawing.Bitmap(($r2.r-$r2.l),($r2.b-$r2.t))
  $g2 = [System.Drawing.Graphics]::FromImage($bm2)
  $hdc2=$g2.GetHdc()
  [void][M2]::PrintWindow($mw,$hdc2,2)
  $g2.ReleaseHdc($hdc2); $g2.Dispose()
  $bm2.Save((Join-Path $PSScriptRoot "shot_math.png")); $bm2.Dispose()
}
