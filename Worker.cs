using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Globalization;

// Only display fields cross the process boundary. Never send credentials or raw CLI output.
static class Worker {
    [STAThread]
    static void Main(string[] args) {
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
