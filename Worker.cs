using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Globalization;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Web.Script.Serialization;

// Only display fields are sent from this helper to the widget.
static class Worker {
    [STAThread]
    static void Main(string[] args) {
        // The native widget listens only while measuring its own helpers.
        try {
            System.Threading.EventWaitHandle changed;
            if(System.Threading.EventWaitHandle.TryOpenExisting(@"Local\AiMeterHelpersStarted",
                System.Security.AccessControl.EventWaitHandleRights.Modify,out changed))
                using(changed) changed.Set();
        } catch(UnauthorizedAccessException) {} catch(IOException) {}
        if(args.Length==1 && args[0]=="--check-update") {
            using(var deadline=new System.Threading.Timer(_=>Environment.Exit(1),null,15000,-1))
            try {
                string result=Meter.CheckRelease(Path.Combine(Meter.Home,"release.txt"),DateTime.Today,Meter.LatestRelease);
                byte[] bytes=Encoding.ASCII.GetBytes(result);
                using(var output=Console.OpenStandardOutput()) output.Write(bytes,0,bytes.Length);
            } catch(Exception) { Environment.ExitCode=1; }
            return;
        }
        if(args.Length==1 && args[0]=="--alert-registration") {
            var problem=AlertHelper.UpdateInstalled();
            bool registered=Meter.Sources.Any(name=>AiLauncher.Status(name)==AiLauncher.Registration.Registered);
            using(var output=Console.OpenStandardOutput()) {
                output.WriteByte(registered?(byte)1:(byte)0);
                if(problem!=AlertHelper.Problem.None) output.WriteByte((byte)problem);
            }
            return;
        }
        if(args.Length==2 && args[0]=="--watch-tabs") {
            WatchTabs(new IntPtr(long.Parse(args[1])));
            return;
        }
        if(args.Length==1 && (args[0]=="--console-id" || args[0]=="--tab-id")) {
            string key=args[0]=="--tab-id"?TerminalTab.DirectId():TerminalTab.ConsoleId();
            using(var output=new StreamWriter(Console.OpenStandardOutput(),new UTF8Encoding(false)))
                output.WriteLine(key);
            return;
        }
        if(args.Length==2 && args[0]=="--select-tab") {
            TerminalTab.Select(args[1]);
            return;
        }
        if(args.Length==1 && (args[0]=="--codex-hook" || args[0]=="--claude-hook" ||
            args[0]=="--agy-hook" || args[0]=="--copilot-start" || args[0]=="--copilot-stop" || args[0]=="--copilot-end")) {
            RelayHook(args[0]);
            return;
        }
        if(args.Length==2 && args[0]=="--read") {
            Worker.Read(args[1]);
            return;
        }
        if(args.Length>=3 && args[0]=="--settings") {
            Settings.Run(args);
            return;
        }
        Widget.RunWidget();
    }

    [StructLayout(LayoutKind.Sequential)]
    struct CopyData {
        public IntPtr Kind;
        public int Bytes;
        public IntPtr Text;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindow(string windowClass,string title);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern IntPtr SendMessageTimeout(IntPtr window,uint message,IntPtr sender,ref CopyData data,
        uint flags,uint timeout,out UIntPtr result);

    static string StringField(Dictionary<string,object> input,string name) {
        object value;
        return input.TryGetValue(name,out value)?value as string??"":"";
    }

    static bool SendLine(IntPtr window,int kind,string line) {
        IntPtr buffer=Marshal.StringToHGlobalUni(line);
        try {
            var data=new CopyData {Kind=new IntPtr(kind),Bytes=line.Length*2,Text=buffer};
            UIntPtr result;
            return SendMessageTimeout(window,0x004A,IntPtr.Zero,ref data,0x0002,150,out result)!=IntPtr.Zero &&
                result!=UIntPtr.Zero;
        } finally {Marshal.FreeHGlobal(buffer);}
    }
    static void WatchTabs(IntPtr widget) {
        // No UI Automation calls on the widget's painting thread.
        while(true) {
            var window=TerminalTab.ForegroundTerminal();
            string id=TerminalTab.Selected(window);
            if(!SendLine(widget,0x41494D32,id)) break;
            System.Threading.Thread.Sleep(450);
        }
    }

    static void RelayHook(string mode) {
        var reply=mode=="--codex-hook"?Console.OpenStandardOutput():null;
        try {
            long stamp;
            using(var self=Process.GetCurrentProcess()) stamp=self.StartTime.ToFileTimeUtc();
            string json;
            using(var reader=new StreamReader(Console.OpenStandardInput(),Encoding.UTF8)) {
                const int limit=2*1024*1024;
                var text=new StringBuilder();
                var chunk=new char[4096];
                bool oversize=false;
                int count;
                while((count=reader.Read(chunk,0,chunk.Length))!=0) {
                    if(text.Length+count>limit) oversize=true;
                    if(!oversize) text.Append(chunk,0,count);
                }
                if(oversize) return;
                json=text.ToString();
            }
            IntPtr window=FindWindow("AiMeterNative","AI Meter Widget");
            if(window==IntPtr.Zero) return;
            string line=mode=="--codex-hook"?CodexStatusLine(json,stamp):TerminalStatusLine(mode,json,stamp);
            if(line==null) return;
            var tab=Environment.GetEnvironmentVariable("AIMETER_TAB");
            bool alert=line.StartsWith("done\t") || line.StartsWith("approval\t") ||
                line.StartsWith("input\t") || line.StartsWith("error\t");
            if(String.IsNullOrEmpty(tab) && (alert || line.StartsWith("submit\t")))
                tab=TerminalTab.DirectId();
            if(alert && !String.IsNullOrEmpty(tab) && tab.StartsWith("u") &&
                TerminalTab.Selected(TerminalTab.ForegroundTerminal())==tab)
                tab="f"+tab.Substring(1);
            if(System.Text.RegularExpressions.Regex.IsMatch(tab??"",@"\A([0-9a-f]{12}|[cuf][0-9a-f]{32})\z"))
                line+="\t"+tab;
            SendLine(window,0x41494D31,line);
        } catch(ArgumentException) {} catch(InvalidOperationException) {} catch(IOException) {}
        finally {
            if(reply!=null)
                using(var output=new StreamWriter(reply,new UTF8Encoding(false))) output.WriteLine("{}");
        }
    }

