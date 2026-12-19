Add-Type -AssemblyName System.Drawing
$code = @"
using System;using System.Text;using System.Runtime.InteropServices;using System.Drawing;using System.Drawing.Imaging;
public class Cap8 {
  public delegate bool Proc(IntPtr h,IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(Proc p,IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr h,Proc p,IntPtr l);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h,StringBuilder s,int n);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h,StringBuilder s,int n);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern bool SetWindowText(IntPtr h,string s);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint cmd);
  public struct RECT { public int L, T, R, B; }
  public static IntPtr MainW() { IntPtr f=IntPtr.Zero; EnumWindows((h,l)=>{var c=new StringBuilder(128);GetClassName(h,c,128);if(c.ToString()=="NotepadClass"){f=h;return false;}return true;},IntPtr.Zero);return f; }
  public static IntPtr FindDlg(IntPtr skip) { IntPtr f=IntPtr.Zero; EnumWindows((h,l)=>{var c=new StringBuilder(128);GetClassName(h,c,128);if(c.ToString()=="#32770" && h!=skip){f=h;return false;}return true;},IntPtr.Zero);return f; }
  public static IntPtr FindEdit(IntPtr dlg) { IntPtr f=IntPtr.Zero; EnumChildWindows(dlg,(h,l)=>{var c=new StringBuilder(128);GetClassName(h,c,128);string n=c.ToString().ToLower();if(n.Contains("edit")||n=="comboboxex32"||n=="combobox"){f=h;return false;}return true;},IntPtr.Zero);return f; }
  public static void Shot(IntPtr h, string path) { RECT r; GetWindowRect(h, out r); Bitmap bmp = new Bitmap(r.R-r.L, r.B-r.T); using (Graphics g=Graphics.FromImage(bmp)){IntPtr dc=g.GetHdc();PrintWindow(h,dc,2);g.ReleaseHdc(dc);} bmp.Save(path, ImageFormat.Png); }
}
"@
Add-Type -TypeDefinition $code -ReferencedAssemblies System.Drawing
$m=[Cap8]::MainW()
if ($m -eq [IntPtr]::Zero) { "NO WINDOW"; exit }
[void][Cap8]::PostMessage($m,0x0111,[IntPtr]40130,[IntPtr]::Zero)
Start-Sleep -Milliseconds 1500
$dlg=[Cap8]::FindDlg($m)
if ($dlg -eq [IntPtr]::Zero) { "NO DIALOG"; exit }
$ed=[Cap8]::FindEdit($dlg)
if ($ed -eq [IntPtr]::Zero) { "NO EDIT"; exit }
[void][Cap8]::SetWindowText($ed,"G:\text\tpltest3\vsslnx")
Start-Sleep -Milliseconds 300
[void][Cap8]::PostMessage($dlg,0x0111,[IntPtr]1,[IntPtr]::Zero)
Start-Sleep -Seconds 2
[Cap8]::Shot($m,"C:\work\qingxinotepad\shot_dev2.png")
"ok"

