using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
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
    public static readonly string[] Sources = { "Codex", "Antigravity", "Claude Code", "OpenRouter", "DeepSeek", "Custom" };
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;
    static Map Parse(string json) { return new JavaScriptSerializer().Deserialize<Map>(json); }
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

    static string Locate(string name) {
        var paths = (Environment.GetEnvironmentVariable("PATH")??"").Split(';')
            .Concat(new[]{Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"npm"), Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"agy","bin")});
        foreach (string path in paths) {
            string dir=path.Trim().Trim('"');
            if (!Path.IsPathRooted(dir)) continue;
            string exe=Path.Combine(dir,name+".exe");
            if (File.Exists(exe)) return exe;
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
                    Rpc(p,1,"initialize",new {clientInfo=new {name="ai_meter",version="1.0",title="AI Meter"}});
                    Send(p,"{\"method\":\"initialized\"}");
                    return Rpc(p,2,"account/rateLimits/read",null);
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
    static List<Meter> RecentCodex(out DateTime time) {
        string root=Environment.GetEnvironmentVariable("CODEX_HOME") ??
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),".codex");
        var now=DateTime.Now;
        for(int day=0;day<8;day++) {
            var dir=new DirectoryInfo(Path.Combine(root,"sessions",now.AddDays(-day).ToString("yyyy/MM/dd",Inv)));
            if(!dir.Exists) continue;
            foreach(var file in dir.EnumerateFiles("rollout-*.jsonl").OrderByDescending(f=>f.LastWriteTimeUtc).Take(4)) {
                try {
                    string tail;
                    using(var fs=file.Open(FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
                    using(var reader=new StreamReader(fs)) {
                        fs.Position=Math.Max(0,fs.Length-524288);
                        tail=reader.ReadToEnd();
                    }
                    foreach(var line in tail.Split('\n').Reverse()) {
                        if(!line.Contains("\"type\":\"token_count\"") || !line.Contains("\"rate_limits\":{") || line.Length>32768) continue;
                        var entry=Parse(line);
                        var payload=(Map)entry["payload"];
                        if((string)payload["type"]!="token_count") continue;
                        var limits=(Map)payload["rate_limits"];
                        if(limits.ContainsKey("limit_id") && (string)limits["limit_id"]!="codex") continue;
                        var rows=new List<Meter>();
                        foreach(string key in new[]{"primary","secondary"}) {
                            object val;
                            if(!limits.TryGetValue(key,out val) || val==null) continue;
                            var w=(Map)val;
                            var row=Quota("",Period(Convert.ToInt32(w["window_minutes"])),100-Number(w["used_percent"]),w["resets_at"]);
                            row.Snapshot=true;
                            rows.Add(row);
                        }
                        if(rows.Count==0) continue;
                        time=DateTimeOffset.Parse((string)entry["timestamp"],Inv).LocalDateTime;
                        return rows;
                    }
                } catch(IOException) {} catch(ArgumentException) {} catch(KeyNotFoundException) {}
            }
        }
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
        else if (source=="OpenRouter" || source=="DeepSeek") {
            string key=Environment.GetEnvironmentVariable(source.ToUpperInvariant()+"_API_KEY");
            if (String.IsNullOrWhiteSpace(key)) throw new InvalidDataException(source.ToUpperInvariant()+"_API_KEY 필요");
            var req=(HttpWebRequest)WebRequest.Create(source=="OpenRouter"?"https://openrouter.ai/api/v1/credits":"https://api.deepseek.com/user/balance");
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
