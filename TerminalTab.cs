using System;
using System.Runtime.InteropServices;
using System.Windows.Automation;
using System.Text;
using System.Diagnostics;
using System.Threading;

static class TerminalTab {
    [DllImport("kernel32.dll")] static extern bool AttachConsole(uint pid);
    [DllImport("kernel32.dll")] static extern bool FreeConsole();
    [DllImport("kernel32.dll")] static extern IntPtr GetConsoleWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd,System.Text.StringBuilder name,int limit);

    // A pseudoconsole has no visible console window. Never infer a tab from its host.
    internal static string ConsoleId() {
        bool attached=GetConsoleWindow()==IntPtr.Zero && AttachConsole(uint.MaxValue);
        try {
            var hwnd=GetConsoleWindow();
            var name=new System.Text.StringBuilder(64);
            uint pid;
            if(!IsWindowVisible(hwnd) || GetClassName(hwnd,name,64)==0 || name.ToString()!="ConsoleWindowClass" ||
                GetWindowThreadProcessId(hwnd,out pid)==0) return "";
            using(var host=System.Diagnostics.Process.GetProcessById((int)pid))
                return "c"+unchecked((uint)hwnd.ToInt64()).ToString("x8")+pid.ToString("x8")+host.StartTime.ToFileTimeUtc().ToString("x16");
        } catch(ArgumentException) {} catch(InvalidOperationException) {} catch(System.ComponentModel.Win32Exception) {}
        finally {if(attached) FreeConsole();}
        return "";
    }
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr window,int command);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern uint GetConsoleTitle(StringBuilder title,uint count);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern bool SetConsoleTitle(string title);
    [DllImport("kernel32.dll")] static extern IntPtr CreateToolhelp32Snapshot(uint flags,uint pid);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern bool Process32First(IntPtr snapshot,ref Entry entry);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern bool Process32Next(IntPtr snapshot,ref Entry entry);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct Entry {
        public uint size,usage,pid;
        public UIntPtr heap;
        public uint module,threads,parent,priority,flags;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string name;
    }
    static readonly Condition TabType=new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TabItem);
    static AutomationElementCollection Windows() {
        return AutomationElement.RootElement.FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ClassNameProperty,"CASCADIA_HOSTING_WINDOW_CLASS"));
    }
    static string Identity(AutomationElement tab) {
        var values=tab.GetRuntimeId();
        if(values==null || values.Length==0) return "";
        using(var hash=System.Security.Cryptography.SHA256.Create()) {
            var digest=hash.ComputeHash(Encoding.ASCII.GetBytes(String.Join(",",values)));
            return "u"+BitConverter.ToString(digest,0,16).Replace("-","").ToLowerInvariant();
        }
    }
    internal static IntPtr ForegroundTerminal() {
        var window=GetForegroundWindow();
        var name=new StringBuilder(64);
        return GetClassName(window,name,64)>0 && name.ToString()=="CASCADIA_HOSTING_WINDOW_CLASS" &&
            !IsIconic(window)?window:IntPtr.Zero;
    }
    internal static string Selected(IntPtr window) {
        if(window==IntPtr.Zero) return "";
        try {
            string found="";
            foreach(AutomationElement tab in AutomationElement.FromHandle(window).FindAll(TreeScope.Descendants,TabType)) {
                object selection;
                if(!tab.TryGetCurrentPattern(SelectionItemPattern.Pattern,out selection) ||
                    !((SelectionItemPattern)selection).Current.IsSelected) continue;
                if(found!="") return "";
                found=Identity(tab);
            }
            return ForegroundTerminal()==window?found:"";
        } catch(ElementNotAvailableException) {} catch(InvalidOperationException) {} catch(COMException) {} catch(ArgumentException) {}
        return "";
    }
    // Hook processes can run without a console. Only follow this process's own parent chain.
    static bool AttachAncestor() {
        var snapshot=CreateToolhelp32Snapshot(2,0);
        if(snapshot==new IntPtr(-1)) return false;
        var parents=new System.Collections.Generic.Dictionary<uint,uint>();
        try {
            var e=new Entry {size=(uint)Marshal.SizeOf(typeof(Entry))};
            if(Process32First(snapshot,ref e)) do {parents[e.pid]=e.parent;} while(Process32Next(snapshot,ref e));
        } finally {CloseHandle(snapshot);}
        using(var self=Process.GetCurrentProcess()) {
            uint id=(uint)self.Id;
            DateTime born=self.StartTime;
            for(int i=0;i<8 && parents.TryGetValue(id,out id) && id!=0;i++) {
                using(var parent=Process.GetProcessById((int)id)) {
                    if(parent.StartTime>born || parent.SessionId!=self.SessionId) break;
                    born=parent.StartTime;
                    if(AttachConsole(id)) {
                        // A detached hook shell may have its own hidden console.
                        var hwnd=GetConsoleWindow();
                        var name=new StringBuilder(64);
                        if(IsWindowVisible(hwnd) || (GetClassName(hwnd,name,64)>0 && name.ToString()=="PseudoConsoleWindow"))
                            return true;
                        FreeConsole();
                    }
                    if(parent.ProcessName.Equals("WindowsTerminal",StringComparison.OrdinalIgnoreCase)) break;
                }
            }
        }
        return false;
    }
    internal static string DirectId() {
        bool attached=false;
        try {
            if(GetConsoleWindow()==IntPtr.Zero) attached=AttachAncestor();
            var window=GetConsoleWindow();
            if(window==IntPtr.Zero) return "";
            var console=ConsoleId();
            if(console!="") return console;
            Guid session;
            if(!Guid.TryParse(Environment.GetEnvironmentVariable("WT_SESSION"),out session)) return "";
            // Use a temporary title only to locate the tab. Runtime IDs survive title changes.
            using(var guard=new Mutex(false,@"Local\AiMeterTab-"+session.ToString("N"))) {
                try {if(!guard.WaitOne(200)) return "";} catch(AbandonedMutexException) {}
                try {
                    var title=new StringBuilder(32768);
                    GetConsoleTitle(title,32768);
                    string original=title.ToString(),tag="AI Meter "+Guid.NewGuid().ToString("N").Substring(0,12);
                    var match=new AndCondition(TabType,new PropertyCondition(AutomationElement.NameProperty,tag));
                    if(!SetConsoleTitle(tag)) return "";
                    try {
                        for(int i=0;i<4;i++) {
                            Thread.Sleep(35);
                            foreach(AutomationElement host in Windows()) {
                                var tab=host.FindFirst(TreeScope.Descendants,match);
                                if(tab!=null) return Identity(tab);
                            }
                        }
                    } finally {
                        GetConsoleTitle(title,32768);
                        if(title.ToString()==tag) SetConsoleTitle(original);
                    }
                } finally {guard.ReleaseMutex();}
            }
        } catch(ElementNotAvailableException) {} catch(InvalidOperationException) {} catch(COMException) {}
          catch(ArgumentException) {} catch(System.ComponentModel.Win32Exception) {}
        finally {if(attached) FreeConsole();}
        return "";
    }

    // Run UI Automation outside the widget's message loop.
    public static void Select(string id) {
        bool direct=System.Text.RegularExpressions.Regex.IsMatch(id,@"\Au[0-9a-f]{32}\z");
        if(!direct && !System.Text.RegularExpressions.Regex.IsMatch(id,@"\A(Codex|Claude|Antigravity|Copilot)-[0-9a-f]{12}\z")) return;
        try {
            var windows=Windows();
            var target=new AndCondition(
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TabItem),
                new PropertyCondition(AutomationElement.NameProperty,id));
            AutomationElement tab=null;
            IntPtr handle=IntPtr.Zero;
            foreach(AutomationElement window in windows) {
                foreach(AutomationElement candidate in window.FindAll(TreeScope.Descendants,direct?TabType:target)) {
                    if(direct && Identity(candidate)!=id) continue;
                    if(tab!=null) return;
                    tab=candidate;
                    handle=new IntPtr(window.Current.NativeWindowHandle);
                }
            }
            if(tab==null && !direct) {
                // Only a WezTerm window whose active pane already has the matching title is safe to raise.
                foreach(var process in System.Diagnostics.Process.GetProcessesByName("wezterm-gui")) {
                    using(process) {
                        if(process.MainWindowTitle!=id) continue;
                        if(handle!=IntPtr.Zero) return;
                        handle=process.MainWindowHandle;
                    }
                }
            }
            if(handle==IntPtr.Zero) return;
            if(IsIconic(handle)) ShowWindowAsync(handle,9);
            if(tab!=null) ((SelectionItemPattern)tab.GetCurrentPattern(SelectionItemPattern.Pattern)).Select();
            SetForegroundWindow(handle);
        } catch(ElementNotAvailableException) {
            // The tab or window was closed while the menu was open.
        } catch(InvalidOperationException) {} catch(COMException) {} catch(System.ComponentModel.Win32Exception) {}
    }
}