    static string TerminalStatusLine(string mode,string json,long stamp) {
        var input=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(json);
        if(input==null) return null;
        string provider,session,state;
        if(mode=="--agy-hook") {
            provider="Antigravity";
            session=StringField(input,"conversationId");
            string root=StringField(input,"rootConversationId");
            if(root!="" && root!=session) return null;
            switch(StringField(input,"hookEventName")) {
            case "PreInvocation": state="submit";break;
            case "Stop":
                string reason=StringField(input,"terminationReason");
                if(reason=="USER_CANCELED") state="interrupt";
                else if(reason=="ERROR" || reason.StartsWith("MAX_",StringComparison.Ordinal)) state="error";
                else {
                    object idle;
                    if(input.TryGetValue("fullyIdle",out idle) && !Object.Equals(idle,true)) return null;
                    state="done";
                }
                break;
            default: return null;
            }
        } else if(mode=="--claude-hook") {
            provider="Claude";
            session=StringField(input,"session_id");
            if(StringField(input,"agent_id")!="") return null;
            switch(StringField(input,"hook_event_name")) {
            case "UserPromptSubmit": state="submit";break;
            case "Stop": state="done";break;
            case "StopFailure": state="error";break;
            case "SessionEnd": state="end";break;
            default: return null;
            }
        } else {
            provider="Copilot";
            session=StringField(input,"sessionId");
            switch(mode) {
            case "--copilot-start": state="submit";break;
            case "--copilot-stop": state="done";break;
            case "--copilot-end": state="end";break;
            default: return null;
            }
        }
        return StatusLine(input,state,session,"",stamp,provider);
    }

    static string CodexStatusLine(string json,long stamp) {
        var input=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(json);
        if(input==null || StringField(input,"agent_id")!="") return null;
        string state;
        switch(StringField(input,"hook_event_name")) {
        case "UserPromptSubmit": state="submit";break;
        case "PreModelRequest": state="work";break;
        case "PermissionRequest": state="approval";break;
        case "PreToolUse":
        case "PostToolUse":
            if(StringField(input,"tool_name")!="request_user_input") return null;
            state=StringField(input,"hook_event_name")=="PreToolUse"?"input":"work";
            break;
        case "PostModelRequest":
            if(StringField(input,"status")!="failed") return null;
            state="error";break;
        case "Stop":
            if(String.IsNullOrWhiteSpace(StringField(input,"last_assistant_message"))) return null;
            state="done";break;
        case "Interrupt": state="interrupt";break;
        case "SessionEnd": state="end";break;
        default: return null;
        }
        string session=StringField(input,"session_id"),turn=StringField(input,"turn_id");
        return StatusLine(input,state,session,turn,stamp,"Codex");
    }

    static string StatusLine(Dictionary<string,object> input,string state,string session,string turn,long stamp,string provider) {
        if(session.Length==0 || session.Length>128 || turn.Length>128) return null;
        if(provider!="Codex") session=provider+":"+session;
        string cwd=StringField(input,"cwd").TrimEnd('\\','/');
        string project=cwd.Substring(cwd.LastIndexOfAny(new[]{'\\','/'})+1);
        project=new string(project.Take(80).Select(c=>Char.IsControl(c)?' ':c).ToArray());
        if(String.IsNullOrWhiteSpace(project)) project=provider;
        return String.Join("\t",state,session,turn,project,stamp.ToString(CultureInfo.InvariantCulture));
    }

    static string Field(string s) {
        return (s??"").Replace('\t',' ').Replace('\r',' ').Replace('\n',' ');
    }
    public static void Read(string source) {
        if(source!="--agy-json" && source!="snapshot" && !Meter.Sources.Contains(source)) return;
        using(var output=new StreamWriter(Console.OpenStandardOutput(),new UTF8Encoding(false))) {
            try {
                DateTime time=DateTime.Now;
                var rows=source=="--agy-json"
                    ? Meter.Decode("Antigravity",new StreamReader(Console.OpenStandardInput(),Encoding.UTF8).ReadToEnd())
                    : Meter.Read(source,out time);
                output.WriteLine("time\t"+new DateTimeOffset(time).ToUnixTimeSeconds()+"\t"+time.Millisecond);
                foreach(var row in rows.OrderBy(m=>m.Label=="5시간"?0:1).GroupBy(m=>m.Group).SelectMany(g=>g)) {
                    output.WriteLine(String.Join("\t","row",Field(row.Group),Field(row.Label),
                        row.Remaining.HasValue?row.Remaining.Value.ToString("R",CultureInfo.InvariantCulture):"-",
                        row.Reset.HasValue?row.Reset.Value.ToUnixTimeSeconds().ToString():"0",
                        row.Snapshot?"1":"0",Field(row.Amount)));
                }
            } catch(InvalidDataException ex) {output.WriteLine("error\t"+Field(ex.Message));}
            catch(System.Net.WebException) {output.WriteLine("error\tAPI 키·네트워크 확인");}
            catch(Exception) {output.WriteLine("error\t조회 실패 · 설치 및 응답 형식 확인");}
        }
    }
}
