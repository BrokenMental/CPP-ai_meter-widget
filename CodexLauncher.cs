using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Map = System.Collections.Generic.Dictionary<string,object>;

static class CodexLauncher {
    internal const string InputMatcher="^request_user_input$";
    internal static readonly string[] Events={"UserPromptSubmit","PreModelRequest","PermissionRequest","PostModelRequest",
        "Stop","Interrupt","SessionEnd","PreToolUse","PostToolUse"};

    static Map PendingTrust(string path,out HashSet<string> missing) {
        var result=Meter.CodexSettings("hooks/list",new {cwds=new[]{Meter.Home}});
        var entry=((IEnumerable)result["data"]).Cast<Map>().Single();
        if(((IEnumerable)entry["errors"]).Cast<object>().Any())
            throw new InvalidDataException("Codex에서 훅 설정을 읽지 못했습니다. 기존 설정을 확인하세요.");
        missing=new HashSet<string>(Events,StringComparer.OrdinalIgnoreCase);
        string expected=HookPlan.Command(AlertHelper.Target,"--codex-hook");
        var pending=new Map();
        foreach(Map hook in (IEnumerable)entry["hooks"]) {
            object command;
            if(!hook.TryGetValue("command",out command) || !String.Equals(command,expected)) continue;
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

    internal static void Trust(string path) {
        HashSet<string> missing;
        var pending=PendingTrust(path,out missing);
        if(missing.Count!=0) throw new InvalidDataException("Codex에서 등록한 훅을 찾지 못했습니다.");
        if(pending.Count==0) return;
        var edit=new {keyPath="hooks.state",mergeStrategy="upsert",value=pending};
        Meter.CodexSettings("config/batchWrite",new {edits=new[]{edit}});
        if(PendingTrust(path,out missing).Count!=0 || missing.Count!=0)
            throw new InvalidDataException("Codex에서 신뢰 상태를 확인하지 못했습니다.");
    }
}

static class AiLauncher {
    static readonly string[] Names={"Codex","Claude Code","Antigravity","GitHub Copilot"};
    static readonly string[] Programs={"codex","claude","agy","copilot"};

    static readonly string Profile=Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
    static string ConfigPath(int index) {
        if(index==2) return Path.Combine(Profile,@".gemini\config\hooks.json");
        string key=index==0?"CODEX_HOME":index==1?"CLAUDE_CONFIG_DIR":"COPILOT_HOME";
        string dir=Environment.GetEnvironmentVariable(key);
        if(String.IsNullOrWhiteSpace(dir)) dir=Path.Combine(Profile,"."+Programs[index]);
        if(!Path.IsPathRooted(dir)) throw new InvalidDataException(key+"에 절대 경로가 필요합니다.");
        return Path.Combine(Path.GetFullPath(dir),index==0?"hooks.json":index==1?"settings.json":@"hooks\ai-meter-widget.json");
    }
    internal enum Registration {Unsupported, MissingCli, Available, Migrate, Registered, Check}
    internal static Registration Status(string name) {
        int index=Array.IndexOf(Names,name);
        if(index<0) return Registration.Unsupported;
        try {
            try {Meter.Locate(Programs[index]);}
            catch(InvalidDataException) {return Registration.MissingCli;}
            var plan=new HookPlan(name,ConfigPath(index),false);
            if(plan.Legacy) return Registration.Migrate;
            if(plan.Changed || !AlertHelper.Installed()) return Registration.Available;
            return Registration.Registered;
        } catch(Exception) {return Registration.Check;}
    }
    internal static bool Supports(string name) {return Array.IndexOf(Names,name)>=0;}

    internal sealed class Request {
        internal readonly string Name;
        internal string Details,Error;
        HookPlan plan;
        internal Request(string name) {Name=name;}
        internal bool Migrating {get{return plan!=null && plan.Legacy;}}
        // Called under the setup mutex only for a copy created by this request.
        static string Cleanup() {
            try {
                for(int i=0;i<Names.Length;i++)
                    if(new HookPlan(Names[i],ConfigPath(i),true).UsesInstalled)
                        return " 기존 알림이 사용하는 도우미는 유지했습니다.";
            } catch(Exception) {
                return " 다른 알림 설정을 확인할 수 없어 도우미를 유지했습니다. 설정 파일을 확인하세요.";
            }
            try {AlertHelper.UndoCreation();return " 새로 설치한 도우미를 정리했습니다.";}
            catch(Exception) {return " 도우미를 정리하지 못했습니다. 파일 잠금과 쓰기 권한을 확인하세요.";}
        }
        static string Explain(Exception ex,bool installing) {
            if(installing || ex is TimeoutException)
                return "도우미 설치 실패 · "+AlertHelper.Advice(AlertHelper.Classify(ex))+" "+AlertHelper.Target;
            if(ex is InvalidDataException) return ex.Message;
            if(ex is UnauthorizedAccessException || ex is IOException) {
                var problem=AlertHelper.Classify(ex);
                if(problem==AlertHelper.Problem.Other) return ex.Message;
                return "개인 설정 변경 실패 · "+AlertHelper.Advice(problem);
            }
            return "CLI 버전과 개인 설정 파일의 형식 및 쓰기 권한을 확인하세요.";
        }
        internal void Run(bool apply) {
            bool installing=false;
            string cleanup="";
            try {
                int index=Array.IndexOf(Names,Name);
                if(index<0) throw new InvalidDataException("작업 알림을 지원하지 않습니다.");
                try {Meter.Locate(Programs[index]);}
                catch(InvalidDataException) {Error=Name+" CLI 설치와 실행 경로를 확인하세요.";return;}
                string path=ConfigPath(index);
                if(!apply) {
                    plan=new HookPlan(Name,path,false);
                    if(!plan.Changed && AlertHelper.Installed()) return;
                    Details=(Migrating?"기존 AI Meter 명령을 최신 형식과 고정 경로로 갱신합니다.\n":"")+
                        "알림 도우미\n"+AlertHelper.Target+"\n개인 설정\n"+path+
                        (index==0?"\n"+Path.Combine(Path.GetDirectoryName(path),"config.toml")+
                            "\n\n"+String.Join(", ",CodexLauncher.Events)+"\n도구 이벤트는 선택형 질문에만 적용됩니다.\n"+
                            HookPlan.Command(AlertHelper.Target,"--codex-hook"):"");
                    return;
                }
                if(Details==null || plan==null || plan.FilePath!=path)
                    throw new InvalidDataException("설정을 다시 검토하세요.");
                AlertHelper.Locked(delegate {
                    plan.CheckOriginal();
                    installing=true;
                    bool created=AlertHelper.Install(true);
                    installing=false;
                    try {
                        plan.Save(false);
                        if(index==0) {
                            try {CodexLauncher.Trust(path);}
                            catch {
                                try {plan.Save(true);}
                                catch {throw new IOException("Codex 알림 설정을 복원하지 못했습니다. "+path);}
                                throw;
                            }
                        }
                    } catch {
                        if(created) cleanup=Cleanup();
                        throw;
                    }
                });
                Details=null;
            } catch(Exception ex) {
                Error=Explain(ex,installing)+cleanup;
            }
        }
    }

    // Disabled usage cards can still have active hooks. Inspect all supported profiles.
    internal sealed class Removal {
        readonly List<HookPlan> plans=new List<HookPlan>();
        internal readonly List<string> Items=new List<string>();
        readonly bool installed;
        internal Removal() {
            for(int i=0;i<Names.Length;i++) {
                var plan=new HookPlan(Names[i],ConfigPath(i),true);
                plans.Add(plan);
                if(plan.Changed) Items.Add(Names[i]+"\n"+plan.FilePath);
            }
            installed=AlertHelper.Installed();
            if(installed && !AlertHelper.Packaged) Items.Add("알림 도우미\n"+AlertHelper.Target);
        }
        internal void Apply() {
            AlertHelper.Locked(delegate {
                foreach(var plan in plans) plan.CheckOriginal();
                var saved=new Stack<HookPlan>();
                try {
                    foreach(var plan in plans.Where(p=>p.Changed)) {
                        plan.Save(false);
                        saved.Push(plan);
                    }
                    if(installed) AlertHelper.Uninstall();
                } catch {
                    var failed=new List<string>();
                    while(saved.Count>0) {
                        var plan=saved.Pop();
                        try {plan.Save(true);} catch(Exception) {failed.Add(plan.FilePath);}
                    }
                    if(failed.Count>0) throw new IOException("설정 복구를 확인하세요. "+String.Join(", ",failed));
                    throw;
                }
            });
        }
    }
}
