using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using Map = System.Collections.Generic.Dictionary<string, object>;

class Meter {
    public string Group, Label, Amount;
    public double? Remaining;
    public bool Snapshot;
    public DateTimeOffset? Reset;

    public static readonly string Home = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AiMeter");
    public static readonly string[] Sources = { "Codex", "Antigravity", "Claude Code", "OpenRouter", "DeepSeek", "Custom", "GitHub Copilot" };
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;
    static Map Parse(string json) { return new JavaScriptSerializer().Deserialize<Map>(json); }
    // Keep in sync with the stable release tag when packaging.
    static readonly Version CurrentRelease=new Version(1,4,0);
    static string Newer(string tag) {
        Version version;
        if(tag==null || tag.Length>32 || !tag.StartsWith("v") ||
           !Version.TryParse(tag.Substring(1),out version) || version.Build<0 ||
           version.Revision>=0 || tag!="v"+version || version<=CurrentRelease) return "";
        return tag;
    }
    internal static string CheckRelease(string path,DateTime today,Func<string> fetch) {
        string day=today.ToString("yyyyMMdd",Inv);
        if(File.Exists(path) && new FileInfo(path).Length<=64) {
            string cached=File.ReadAllText(path);
            if(cached.StartsWith(day+" ",StringComparison.Ordinal)) return Newer(cached.Substring(9));
        }
        // Record the attempt before connecting, even if the request times out.
        File.WriteAllText(path,day+" ");
        Map release=Parse(fetch());
        if(!false.Equals(release["draft"]) || !false.Equals(release["prerelease"])) return "";
        string tag=Newer(release["tag_name"] as string);
        if(tag=="") return "";
        File.WriteAllText(path,day+" "+tag);
        return "+"+tag;
    }
    internal static string LatestRelease() {
        ServicePointManager.SecurityProtocol=SecurityProtocolType.SystemDefault;
        var request=(HttpWebRequest)WebRequest.Create("https://api.github.com/repos/BrokenMental/CPP-ai_meter-widget/releases/latest");
        request.UserAgent="AI-Meter-Widget";
        request.AllowAutoRedirect=false;
        request.Timeout=request.ReadWriteTimeout=8000;
        using(var response=(HttpWebResponse)request.GetResponse())
        using(var reader=new StreamReader(response.GetResponseStream(),Encoding.UTF8)) {
            if(response.StatusCode!=HttpStatusCode.OK) return "{}";
            var data=new char[262145];
            int size=reader.ReadBlock(data,0,data.Length);
            return size<data.Length?new string(data,0,size):"{}";
        }
    }
    static double Number(object v) {
        double n;
        if (!double.TryParse(Convert.ToString(v, Inv), NumberStyles.Float, Inv, out n) || double.IsNaN(n) || double.IsInfinity(n))
            throw new FormatException();
        return n;
    }
    static Meter Quota(string group, string label, double left, object reset) {
        var m = new Meter {Group=group, Label=label, Remaining=Math.Max(0, Math.Min(100,left))};
        if (reset != null && reset.ToString() != "")
            m.Reset = reset is string ? DateTimeOffset.Parse((string)reset,Inv) :
                DateTimeOffset.FromUnixTimeSeconds(Convert.ToInt64(reset));
        return m;
    }
    static string Period(int min) {
        if (min==10080) return "주간";
        if (min%1440==0) return min/1440+"일";
        return min%60==0 ? min/60+"시간" : min+"분";
    }
    public static List<Meter> Decode(string source,string json) {
        var root = Parse(json);
        var rows = new List<Meter>();
        if (source=="Codex") {
            var result = (Map)root["result"];
            var all = result.ContainsKey("rateLimitsByLimitId") ? result["rateLimitsByLimitId"] as Map : null;
            if (all==null || all.Count==0) all = new Map {{"codex",result["rateLimits"]}};
            foreach (var pair in all.OrderBy(p=>p.Key!="codex")) {
                var limits = (Map)pair.Value;
                foreach (string key in new[]{"primary","secondary"}) {
                    object value;
                    if (!limits.TryGetValue(key,out value) || value==null) continue;
                    var w=(Map)value;
                    object reset, duration;
                    w.TryGetValue("resetsAt",out reset);
                    w.TryGetValue("windowDurationMins",out duration);
                    rows.Add(Quota(pair.Key=="codex" ? "" : pair.Key, duration==null ? key : Period(Convert.ToInt32(duration)),100-Number(w["usedPercent"]),reset));
                }
            }
        } else if (source=="Antigravity") {
            var data=(Map)((Map)root["command"])["data"];
            foreach (Map group in (System.Collections.IEnumerable)data["groups"])
                foreach (Map b in (System.Collections.IEnumerable)group["buckets"]) {
                    object reset;
                    b.TryGetValue("reset_time",out reset);
                    string window=(string)b["window"];
                    rows.Add(Quota((string)group["name"],window=="5h"?"5시간":window=="weekly"?"주간":window,100*Number(b["remaining_fraction"]),reset));
                }
        } else if (source=="Claude Code") {
            foreach (var p in (Map)root["rate_limits"]) {
                var w=p.Value as Map;
                if (w==null || !w.ContainsKey("used_percentage")) continue;
                object reset;
                w.TryGetValue("resets_at",out reset);
                rows.Add(Quota("",p.Key=="five_hour"?"5시간":p.Key=="seven_day"?"주간":p.Key,100-Number(w["used_percentage"]),reset));
            }
        } else if (source=="GitHub Copilot") {
            double credits=0;
            bool found=false,otherUnit=false;
            foreach(Map item in (System.Collections.IEnumerable)root["usageItems"]) {
                if(!((string)item["product"]).StartsWith("Copilot",StringComparison.OrdinalIgnoreCase)) continue;
                object unit;
                if(!item.TryGetValue("unitType",out unit) || unit as string!="ai-credits") {
                    otherUnit=true;
                    continue;
                }
                found=true;
                credits+=Number(item["grossQuantity"]);
            }
            if(otherUnit && !found) throw new InvalidDataException("AI 크레딧 단위의 사용량 없음");
            rows.Add(new Meter {Label="월 사용", Amount=credits.ToString("#,0.####",Inv)+" credits"});
        } else if (source=="OpenRouter") {
            var d=(Map)root["data"];
            rows.Add(new Meter {Label="잔액",Amount="$"+(Number(d["total_credits"])-Number(d["total_usage"])).ToString("0.00##",Inv)});
        } else if (source=="DeepSeek") {
            foreach (Map b in (System.Collections.IEnumerable)root["balance_infos"])
                rows.Add(new Meter {Label="잔액",Amount=b["total_balance"]+" "+b["currency"]});
        } else {
            foreach (Map b in (System.Collections.IEnumerable)root["meters"]) {
                object reset;
                b.TryGetValue("reset",out reset);
                rows.Add(Quota((string)b["service"],(string)b["label"],Number(b["remaining"]),reset));
            }
        }
        if (rows.Count==0) throw new InvalidDataException("표시할 한도 없음");
        return rows;
    }

