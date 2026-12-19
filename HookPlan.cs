using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;
using Map = System.Collections.Generic.Dictionary<string,object>;

// A review is a snapshot. Never apply a change to a different file or a newer revision.
sealed class HookPlan {
    const string Key="ai-meter-widget";
    const string Prefix="$ProgressPreference = 'SilentlyContinue'; [Console]::InputEncoding = [Text.UTF8Encoding]::new($false); "+
        "$OutputEncoding = [Console]::InputEncoding; [Console]::In.ReadToEnd() | & '";
    const string Encoded="powershell.exe -NoProfile -NonInteractive -EncodedCommand ";
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
    readonly JavaScriptSerializer json=new JavaScriptSerializer();
    internal readonly string FilePath,Original,Updated;
    bool Found;
    internal bool Legacy,UsesInstalled;
    internal bool Changed {get{return Original!=Updated;}}

    internal static string Command(string path,string flag) {
        return Prefix+path.Replace("'","''")+"' "+flag+(flag=="--codex-hook"?" | Write-Output":" | Out-Null");
    }
    static string PowerShellCommand(string path,string flag) {
        return Encoded+Convert.ToBase64String(Encoding.Unicode.GetBytes(Command(path,flag)));
    }
    static string EncodedHelper(string text,string flag) {
        if(text==null || !text.StartsWith(Encoded,StringComparison.Ordinal)) return null;
        try {
            return HelperFrom(Encoding.Unicode.GetString(Convert.FromBase64String(text.Substring(Encoded.Length))),flag);
        } catch(FormatException) {return null;}
    }
    static string HelperFrom(string text,string flag) {
        string tail=Command("",flag).Substring(Prefix.Length);
        if(text==null || !text.StartsWith(Prefix,StringComparison.Ordinal) || !text.EndsWith(tail,StringComparison.Ordinal)
            || text.Length<=Prefix.Length+tail.Length) return null;
        string path=text.Substring(Prefix.Length,text.Length-Prefix.Length-tail.Length).Replace("''","'");
        return IsHelper(path) && text==Command(path,flag)?path:null;
    }
    static bool IsHelper(string path) {
        return !String.IsNullOrEmpty(path) && Path.IsPathRooted(path) &&
            String.Equals(Path.GetFileName(path),AlertHelper.FileName,StringComparison.OrdinalIgnoreCase);
    }
    static object Get(object item,string key) {
        var map=item as Map;
        object result;
        return map!=null && map.TryGetValue(key,out result)?result:null;
    }
    static object First(object items) {
        var list=items as IList;
        return list!=null && list.Count>0?list[0]:null;
    }
    // Key order and indentation are not part of a hook definition.
    static bool Same(object a,object b) {
        var map=a as Map;
        var other=b as Map;
        if(map!=null && other!=null)
            return map.Count==other.Count && map.All(p=>other.ContainsKey(p.Key) && Same(p.Value,other[p.Key]));
        var list=a as IList;
        var second=b as IList;
        if(list!=null && second!=null)
            return list.Count==second.Count && Enumerable.Range(0,list.Count).All(i=>Same(list[i],second[i]));
        return Object.Equals(a,b);
    }
    object Normalize(object value) {return json.DeserializeObject(json.Serialize(value));}
    void Recognize(object actual,object expected,string path) {
        if(!Same(actual,Normalize(expected)))
            throw new InvalidDataException("직접 수정된 알림 항목을 보존했습니다. 설정을 확인하세요. "+FilePath);
        Found=true;
        if(path!=AlertHelper.Target) Legacy=true;
        if(String.Equals(path,AlertHelper.Target,StringComparison.OrdinalIgnoreCase)) UsesInstalled=true;
    }
    static Map Group(bool codex,string name,string path,bool oldClaude=false) {
        var group=new Map();
        if(codex) {
            group["hooks"]=new[]{new {type="command",command=Command(path,"--codex-hook"),timeout=3,async=name!="SessionEnd"}};
            if(name.EndsWith("ToolUse")) group["matcher"]=CodexLauncher.InputMatcher;
        } else {
            // Older Claude Code versions run the command in Bash even with shell=powershell.
            string command=oldClaude?Command(path,"--claude-hook"):PowerShellCommand(path,"--claude-hook");
            group["hooks"]=new[]{new {type="command",shell="powershell",command,timeout=4}};
        }
        return group;
    }
    // StopFailure was added in 2.1.78. Older CLIs can ignore the entire hooks block.
    // Read installation metadata without running the CLI during settings review.
    bool SupportsStopFailure(bool existing) {
        try {
            string cli=Meter.Locate("claude");
            string version;
            if(cli.EndsWith(".cmd",StringComparison.OrdinalIgnoreCase)) {
                string file=Path.Combine(Path.GetDirectoryName(cli),@"node_modules\@anthropic-ai\claude-code\package.json");
                var package=json.Deserialize<Map>(File.ReadAllText(file,Utf8));
                version=Get(package,"version") as string;
            } else version=System.Diagnostics.FileVersionInfo.GetVersionInfo(cli).ProductVersion;
            Version installed;
            if(version!=null && Version.TryParse(version.Split('-','+',' ')[0],out installed) && installed.Major>0)
                return installed>=new Version(2,1,78);
        } catch(IOException) {} catch(UnauthorizedAccessException) {} catch(ArgumentException) {}
          catch(InvalidOperationException) {} catch(System.ComponentModel.Win32Exception) {}
          catch(InvalidDataException) {}
        return existing;
    }
    bool Groups(Map root,bool codex,bool remove) {
        if(!root.ContainsKey("hooks")) root["hooks"]=new Map();
        var hooks=root["hooks"] as Map;
        if(hooks==null) throw new InvalidDataException("기존 hooks 형식을 확인하세요. "+FilePath);
        bool changed=false;
        foreach(string name in codex?CodexLauncher.Events:new[]{"UserPromptSubmit","Stop","StopFailure","SessionEnd"}) {
            bool omit=remove || (name=="StopFailure" && !SupportsStopFailure(hooks.ContainsKey(name)));
            var items=hooks.ContainsKey(name)?((IList)hooks[name]).Cast<Map>().ToList():new List<Map>();
            bool kept=false,edit=false;
            var next=new List<Map>();
            foreach(var group in items) {
                var entries=Get(group,"hooks") as IList;
                string path=null;
                bool oldClaude=false;
                if(entries!=null) foreach(var entry in entries) {
                    string command=Get(entry,"command") as string;
                    path=HelperFrom(command,codex?"--codex-hook":"--claude-hook");
                    oldClaude=!codex && path!=null;
                    if(!codex && path==null) path=EncodedHelper(command,"--claude-hook");
                    if(path!=null) break;
                }
                if(path==null) {next.Add(group);continue;}
                Recognize(group,Group(codex,name,path,oldClaude),path);
                if(oldClaude) Legacy=true;
                if(omit || kept) {edit=true;continue;}
                kept=true;
                next.Add(Group(codex,name,AlertHelper.Target));
                if(oldClaude || path!=AlertHelper.Target) edit=true;
            }
            if(!omit && !kept) {next.Add(Group(codex,name,AlertHelper.Target));edit=true;}
            if(!edit) continue;
            changed=true;
            if(next.Count==0) hooks.Remove(name);
            else hooks[name]=next;
        }
        if(changed && hooks.Count==0) root.Remove("hooks");
        return changed;
    }
    static object Antigravity(string path) {
        var handler=new[]{new {type="command",command=PowerShellCommand(path,"--agy-hook"),timeout=4}};
        return new {PreInvocation=handler,Stop=handler};
    }
    static object CopilotEvent(string path,string flag) {
        return new[]{new {type="command",exec=path,args=new[]{flag},timeoutSec=4}};
    }
    static object Copilot(string path) {
        return new {version=1,hooks=new {userPromptSubmitted=CopilotEvent(path,"--copilot-start"),
            agentStop=CopilotEvent(path,"--copilot-stop"),sessionEnd=CopilotEvent(path,"--copilot-end")}};
    }
    // File.Exists also returns false on access errors. Cleanup must distinguish those from absent profiles.
    static string Read(string file) {
        try {return File.ReadAllText(file,Utf8);}
        catch(FileNotFoundException) {return null;}
        catch(DirectoryNotFoundException) {return null;}
    }
    internal HookPlan(string provider,string file,bool remove) {
        FilePath=file;
        Original=Read(file);
        Updated=Original;
        var root=Original==null?new Map():json.Deserialize<Map>(Original);
        if(root==null) throw new InvalidDataException("개인 설정 파일을 확인하세요. "+file);
        // Also protect direct references in custom commands outside the generated groups.
        if(remove && Original!=null) {
            string normalized=json.Serialize(root);
            foreach(string path in new[]{AlertHelper.Target,AlertHelper.Target.Replace("'","''")})
                if(normalized.IndexOf(json.Serialize(path).Trim('"'),StringComparison.OrdinalIgnoreCase)>=0)
                    UsesInstalled=true;
        }
        if(provider=="Codex" || provider=="Claude Code") {
            if(Groups(root,provider=="Codex",remove)) Updated=json.Serialize(root);
        } else if(provider=="Antigravity") {
            if(root.ContainsKey(Key)) {
                var command=Get(First(Get(root[Key],"Stop")),"command") as string;
                string path=EncodedHelper(command,"--agy-hook");
                if(path==null) throw new InvalidDataException("기존 ai-meter-widget 항목을 확인하세요. "+file);
                Recognize(root[Key],Antigravity(path),path);
            }
            if(remove && Found) {root.Remove(Key);Updated=json.Serialize(root);}
            if(!remove && (!Found || Legacy)) {root[Key]=Antigravity(AlertHelper.Target);Updated=json.Serialize(root);}
        } else if(provider=="GitHub Copilot") {
            if(Original!=null) {
                string path=Get(First(Get(Get(root,"hooks"),"agentStop")),"exec") as string;
                if(!IsHelper(path)) throw new InvalidDataException("기존 AI Meter 훅 파일을 확인하세요. "+file);
                Recognize(root,Copilot(path),path);
            }
            if(remove) Updated=null;
            else if(!Found || Legacy) Updated=json.Serialize(Copilot(AlertHelper.Target));
        } else throw new InvalidDataException("지원하지 않는 AI입니다.");
    }
    internal void CheckOriginal() {
        if(Read(FilePath)!=Original)
            throw new IOException("설정이 변경되었습니다. 다시 시도하세요.");
    }
    internal void Save(bool rollback) {
        string before=rollback?Updated:Original,after=rollback?Original:Updated;
        if(before==after) return;
        Directory.CreateDirectory(Path.GetDirectoryName(FilePath));
        string temp=FilePath+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            if(after!=null) File.WriteAllText(temp,after,Utf8);
            if(Read(FilePath)!=before)
                throw new IOException("설정이 변경되었습니다. 다시 시도하세요.");
            if(after==null) File.Delete(FilePath);
            else if(before==null) File.Move(temp,FilePath);
            else File.Replace(temp,FilePath,rollback?null:temp+".bak");
        } finally {if(File.Exists(temp)) File.Delete(temp);}
    }
}
