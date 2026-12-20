using System;
using System.Text;
using System.Runtime.InteropServices;
public static class BenchWindows {
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,IntPtr lp,uint flags,uint timeout,out IntPtr value);
    public static long Counter(IntPtr hwnd,uint number){
        IntPtr value;
        if(SendMessageTimeout(hwnd,0x8000+number,IntPtr.Zero,IntPtr.Zero,2,2000,out value)==IntPtr.Zero)throw new TimeoutException();
        return value.ToInt64();
    }
    [DllImport("kernel32.dll",SetLastError=true)] static extern bool QueryProcessCycleTime(IntPtr p,out ulong value);
    public static ulong Cycles(IntPtr p){
        ulong v;
        if(!QueryProcessCycleTime(p,out v))throw new System.ComponentModel.Win32Exception();
        return v;
    }
    delegate bool Callback(IntPtr h,IntPtr l);
    [DllImport("user32")] static extern bool EnumWindows(Callback callback,IntPtr l);
    [DllImport("user32")] static extern bool EnumChildWindows(IntPtr parent,Callback callback,IntPtr l);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h,StringBuilder text,int n);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h,StringBuilder text,int n);
    [DllImport("user32")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool IsWindow(IntPtr h);
    [DllImport("user32")] public static extern bool ShowWindowAsync(IntPtr h,int cmd);
    [DllImport("user32")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32")] public static extern bool PostMessage(IntPtr h,int msg,IntPtr w,IntPtr l);
    public static string State(IntPtr h){
        if(!IsWindow(h))return "Closed";
        if(!IsWindowVisible(h))return "Hidden";
        return IsIconic(h)?"Minimized":"Open";
    }
    public static string List(int id,IntPtr parent){
        var b=new StringBuilder();
        Callback fn=delegate(IntPtr h,IntPtr l){
            int pid; GetWindowThreadProcessId(h,out pid);
            if(pid==id){
                var title=new StringBuilder(160);var name=new StringBuilder(160);
                GetWindowText(h,title,160);GetClassName(h,name,160);
                b.AppendLine(h+" "+State(h)+" "+name+" "+title);
            }
            return true;
        };
        if(parent==IntPtr.Zero)EnumWindows(fn,IntPtr.Zero);else EnumChildWindows(parent,fn,IntPtr.Zero);
        return b.ToString();
    }
}
