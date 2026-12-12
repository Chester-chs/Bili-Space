# 拍测试窗口真正显示出来的画面（只拍这一个窗口，不碰桌面），报告黑色占比。
# 网页自己的截图（CDP）不经过窗口合成，整窗全黑时它照样正常；凡是动窗口、合成、启动参数的改动都要用这个验证。
# 用法：先用 Bili-Space.exe --test --release-args 启动，再 powershell -File scripts/window_shot.ps1 out.png
param([string]$out)
Add-Type -ReferencedAssemblies System.Drawing @'
using System;using System.Drawing;using System.Runtime.InteropServices;
public class C{[DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern IntPtr FindWindow(string c,string t);[DllImport("user32.dll")]static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f);[DllImport("user32.dll")]static extern bool GetWindowRect(IntPtr h,out R r);[DllImport("user32.dll")]static extern bool SetProcessDPIAware();public struct R{public int l,t,r,b;}
public static string Shot(string o){SetProcessDPIAware();var h=FindWindow("BetterBiliSpace","Bili-Space [test]");if(h==IntPtr.Zero)return "no window";R r;GetWindowRect(h,out r);using(var b=new Bitmap(r.r-r.l,r.b-r.t)){using(var g=Graphics.FromImage(b)){var d=g.GetHdc();PrintWindow(h,d,2);g.ReleaseHdc(d);}
int n=0,dark=0;var seen=new System.Collections.Generic.HashSet<int>();for(int y=130;y<b.Height-20;y+=9)for(int x=20;x<b.Width-20;x+=9){var c=b.GetPixel(x,y);n++;if(c.R<30&&c.G<30&&c.B<30)dark++;seen.Add((c.R>>4<<8)|(c.G>>4<<4)|(c.B>>4));}b.Save(o);return "dark "+(dark*100/n)+"% colours "+seen.Count;}}}
'@
[C]::Shot($out)
