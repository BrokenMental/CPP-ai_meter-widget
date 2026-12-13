using System;
using System.Linq;
class Check {
    static Meter Test(string source,string json,double? expected) {
        var row=Meter.Decode(source,json.Replace('\'','"')).Single();
        if(row.Remaining.HasValue!=expected.HasValue || Math.Abs((row.Remaining??0)-(expected??0))>1e-8) throw new Exception(source);
        return row;
    }
    static void Main(string[] args) {
        try { Run(args); }
        catch(Exception e) {
            for(;e!=null;e=e.InnerException) Console.WriteLine(e.GetType().Name+" "+e.Message);
            Environment.ExitCode=1;
        }
    }
    static void Run(string[] args) {
        var c=Test("Codex","{'result':{'rateLimits':{'primary':{'usedPercent':24,'windowDurationMins':300,'resetsAt':1800000000}}}}",76);
        if(c.Label!="5시간" || c.Reset.Value.ToUnixTimeSeconds()!=1800000000) throw new Exception();
        Test("Codex","{'result':{'rateLimitsByLimitId':{'codex':{'secondary':{'usedPercent':100,'windowDurationMins':10080}}}}}",0);
        var a=Test("Antigravity","{'command':{'data':{'groups':[{'name':'Gemini','buckets':[{'window':'weekly','remaining_fraction':0.0044,'reset_time':'2026-12-13T17:11:53Z'}]}]}}}",0.44);
        if(a.Reset.Value.UtcDateTime.Hour!=17) throw new Exception();
        Test("Claude Code","{'rate_limits':{'five_hour':{'used_percentage':1}}}",99);
        Test("Custom","{'meters':[{'service':'AI','label':'day','remaining':80}]}",80);
        if(Test("OpenRouter","{'data':{'total_credits':10,'total_usage':1.5}}",null).Amount!="$8.50") throw new Exception();
        if(Test("DeepSeek","{'balance_infos':[{'total_balance':'3.00','currency':'USD'}]}",null).Amount!="3.00 USD") throw new Exception();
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