    internal static string Locate(string name) {
        var paths = (Environment.GetEnvironmentVariable("PATH")??"").Split(';')
            .Concat(new[]{Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"npm"), Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"agy","bin")});
        foreach (string path in paths) {
            string dir=path.Trim().Trim('"');
            if (!Path.IsPathRooted(dir)) continue;
            string exe=Path.Combine(dir,name+".exe");
            if (File.Exists(exe)) return exe;
            if(name=="claude" || name=="copilot") {
                string shim=Path.Combine(dir,name+".cmd");
                if(File.Exists(shim)) return shim;
            }
            if (name=="codex") {
                string arch=Environment.GetEnvironmentVariable("PROCESSOR_ARCHITECTURE")=="ARM64"?"arm64":"x64";
                string vendor=Path.Combine(dir,@"node_modules\@openai\codex\node_modules\@openai\codex-win32-"+arch, "vendor", (arch=="x64"?"x86_64":"aarch64")+"-pc-windows-msvc");
                foreach (var bin in new[]{"bin","codex"}) {
                    exe=Path.Combine(vendor,bin,"codex.exe");
                    if (File.Exists(exe)) return exe;
                }
            }
        }
        throw new InvalidDataException(name+" 설치 및 PATH 확인");
    }
    static void Send(Process p,string line) {
        byte[] bytes=Encoding.UTF8.GetBytes(line+"\n");
        var stream=p.StandardInput.BaseStream;
        stream.Write(bytes,0,bytes.Length);
        stream.Flush();
    }
    static string Rpc(Process p,int id,string method,object args) {
        var request=new Map {{"id",id},{"method",method}};
        if(args!=null) request["params"]=args;
        Send(p,new JavaScriptSerializer().Serialize(request));
        string line;
        while ((line=p.StandardOutput.ReadLine())!=null) {
            var msg=Parse(line);
            if (!msg.ContainsKey("id") || id.ToString()!=Convert.ToString(msg["id"])) continue;
            if (msg.ContainsKey("error")) throw new InvalidDataException("Codex 로그인·연결 확인");
            return line;
        }
        throw new InvalidDataException("Codex 응답 없음");
    }
    public static void LowerPriority(Process process) {
        try {
            if(process.PriorityClass==ProcessPriorityClass.Normal)
                process.PriorityClass=ProcessPriorityClass.BelowNormal;
        } catch(InvalidOperationException) {
            // A short-lived CLI may have exited already.
        } catch(System.ComponentModel.Win32Exception) {
            // Reading usage still works when a priority change is denied.
        }
    }
    static string Cli(bool codex) {
        return RunCli(codex,"account/rateLimits/read",null);
    }
    internal static Map CodexSettings(string method,object args) {
        Directory.CreateDirectory(Home);
        return (Map)Parse(RunCli(true,method,args))["result"];
    }
    static string RunCli(bool codex,string method,object args) {
        var start=new ProcessStartInfo(Locate(codex?"codex":"agy"),codex?"app-server":"usage --json") {
            UseShellExecute=false, CreateNoWindow=true, RedirectStandardInput=true,
            RedirectStandardOutput=true, RedirectStandardError=true, StandardOutputEncoding=Encoding.UTF8,
            WorkingDirectory=Home
        };
        using (var p=Process.Start(start)) {
            LowerPriority(p);
            p.BeginErrorReadLine();
            try {
                var task=Task.Run(delegate {
                    if (!codex) {
                        p.StandardInput.Close();
                        var output=p.StandardOutput.ReadToEnd();
                        if (String.IsNullOrWhiteSpace(output)) throw new InvalidDataException("agy 로그인·연결 확인");
                        return output;
                    }
                    // Separate any console encoding preamble from the first JSON line.
                    Send(p,"");
                    Rpc(p,1,"initialize",new {clientInfo=new {name="ai_meter",version="1.0",title="AI Meter Widget"},
                        capabilities=new {experimentalApi=method=="hooks/list"}});
                    Send(p,"{\"method\":\"initialized\"}");
                    return Rpc(p,2,method,args);
                });
                if (Task.WaitAny(new Task[]{task},25000)<0) throw new InvalidDataException("조회 시간 초과");
                return task.GetAwaiter().GetResult();
            } finally {
                try { p.StandardInput.Close(); } catch (IOException) {}
                if (!p.WaitForExit(1500)) {
                    p.Kill();
                    p.WaitForExit(1500);
                }
            }
        }
    }
    // Scan backwards, stopping as soon as a recent reading is found.
    internal static IEnumerable<string> TailLines(Stream stream) {
        long end=stream.Length, floor=Math.Max(0,end-524288);
        byte[] block=new byte[16384], line=new byte[32768];
        int length=0;
        while(end>floor) {
            int count=(int)Math.Min(block.Length,end-floor);
            end-=count;
            stream.Position=end;
            for(int pos=0;pos<count;) {
                int read=stream.Read(block,pos,count-pos);
                if(read==0) yield break;
                pos+=read;
            }
            for(int i=count-1;i>=0;i--) {
                if(block[i]=='\n') {
                    if(length>0 && length<=line.Length)
                        yield return Encoding.UTF8.GetString(line,line.Length-length,length);
                    length=0;
                } else if(++length<=line.Length) line[line.Length-length]=block[i];
            }
        }
        if(floor==0 && length>0 && length<=line.Length)
            yield return Encoding.UTF8.GetString(line,line.Length-length,length);
    }
    static List<Meter> RecentCodex(out DateTime time) {
        string root=Environment.GetEnvironmentVariable("CODEX_HOME") ??
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),".codex");
        return RecentCodex(root,DateTime.Now,out time,Path.Combine(Home,"session-index-v1.txt"));
    }
    static List<Meter> SnapshotRows(string line,out DateTimeOffset timestamp) {
        timestamp=default(DateTimeOffset);
        if(!line.Contains("\"token_count\"") || !line.Contains("\"rate_limits\"")) return null;
        try {
            var entry=Parse(line);
            var payload=entry["payload"] as Map;
            if(payload==null || payload["type"] as string!="token_count") return null;
            var limits=payload["rate_limits"] as Map;
            if(limits==null || (limits.ContainsKey("limit_id") && limits["limit_id"] as string!="codex")) return null;
            if(!DateTimeOffset.TryParse(entry["timestamp"] as string,Inv,DateTimeStyles.None,out timestamp)) return null;
            var rows=new List<Meter>();
            foreach(string key in new[]{"primary","secondary"}) {
                object val,reset;
                if(!limits.TryGetValue(key,out val) || val==null) continue;
                var w=val as Map;
                if(w==null) return null;
                int minutes=Convert.ToInt32(w["window_minutes"]);
                double used=Number(w["used_percent"]);
                if(minutes<=0 || used<0 || used>100) return null;
                w.TryGetValue("resets_at",out reset);
                var row=Quota("",Period(minutes),100-used,reset);
                row.Snapshot=true;
                rows.Add(row);
            }
            return rows.Count==0?null:rows;
        } catch(Exception e) {
            // The active session may end halfway through a JSON record.
            if(e is ArgumentException || e is InvalidOperationException || e is KeyNotFoundException ||
               e is FormatException || e is OverflowException || e is InvalidCastException) return null;
            throw;
        }
    }
    // Helpers are short-lived. Keep only file fingerprints and reading times between runs.
    static string IndexChecksum(string body) {
        using(var sha=System.Security.Cryptography.SHA256.Create())
            return Convert.ToBase64String(sha.ComputeHash(Encoding.UTF8.GetBytes(body)));
    }
    static Dictionary<string,long> ReadIndex(string path,out bool rebuild) {
        rebuild=false;
        var empty=new Dictionary<string,long>();
        if(path==null || !File.Exists(path)) return empty;
        rebuild=true;
        try {
            if(new FileInfo(path).Length>4096) return empty;
            string data=File.ReadAllText(path);
            int split=data.IndexOf('\n');
            if(split!=44) return empty;
            string body=data.Substring(split+1);
            if(IndexChecksum(body)!=data.Substring(0,split)) return empty;
            var index=new Dictionary<string,long>();
            if(body.Length>0) foreach(string line in body.Split('\n')) {
                var pair=line.Split(' ');
                long ticks;
                if(pair.Length!=2 || pair[0].Length!=44 || index.ContainsKey(pair[0]) ||
                    !long.TryParse(pair[1],NumberStyles.None,Inv,out ticks) || ticks>DateTime.MaxValue.Ticks)
                    return empty;
                index.Add(pair[0],ticks);
            }
            rebuild=false;
            return index;
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
        return empty;
    }
    static void SaveIndex(string path,Dictionary<string,long> index) {
        try {
            string body=String.Join("\n",index.Select(p=>p.Key+" "+p.Value.ToString(Inv)));
            // This disposable index is validated in full on every read, including after interrupted writes.
            File.WriteAllText(path,IndexChecksum(body)+"\n"+body);
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    [StructLayout(LayoutKind.Sequential)]
    struct FileBasicInfo {
        public long Creation,Access,Write,Change;
        public uint Attributes;
    }
    [DllImport("kernel32.dll")]
    static extern bool GetFileInformationByHandleEx(Microsoft.Win32.SafeHandles.SafeFileHandle handle,
        int infoClass,out FileBasicInfo info,int size);
    static string SessionKey(FileStream file,System.Security.Cryptography.HashAlgorithm hash) {
        // A replacement can preserve length, creation time and last write time.
        FileBasicInfo info;
        if(!GetFileInformationByHandleEx(file.SafeFileHandle,0,out info,Marshal.SizeOf(typeof(FileBasicInfo))) ||
           info.Change<=0) return null;
        string id=file.Name+"|"+info.Creation+"|"+info.Write+"|"+info.Change+"|"+file.Length;
        return Convert.ToBase64String(hash.ComputeHash(Encoding.UTF8.GetBytes(id)));
    }
    internal static List<Meter> RecentCodex(string root,DateTime now,out DateTime time,string cache=null) {
        var files=new List<FileInfo>();
        for(int day=0;day<8;day++) {
            var dir=new DirectoryInfo(Path.Combine(root,"sessions",now.AddDays(-day).ToString("yyyy/MM/dd",Inv)));
            if(!dir.Exists) continue;
            try {files.AddRange(dir.EnumerateFiles("rollout-*.jsonl").OrderByDescending(f=>f.LastWriteTimeUtc).Take(4));}
            catch(IOException) {} catch(UnauthorizedAccessException) {}
        }
        bool rebuild;
        var old=ReadIndex(cache,out rebuild);
        var cutoff=new DateTimeOffset(now);
        var next=new Dictionary<string,long>();
        List<Meter> best=null;
        DateTimeOffset latest=DateTimeOffset.MinValue;
        using(var hash=System.Security.Cryptography.SHA256.Create()) {
            // Always read the active file. Avoid rewriting the index on every append.
            var ordered=files.OrderByDescending(f=>f.LastWriteTimeUtc).ToArray();
            foreach(var file in ordered) {
                try {
                    using(var fs=file.Open(FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
                        string key=cache!=null && file!=ordered[0]?SessionKey(fs,hash):null;
                        long ticks;
                        if(key!=null && old.TryGetValue(key,out ticks) && (ticks==0 || (best!=null && ticks<=latest.UtcTicks))) {
                            next[key]=ticks;
                            continue;
                        }
                        long reading=0;
                        foreach(var line in TailLines(fs)) {
                            DateTimeOffset stamp;
                            var rows=SnapshotRows(line,out stamp);
                            if(rows==null) continue;
                            // A future record can become valid without the file changing.
                            if(stamp>cutoff) {key=null;continue;}
                            reading=stamp.UtcTicks;
                            if(best==null || stamp>latest) {best=rows; latest=stamp;}
                            break;
                        }
                        if(key!=null && key==SessionKey(fs,hash)) next[key]=reading;
                    }
                } catch(IOException) {} catch(UnauthorizedAccessException) {}
            }
        }
        if(cache!=null && (rebuild || old.Count!=next.Count || next.Any(p=>!old.ContainsKey(p.Key) || old[p.Key]!=p.Value)))
            SaveIndex(cache,next);
        if(best!=null) {time=latest.LocalDateTime;return best;}
        throw new InvalidDataException("Codex 로그인 및 연결 확인");
    }
    public static List<Meter> Read(string source,out DateTime time) {
        if(source=="snapshot") return RecentCodex(out time);
        Directory.CreateDirectory(Home);
        string json;
        if (source=="Codex") {
            try {
                var rows=Decode(source,Cli(true));
                time=DateTime.Now;
                return rows;
            } catch(Exception) {return RecentCodex(out time);}
        }
        if (source=="Antigravity") json=Cli(false);
        else if (source=="GitHub Copilot" || source=="OpenRouter" || source=="DeepSeek") {
            bool github=source=="GitHub Copilot";
            string user=Environment.GetEnvironmentVariable("AIMETER_GITHUB_USER");
            if(github && (String.IsNullOrEmpty(user) || !user.All(c=>Char.IsLetterOrDigit(c) || c=='-')))
                throw new InvalidDataException("AIMETER_GITHUB_USER 필요");
            string variable=github?"AIMETER_GITHUB_TOKEN":source.ToUpperInvariant()+"_API_KEY";
            string key=Environment.GetEnvironmentVariable(variable);
            if (String.IsNullOrWhiteSpace(key)) throw new InvalidDataException(variable+" 필요");
            var req=(HttpWebRequest)WebRequest.Create(github?
                "https://api.github.com/users/"+user+"/settings/billing/ai_credit/usage":
                source=="OpenRouter"?"https://openrouter.ai/api/v1/credits":"https://api.deepseek.com/user/balance");
            if(github) {
                req.UserAgent="AI-Meter";
                req.Accept="application/vnd.github+json";
                req.Headers["X-GitHub-Api-Version"]="2026-03-10";
            }
            req.AllowAutoRedirect=false;
            req.Timeout=req.ReadWriteTimeout=12000;
            req.Headers["Authorization"]="Bearer "+key;
            using(var response=req.GetResponse())
            using(var stream=new StreamReader(response.GetResponseStream())) json=stream.ReadToEnd();
        } else {
            var file=Path.Combine(Home,source=="Custom"?"custom.json":"claude.json");
            if (!File.Exists(file)) throw new InvalidDataException(Path.GetFileName(file)+" 연결 대기");
            time=File.GetLastWriteTime(file);
            return Decode(source,File.ReadAllText(file));
        }
        time=DateTime.Now;
        return Decode(source,json);
    }
}
