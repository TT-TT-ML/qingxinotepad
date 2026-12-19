Add-Type -AssemblyName System.Drawing
$code=@"
using System;using System.Text;using System.Runtime.InteropServices;
public class T1{
 [DllImport("user32.dll")] public static extern IntPtr GetMenu(IntPtr h);
 [DllImport("user32.dll")] public static extern IntPtr GetSubMenu(IntPtr m,int i);
 [DllImport("user32.dll")] public static extern int GetMenuItemCount(IntPtr m);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetMenuStringW(IntPtr m,uint pos,StringBuilder sb,int max,uint flags);
 [DllImport("user32.dll")] public static extern int GetMenuItemID(IntPtr m,int pos);
 [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h,uint msg,IntPtr wp,IntPtr lp);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr hdc,uint flags);
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out RECT r);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls,string title);
 [DllImport("user32.dll")] public static extern IntPtr FindWindowExW(IntPtr p,IntPtr c,string cls,string title);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [StructLayout(LayoutKind.Sequential)] public struct RECT{public int l,t,r,b;}
 public static string Text(IntPtr m,int pos){StringBuilder sb=new StringBuilder(256);GetMenuStringW(m,(uint)pos,sb,256,0x400);return sb.ToString();}
 public static uint Find(IntPtr root,string want){
   int n=GetMenuItemCount(root);
   for(int i=0;i<n;i++){
     IntPtr sub=GetSubMenu(root,i);
     if(sub==IntPtr.Zero) continue;
     int m=GetMenuItemCount(sub);
     for(int j=0;j<m;j++){
       if(Text(sub,j).Contains(want)) return (uint)GetMenuItemID(sub,j);
       IntPtr s2=GetSubMenu(sub,j);
       if(s2==IntPtr.Zero) continue;
       int mm=GetMenuItemCount(s2);
       for(int k=0;k<mm;k++)
         if(Text(s2,k).Contains(want)) return (uint)GetMenuItemID(s2,k);
     }
   }
   return 0;
 }
}
"@
Add-Type -TypeDefinition $code
function Shot($h,$file){
  $r=New-Object T1+RECT; [void][T1]::GetWindowRect($h,[ref]$r)
  $bm=New-Object System.Drawing.Bitmap(($r.r-$r.l),($r.b-$r.t))
  $g=[System.Drawing.Graphics]::FromImage($bm); $hdc=$g.GetHdc()
  [void][T1]::PrintWindow($h,$hdc,2)
  $g.ReleaseHdc($hdc); $g.Dispose(); $bm.Save($file); $bm.Dispose()
  "shot $file"
}
$p = Get-Process qingxinotepad | Where-Object {$_.Path -like "*t_run*"} | Select-Object -First 1
$h = $p.MainWindowHandle
[void][T1]::SetForegroundWindow($h)
$menu=[T1]::GetMenu($h)
$idMd=41027
$idMath=41026
"ids $idMd $idMath"
[void][T1]::PostMessageW($h,0x111,[IntPtr]$idMd,[IntPtr]0)
Start-Sleep 2
$pv=[T1]::FindWindowExW($h,[IntPtr]0,"QnpMdPreview",$null)
"panel=$pv vis=$([T1]::IsWindowVisible($pv))"
Shot $h "C:\work\qingxinotepad\shot_md.png"
[void][T1]::PostMessageW($h,0x111,[IntPtr]$idMath,[IntPtr]0)
Start-Sleep 2
$mw=[T1]::FindWindowW("QnpMathForm",$null)
"math=$mw vis=$([T1]::IsWindowVisible($mw))"
if($mw -ne [IntPtr]0){ Shot $mw "C:\work\qingxinotepad\shot_math.png" }
