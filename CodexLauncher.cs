using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Map = System.Collections.Generic.Dictionary<string,object>;

static class CodexLauncher {
    const string Title="AI Meter · Codex 작업 알림";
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
    const string Title="AI 터미널 열기";
    static readonly string Helper=typeof(AiLauncher).Assembly.Location;
    static readonly JavaScriptSerializer Json=new JavaScriptSerializer();
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
    static readonly string[] Names={"Codex","Claude Code","Antigravity","GitHub Copilot"};
    static readonly string[] Programs={"codex","claude","agy","copilot"};
    static readonly string[] Prefixes={"Codex","Claude","Antigravity","Copilot"};

    const string WindowsTerminal="Windows Terminal";
    const string PowerShell="Windows PowerShell (독립 창)";
    const string CommandPrompt="명령 프롬프트 (CMD 독립 창)";
    const string WezTerm="WezTerm (위젯 전용 창)";
    static string TerminalPath(string kind) {
        if(kind==WindowsTerminal)
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),@"Microsoft\WindowsApps\wt.exe");
        if(kind==WezTerm) {
            try {return Meter.Locate("wezterm");}
            catch(InvalidDataException) {return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),@"WezTerm\wezterm.exe");}
        }
        return Path.Combine(Environment.SystemDirectory,"conhost.exe");
    }
    const string ConnectTitle="AI 작업 알림 연결";
    static int Choose(out string kind,bool connect=false) {
        using(var dialog=new Form {Text=connect?ConnectTitle:Title,StartPosition=FormStartPosition.CenterScreen,TopMost=true,
            FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false,
            AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,Padding=new Padding(12)}) {
            var panel=new FlowLayoutPanel {AutoSize=true,FlowDirection=FlowDirection.TopDown,WrapContents=false};
            var hosts=new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList,Width=260};
            if(connect) {
                panel.Controls.Add(new Label {AutoSize=true,Margin=new Padding(3,3,3,9),
                    Text="한 번 연결하면 평소처럼 AI를 실행해도\n작업 알림을 받을 수 있습니다.\nWindows Terminal 탭을 구분할 때\n제목이 잠시 바뀔 수 있습니다."});
            } else {
                panel.Controls.Add(new Label {Text="실행 환경",AutoSize=true});
                foreach(var host in new[]{WindowsTerminal,PowerShell,CommandPrompt,WezTerm})
                    if(File.Exists(TerminalPath(host))) hosts.Items.Add(host);
                if(hosts.Items.Count==0) throw new FileNotFoundException("지원되는 터미널을 찾지 못했습니다.");
                panel.Controls.Add(hosts);
                var hint=new Label {AutoSize=true,Margin=new Padding(3,3,3,9)};
                hosts.SelectedIndexChanged+=delegate {
                    string value=(string)hosts.SelectedItem;
                    hint.Text=value==WezTerm?"전용 설정으로 새 창을 엽니다.\n해당 탭으로 돌아오면 미확인 표시가 사라집니다.":
                        value==WindowsTerminal?"위젯에서 연 탭으로 돌아오면\n미확인 표시가 사라집니다.":
                        "작업마다 독립 창을 엽니다.\n해당 창으로 돌아오면 미확인 표시가 사라집니다.";
                };
                hosts.SelectedIndex=0;
                panel.Controls.Add(hint);
            }
            panel.Controls.Add(new Label {
                AutoSize=true,Margin=new Padding(3,3,3,9),
                Text="IDE 창으로 전환해도 표시는 남습니다."
            });
            int selected=-1;
            for(int i=0;i<Names.Length;i++) {
                int index=i;
                var button=new Button {Text=Names[i],Width=260,Height=38,UseVisualStyleBackColor=true};
                try {Meter.Locate(Programs[i]);}
                catch(InvalidDataException) {button.Enabled=false;button.Text+="   ·   CLI 설치 필요";}
                button.Click+=delegate {selected=index;dialog.Close();};
                panel.Controls.Add(button);
            }
            dialog.Controls.Add(panel);
            dialog.ShowDialog();
            kind=connect?null:(string)hosts.SelectedItem;
            if(connect) hosts.Dispose();
            return selected;
        }
    }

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
    static string ClaudeSettings() {
        var hooks=ClaudeHooks();
        if(InstallHooks("Claude Code",ClaudePath(),delegate {return false;})) return "";
        string path=Path.Combine(Meter.Home,"claude-terminal.json");
        Directory.CreateDirectory(Meter.Home);
        Save(path,Json.Serialize(new {hooks}),File.Exists(path)?File.ReadAllText(path,Utf8):null);
        return path;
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
    static bool Approve(string message) {
        return MessageBox.Show(message,Title,MessageBoxButtons.YesNo,MessageBoxIcon.Question,
            MessageBoxDefaultButton.Button2)==DialogResult.Yes;
    }
    static string WezConfig() {
        string path=Path.Combine(Meter.Home,"terminal.lua");
        Directory.CreateDirectory(Meter.Home);
        const string config=@"local wezterm = require 'wezterm'
wezterm.on('format-window-title', function(tab, pane)
  return pane.user_vars.AIMETER or pane.title
end)
return {}
";
        Save(path,config,File.Exists(path)?File.ReadAllText(path,Utf8):null);
        return path;
    }
    static void StartTab(string kind,string program,string folder,string prefix,string settings) {
        string options=prefix=="Codex"?" --no-daemon":"";
        if(prefix=="Claude" && settings!="" && kind!=CommandPrompt) options=" --settings "+CodexLauncher.Quote(settings);
        string tab=Guid.NewGuid().ToString("N").Substring(0,12);
        string title=prefix+"-"+tab;
        string launch="$env:AIMETER_TAB = "+CodexLauncher.Quote(tab)+"\r\n";
        string args="";
        if(kind==WindowsTerminal) args="-w 0 new-tab -d . --title "+title+" --suppressApplicationTitle ";
        else if(kind==WezTerm) {
            args="--config-file \""+WezConfig()+"\" start --always-new-process --cwd . -- ";
            string value=Convert.ToBase64String(Encoding.UTF8.GetBytes(title));
            launch+="[Console]::Write(([char]27).ToString()+']1337;SetUserVar=AIMETER="+value+"'+[char]7)\r\n";
        } else {
            launch="$env:AIMETER_TAB = & "+CodexLauncher.Quote(Helper)+" --console-id | Select-Object -First 1\r\n";
        }
        if(kind==CommandPrompt) {
            // Expand paths once inside quotes, including paths containing CMD metacharacters.
            launch+="$env:AIMETER_PROGRAM = "+CodexLauncher.Quote(program)+"\r\n";
            if(prefix=="Claude" && settings!="") {
                launch+="$env:AIMETER_SETTINGS = "+CodexLauncher.Quote(settings)+"\r\n";
                options=" --settings \"%AIMETER_SETTINGS%\"";
            }
            launch+="& $env:ComSpec /d /v:off /s /c "+CodexLauncher.Quote("\"\"%AIMETER_PROGRAM%\""+options+"\"");
        } else launch+="& "+CodexLauncher.Quote(program)+options;
        args+="\""+Path.Combine(Environment.SystemDirectory,@"WindowsPowerShell\v1.0\powershell.exe")+"\" -NoProfile -EncodedCommand "+Encoded(launch);
        using(var terminal=Process.Start(new ProcessStartInfo(TerminalPath(kind),args){UseShellExecute=false,WorkingDirectory=folder})) {
            if(terminal.WaitForExit(400) && terminal.ExitCode!=0) throw new IOException("터미널을 열지 못했습니다.");
        }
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
    public static void ConnectOnly(string name=null) {
        try {
            string ignored;
            int selected=name==null?Choose(out ignored,true):Array.IndexOf(Names,name);
            if(selected>=0 && Connect(selected,Approve))
                MessageBox.Show(Names[selected]+" 작업 알림이 연결되었습니다.\n다음부터 평소처럼 AI를 실행하세요.",ConnectTitle);
        } catch(Exception ex) {
            MessageBox.Show("작업 알림을 연결할 수 없습니다.\n"+(ex is IOException || ex is InvalidDataException?
                ex.Message:"개인 설정 파일 형식과 쓰기 권한을 확인하세요."),ConnectTitle,MessageBoxButtons.OK,MessageBoxIcon.Warning);
        }
    }
    public static bool Open() {
        try {
            string kind;
            int selected=Choose(out kind);
            if(selected<0) return false;
            string program=Meter.Locate(Programs[selected]);
            using(var picker=new FolderBrowserDialog {Description=Names[selected]+"에서 작업할 프로젝트 폴더를 선택하세요.",ShowNewFolderButton=false}) {
                if(picker.ShowDialog()!=DialogResult.OK) return false;
                string settings="";
                if(Programs[selected]=="claude") settings=ClaudeSettings();
                else if(!Connect(selected,Approve)) return false;
                StartTab(kind,program,picker.SelectedPath,Prefixes[selected],settings);
                return true;
            }
        } catch(Exception ex) {
            string reason=ex is IOException || ex is InvalidDataException?ex.Message:"CLI 버전과 설정 파일 형식 및 쓰기 권한을 확인하세요.";
            MessageBox.Show("AI 터미널을 열 수 없습니다.\n"+reason,Title,MessageBoxButtons.OK,MessageBoxIcon.Warning);
            return false;
        }
    }
}
