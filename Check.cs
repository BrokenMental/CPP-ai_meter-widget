using System;
using System.Linq;
using System.IO;
class Check {
    static Meter Test(string source,string json,double? expected) {
        var row=Meter.Decode(source,json.Replace('\'','"')).Single();
        if(row.Remaining.HasValue!=expected.HasValue || Math.Abs((row.Remaining??0)-(expected??0))>1e-8) throw new Exception(source);
        return row;
    }
    static void Main(string[] args) {
        try { CheckRelease(); Run(args); }
        catch(Exception e) {
            for(;e!=null;e=e.InnerException) Console.WriteLine(e.GetType().Name+" "+e.Message);
            Environment.ExitCode=1;
        }
    }
    static void CheckRelease() {
        string path=Path.GetTempFileName();
        DateTime day=DateTime.Today;
        Func<string,string> response=tag=>"{'tag_name':'"+tag+"','draft':false,'prerelease':false}";
        Func<string,string> check=json=>Meter.CheckRelease(path,day=day.AddDays(1),()=>json.Replace('\'','"'));
        Func<string> unexpected=()=>{throw new Exception("repeat fetch");};
        try {
            if(check(response("v1.10.0"))!="+v1.10.0" || Meter.CheckRelease(path,day,unexpected)!="v1.10.0")
                throw new Exception("release cache");
            if(check(response("v1.5.3"))!="+v1.5.3") throw new Exception("next patch release");
            foreach(string tag in new[]{"v1.5.2","v1.5.1","v1.5.0","v1.4.0","v1.3.1","v1.2.9","v2.0.0-beta","v2.0.0.1","http://example"})
                if(check(response(tag))!="") throw new Exception("release tag");
            if(check(response("v2.0.0").Replace("false","true"))!="") throw new Exception("preview");
            try { Meter.CheckRelease(path,day=day.AddDays(1),()=>{throw new IOException();}); }
            catch(IOException) {}
            if(Meter.CheckRelease(path,day,unexpected)!="") throw new Exception("failure cache");
        } finally { File.Delete(path); }
    }
    static void CheckSnapshots() {
        string root=Path.Combine(Path.GetTempPath(),"MeterTest-"+Guid.NewGuid());
        var day=new DateTime(2026,12,14,12,0,0,DateTimeKind.Utc);
        var dir=Directory.CreateDirectory(Path.Combine(root,"sessions","2026","12","14"));
        try {
            string old=Path.Combine(dir.FullName,"rollout-old.jsonl");
            string recent=Path.Combine(dir.FullName,"rollout-new.jsonl");
            string record="{'timestamp':'2026-12-14T01:01:00Z','payload':{'type':'token_count','rate_limits':{'primary':{'used_percent':35,'window_minutes':300,'resets_at':null}}}}".Replace('\'','"');
            File.WriteAllText(recent,record+"\n"+record.Replace(":35",":null")+"\n"+record.Substring(0,100));
            File.WriteAllText(old,record.Replace("01:01","01:00").Replace(":35",":18"));
            File.SetLastWriteTimeUtc(recent,DateTime.UtcNow.AddMinutes(-2));
            DateTime stamp;
            var row=Meter.RecentCodex(root,day,out stamp).Single();
            if(!row.Snapshot || row.Remaining!=65 || stamp.ToUniversalTime()!=day.Date.AddMinutes(61))
                throw new Exception("Codex session selection");
            var cache=Path.Combine(root,"index.txt");
            for(int i=0;i<2;i++)
                if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=65)
                    throw new Exception("Cached snapshot order");
            if(!File.Exists(cache) || File.ReadAllText(cache).Contains("rollout")) throw new Exception("Session index");
            File.AppendAllText(recent,"\n"+record.Replace("01:01","01:02").Replace(":35",":46"));
            File.SetLastWriteTimeUtc(recent,DateTime.UtcNow.AddMinutes(-1));
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=54)
                throw new Exception("Changed session");
            string index=File.ReadAllText(cache);
            File.WriteAllText(cache,index.Substring(0,index.LastIndexOf(' ')+1)+"0");
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=54 || File.ReadAllText(cache)!=index)
                throw new Exception("Damaged cache tick");
            var writeTime=File.GetLastWriteTimeUtc(recent);
            var creation=File.GetCreationTimeUtc(recent);
            File.WriteAllText(recent,record.Replace("01:01","00:59"));
            File.SetLastWriteTimeUtc(recent,writeTime);
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=82)
                throw new Exception("Cache baseline");
            var replacement=Path.Combine(dir.FullName,"replacement.tmp");
            File.WriteAllText(replacement,record.Replace("01:01","01:02").Replace(":35",":46"));
            File.Delete(recent);
            File.Move(replacement,recent);
            File.SetCreationTimeUtc(recent,creation);
            File.SetLastWriteTimeUtc(recent,writeTime);
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=54)
                throw new Exception("Replacement with identical size and write time");
            string future=record.Replace("01:01","13:01").Replace(":35",":10");
            File.AppendAllText(recent,"\n"+future);
            File.SetLastWriteTimeUtc(recent,DateTime.UtcNow.AddMinutes(-1));
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=54)
                throw new Exception("Future tail masked earlier reading");
            if(Meter.RecentCodex(root,day.AddHours(2),out stamp,cache).Single().Remaining!=90)
                throw new Exception("Future record remained cached");
            File.WriteAllText(old,future);
            File.WriteAllText(cache,"invalid");
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=54)
                throw new Exception("Rebuild index");
            File.WriteAllText(recent,record.Replace("00Z","00.100Z")+"\n"+
                record.Replace("00Z","00.900Z").Replace(":35",":51"));
            if(Meter.RecentCodex(root,day,out stamp,cache).Single().Remaining!=49 || stamp.Millisecond!=900)
                throw new Exception("Subsecond snapshot");
        } finally {Directory.Delete(root,true);}
    }
    static void Run(string[] args) {
        CheckSnapshots();
        var c=Test("Codex","{'result':{'rateLimits':{'primary':{'usedPercent':24,'windowDurationMins':300,'resetsAt':1800000000}}}}",76);
        if(c.Label!="5시간" || c.Reset.Value.ToUnixTimeSeconds()!=1800000000) throw new Exception();
        Test("Codex","{'result':{'rateLimitsByLimitId':{'codex':{'secondary':{'usedPercent':100,'windowDurationMins':10080}}}}}",0);
        var a=Test("Antigravity","{'command':{'data':{'groups':[{'name':'Gemini','buckets':[{'window':'weekly','remaining_fraction':0.0044,'reset_time':'2026-12-13T17:11:53Z'}]}]}}}",0.44);
        if(a.Reset.Value.UtcDateTime.Hour!=17) throw new Exception();
        Test("Claude Code","{'rate_limits':{'five_hour':{'used_percentage':1}}}",99);
        Test("Custom","{'meters':[{'service':'AI','label':'day','remaining':80}]}",80);
        if(Test("OpenRouter","{'data':{'total_credits':10,'total_usage':1.5}}",null).Amount!="$8.50") throw new Exception();
        if(Test("DeepSeek","{'balance_infos':[{'total_balance':'3.00','currency':'USD'}]}",null).Amount!="3.00 USD") throw new Exception();
        if(Test("GitHub Copilot","{'usageItems':[{'product':'Copilot AI Credits','unitType':'ai-credits','grossQuantity':1.5},{'product':'Copilot AI Credits','unitType':'ai-credits','grossQuantity':2},{'product':'Other'}]}",null).Amount!="3.5 credits") throw new Exception();
        if(Test("GitHub Copilot","{'usageItems':[]}",null).Amount!="0 credits") throw new Exception();
        if(Test("GitHub Copilot","{'usageItems':[{'product':'Copilot','unitType':'requests','grossQuantity':10},{'product':'Copilot','unitType':'ai-credits','grossQuantity':1.5}]}",null).Amount!="1.5 credits") throw new Exception("Mixed units");
        try {
            Test("GitHub Copilot","{'usageItems':[{'product':'Copilot','unitType':'requests','grossQuantity':10}]}",null);
            throw new Exception("Unsupported units reported as zero");
        } catch(InvalidDataException) {}
        var longRow="앞"+new string('x',16383)+"끝";
        var sample="first\n"+longRow+"\n"+new string('y',40000)+"\nlast";
        using(var stream=new System.IO.MemoryStream(System.Text.Encoding.UTF8.GetBytes(sample)))
            if(!Meter.TailLines(stream).SequenceEqual(new[]{"last",longRow,"first"})) throw new Exception("Tail");
        Console.WriteLine("Parser tests passed");
        foreach(string name in args) {
            DateTime t;
            try {
                foreach(var m in Meter.Read(name,out t))
                    Console.WriteLine("{0} {1} {2} {3:0.##}% {4}",name+(m.Snapshot?" (session)":""),m.Group,m.Label,m.Remaining,m.Reset);
            } catch(Exception ex) {Console.WriteLine(ex.GetType().Name+" "+(ex is System.IO.InvalidDataException ? ex.Message : ex.StackTrace));Environment.ExitCode=1;}
        }
    }
}
