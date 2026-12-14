using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;
using Map = System.Collections.Generic.Dictionary<string,object>;

static class CodexLauncher {
    const string InputMatcher="^request_user_input$";
    static readonly string[] Events={"UserPromptSubmit","PreModelRequest","PermissionRequest","PostModelRequest",
        "Stop","Interrupt","SessionEnd","PreToolUse","PostToolUse"};
    static readonly string Helper=typeof(CodexLauncher).Assembly.Location;
    internal static string Quote(string text) {return "'"+text.Replace("'","''")+"'";}
    static readonly string Command="$ProgressPreference = 'SilentlyContinue'; [Console]::InputEncoding = [Text.UTF8Encoding]::new($false); "+
        "$OutputEncoding = [Console]::InputEncoding; [Console]::In.ReadToEnd() | & "+Quote(Helper)+" --codex-hook | Write-Output";

    static string HookPath() {
        string home=Environment.GetEnvironmentVariable("CODEX_HOME");
        if(String.IsNullOrWhiteSpace(home)) home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),".codex");
        if(!Path.IsPathRooted(home)) throw new InvalidDataException("CODEX_HOME에 절대 경로가 필요합니다.");
        return Path.Combine(Path.GetFullPath(home),"hooks.json");
    }

    // Show local registration without starting an app-server when settings open.
    internal static bool Registered() {
        string path=HookPath();
        if(!File.Exists(path)) return false;
        var root=new JavaScriptSerializer().Deserialize<Map>(File.ReadAllText(path,Encoding.UTF8));
        object value;
        if(!root.TryGetValue("hooks",out value) || !(value is Map)) return false;
        var hooks=(Map)value;
        foreach(string name in Events) {
            if(!hooks.TryGetValue(name,out value) || !(value is IEnumerable)) return false;
            bool found=false;
            foreach(var group in ((IEnumerable)value).OfType<Map>()) {
                object entries;
                if(!group.TryGetValue("hooks",out entries) || !(entries is IEnumerable)) continue;
                foreach(var entry in ((IEnumerable)entries).OfType<Map>()) {
                    object command;
                    if(entry.TryGetValue("command",out command) && String.Equals(command,Command)) found=true;
                }
            }
            if(!found) return false;
        }
        return true;
    }

    static Map PendingTrust(string path,out HashSet<string> missing) {
        var result=Meter.CodexSettings("hooks/list",new {cwds=new[]{Meter.Home}});
        var entry=((IEnumerable)result["data"]).Cast<Map>().Single();
        if(((IEnumerable)entry["errors"]).Cast<object>().Any())
            throw new InvalidDataException("Codex에서 훅 설정을 읽지 못했습니다. 기존 설정을 확인하세요.");
        missing=new HashSet<string>(Events,StringComparer.OrdinalIgnoreCase);
        var pending=new Map();
        foreach(Map hook in (IEnumerable)entry["hooks"]) {
            object command;
            if(!hook.TryGetValue("command",out command) || !String.Equals(command,Command)) continue;
            string name=(string)hook["eventName"];
            if(!String.Equals(path,(string)hook["sourcePath"],StringComparison.OrdinalIgnoreCase) ||
               (string)hook["source"]!="user" || !missing.Remove(name) || !(bool)hook["enabled"] ||
               (bool)hook["async"]!=(name!="sessionEnd") || Convert.ToInt32(hook["timeoutSec"])!=3 ||
               (string)hook["matcher"]!=(name.EndsWith("ToolUse")?InputMatcher:null))
                throw new InvalidDataException("기존 AI Meter 훅의 위치나 설정이 다릅니다. Codex에서 해당 항목을 확인하세요.");
            if((string)hook["trustStatus"]!="trusted")
                pending.Add((string)hook["key"],new {trusted_hash=(string)hook["currentHash"]});
        }
        return pending;
    }

    static void AddHooks(string path,HashSet<string> missing) {
        var json=new JavaScriptSerializer();
        var utf8=new UTF8Encoding(false,true);
        byte[] before=File.Exists(path)?File.ReadAllBytes(path):null;
        var root=before==null?new Map():json.Deserialize<Map>(utf8.GetString(before).TrimStart('\uFEFF'));
        if(root==null) throw new InvalidDataException("hooks.json 형식을 확인하세요.");
        if(!root.ContainsKey("hooks")) root["hooks"]=new Map();
        var hooks=(Map)root["hooks"];
        foreach(string name in missing) {
            var groups=hooks.ContainsKey(name)?((IEnumerable)hooks[name]).Cast<Map>().ToList():new List<Map>();
            var group=new Map {{"hooks",new[]{new {type="command",command=Command,timeout=3,async=name!="SessionEnd"}}}};
            if(name.EndsWith("ToolUse")) group["matcher"]=InputMatcher;
            groups.Add(group);
            hooks[name]=groups;
        }
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.WriteAllText(temp,json.Serialize(root),utf8);
            if(before==null) File.Move(temp,path);
            else {
                if(!File.ReadAllBytes(path).SequenceEqual(before))
                    throw new IOException("설정이 변경됐습니다. 다시 시도하세요.");
                File.Replace(temp,path,temp+".bak");
            }
        } finally {if(File.Exists(temp)) File.Delete(temp);}
    }

    internal static bool Connect(Func<string,bool> approve) {
        string path=HookPath();
        HashSet<string> missing;
        var pending=PendingTrust(path,out missing);
        if(missing.Count==0 && pending.Count==0) return true;
        string message="이 PC에서 내 Codex 작업 알림을 연결할까요?\n\n"+
            "모든 로컬 프로젝트에 아래 9개 이벤트를 등록하고 이 명령을 신뢰합니다. "+
            "도우미가 질문·답변 등이 담긴 이벤트를 받아 상태, 폴더명, 식별자와 시각만 위젯에 전달합니다. "+
            "대화는 저장하거나 외부로 보내지 않습니다.\n\n"+
            String.Join(", ",Events)+"\n도구 이벤트는 선택형 질문에만 적용됩니다.\n\n"+Command+
            "\n\n설정 위치\n"+path+"\n"+Path.Combine(Path.GetDirectoryName(path),"config.toml");
        if(!approve(message)) return false;
        using(var guard=new System.Threading.Mutex(false,@"Local\AiMeterCodexSetup")) {
            try {
                if(!guard.WaitOne(0)) throw new IOException("다른 창에서 연결 중입니다. 잠시 후 다시 시도하세요.");
            } catch(System.Threading.AbandonedMutexException) {}
            try {
                pending=PendingTrust(path,out missing);
                if(missing.Count!=0) {
                    AddHooks(path,missing);
                    pending=PendingTrust(path,out missing);
                }
                if(missing.Count!=0) throw new InvalidDataException("Codex에서 등록한 훅을 찾지 못했습니다.");
                if(pending.Count!=0) {
                    var edit=new {keyPath="hooks.state",mergeStrategy="upsert",value=pending};
                    Meter.CodexSettings("config/batchWrite",new {edits=new[]{edit}});
                    if(PendingTrust(path,out missing).Count!=0 || missing.Count!=0)
                        throw new InvalidDataException("Codex에서 신뢰 상태를 확인하지 못했습니다.");
                }
                return true;
            } finally {guard.ReleaseMutex();}
        }
    }

}

static class AiLauncher {
    static readonly string Helper=typeof(AiLauncher).Assembly.Location;
    static readonly JavaScriptSerializer Json=new JavaScriptSerializer();
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
    static readonly string[] Names={"Codex","Claude Code","Antigravity","GitHub Copilot"};
    static readonly string[] Programs={"codex","claude","agy","copilot"};
    static string HookCommand(string flag) {
        return "$ProgressPreference = 'SilentlyContinue'; [Console]::InputEncoding = [Text.UTF8Encoding]::new($false); "+
            "$OutputEncoding = [Console]::InputEncoding; [Console]::In.ReadToEnd() | & "+CodexLauncher.Quote(Helper)+" "+flag+" | Out-Null";
    }
    static string Encoded(string command) {
        return Convert.ToBase64String(Encoding.Unicode.GetBytes(command));
    }
    static Map ClaudeHooks() {
        var hooks=new Map();
        foreach(string name in new[]{"UserPromptSubmit","Stop","StopFailure","SessionEnd"}) {
            var command=new {type="command",shell="powershell",command=HookCommand("--claude-hook"),timeout=4};
            hooks[name]=new[]{new {hooks=new[]{command}}};
        }
        return hooks;
    }
    static object[] CopilotEvent(string flag) {
        return new object[]{new {type="command",exec=Helper,args=new[]{flag},timeoutSec=4}};
    }
    static void Save(string path,string text,string original) {
        if(text==original) return;
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.WriteAllText(temp,text,Utf8);
            if(original==null) File.Move(temp,path);
            else {
                if(File.ReadAllText(path,Utf8)!=original) throw new IOException("설정이 변경되었습니다. 다시 시도하세요.");
                File.Replace(temp,path,null);
            }
        } finally {if(File.Exists(temp)) File.Delete(temp);}
    }
    static bool InstallHooks(string provider,string path,Func<string,bool> approve) {
        string original=File.Exists(path)?File.ReadAllText(path,Utf8):null;
        string updated;
        if(provider=="Claude Code") {
            var root=original==null?new Map():Json.Deserialize<Map>(original);
            if(root==null) throw new InvalidDataException("Claude Code 설정 파일을 확인하세요.");
            if(!root.ContainsKey("hooks")) root["hooks"]=new Map();
            var hooks=(Map)root["hooks"];
            bool changed=false;
            foreach(var entry in ClaudeHooks()) {
                var groups=hooks.ContainsKey(entry.Key)?((IEnumerable)hooks[entry.Key]).Cast<Map>().ToList():new List<Map>();
                var group=Json.Deserialize<Map[]>(Json.Serialize(entry.Value))[0];
                if(groups.Any(g=>Json.Serialize(g)==Json.Serialize(group))) continue;
                groups.Add(group);
                hooks[entry.Key]=groups;
                changed=true;
            }
            if(!changed) return true;
            updated=Json.Serialize(root);
        } else if(provider=="Antigravity") {
            const string key="ai-meter-widget";
            var handler=new[]{new {type="command",command="powershell.exe -NoProfile -NonInteractive -EncodedCommand "+
                Encoded(HookCommand("--agy-hook")),timeout=4}};
            var definition=new {PreInvocation=handler,Stop=handler};
            var existing=original==null?new Map():Json.Deserialize<Map>(original);
            if(existing==null) throw new InvalidDataException("Antigravity 훅 파일을 확인하세요.");
            if(existing.ContainsKey(key)) {
                if(Json.Serialize(existing[key])==Json.Serialize(definition)) return true;
                throw new InvalidDataException("기존 ai-meter-widget 항목이 다릅니다. "+path);
            }
            string entry=Json.Serialize(key)+":"+Json.Serialize(definition);
            updated=original==null?"{"+entry+"}":original.Insert(original.IndexOf('{')+1,entry+(existing.Count==0?"":","));
            Json.Deserialize<Map>(updated);
        } else {
            updated=Json.Serialize(new {version=1,hooks=new {userPromptSubmitted=CopilotEvent("--copilot-start"),
                agentStop=CopilotEvent("--copilot-stop"),sessionEnd=CopilotEvent("--copilot-end")}});
            if(original==updated) return true;
            if(original!=null) throw new InvalidDataException("기존 AI Meter 훅 파일이 다릅니다. "+path);
        }
        if(!approve(provider+" 작업 알림을 연결할까요?\n\n개인 설정에 작업 상태를 전달하는 훅을 추가합니다. "+
            "다른 프로젝트에도 적용됩니다. "+(provider=="Antigravity"?"Antigravity 앱과 IDE도 이 설정을 공유합니다. ":"")+
            "도우미는 대화 내용을 저장하지 않고 상태와 식별 정보만 위젯으로 보냅니다.\n\n"+
            Helper+"\n"+path)) return false;
        if(provider=="Claude Code" && original!=null) File.Copy(path,path+".ai-meter-"+Guid.NewGuid().ToString("N")+".bak");
        Save(path,updated,original);
        return true;
    }
    static string ClaudePath() {
        var home=Environment.GetEnvironmentVariable("CLAUDE_CONFIG_DIR");
        if(String.IsNullOrWhiteSpace(home)) home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),".claude");
        if(!Path.IsPathRooted(home)) throw new InvalidDataException("CLAUDE_CONFIG_DIR에 절대 경로가 필요합니다.");
        return Path.Combine(home,"settings.json");
    }
    static bool Connect(int selected,Func<string,bool> approve) {
        string home=Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        switch(Programs[selected]) {
        case "codex":return CodexLauncher.Connect(approve);
        case "claude":return InstallHooks(Names[selected],ClaudePath(),approve);
        case "agy":return InstallHooks(Names[selected],Path.Combine(home,@".gemini\config\hooks.json"),approve);
        case "copilot":
            string copilot=Environment.GetEnvironmentVariable("COPILOT_HOME");
            if(String.IsNullOrWhiteSpace(copilot)) copilot=Path.Combine(home,".copilot");
            if(!Path.IsPathRooted(copilot)) throw new InvalidDataException("COPILOT_HOME에 절대 경로가 필요합니다.");
            return InstallHooks(Names[selected],Path.Combine(copilot,"hooks","ai-meter-widget.json"),approve);
        }
        return false;
    }
    internal enum Registration {Unsupported, MissingCli, Available, Registered, Check}
    internal static Registration Status(string name) {
        int index=Array.IndexOf(Names,name);
        if(index<0) return Registration.Unsupported;
        try {
            try {Meter.Locate(Programs[index]);}
            catch(InvalidDataException) {return Registration.MissingCli;}
            bool registered=Programs[index]=="codex"?CodexLauncher.Registered():Connect(index,delegate {return false;});
            return registered?Registration.Registered:Registration.Available;
        } catch(Exception) {return Registration.Check;}
    }
    internal static bool Supports(string name) {return Array.IndexOf(Names,name)>=0;}

    // A first pass can only inspect. A second pass accepts only the reviewed change.
    internal sealed class Request {
        internal readonly string Name;
        internal string Details,Error;
        internal Request(string name) {Name=name;}
        internal void Run(bool apply) {
            try {
                int index=Array.IndexOf(Names,Name);
                if(index<0) throw new InvalidDataException("작업 알림을 지원하지 않습니다.");
                try {Meter.Locate(Programs[index]);}
                catch(InvalidDataException) {Error=Name+" CLI 설치와 실행 경로를 확인하세요.";return;}
                bool ok=Connect(index,delegate(string message) {
                    if(!apply) {Details=message;return false;}
                    return Details!=null && Details==message;
                });
                if(apply && !ok) Error="검토한 설정이 바뀌었습니다. 다시 연결하세요.";
                if(ok) Details=null;
            } catch(Exception ex) {
                Error=ex is InvalidDataException || ex is IOException ? ex.Message :
                    "CLI 버전과 개인 설정 파일의 형식 및 쓰기 권한을 확인하세요.";
            }
        }
    }
}
