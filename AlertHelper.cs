using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading;

// Increase the revision whenever the installed relay changes, including between releases.
[assembly: AssemblyVersion("1.4.0.1")]
[assembly: AssemblyProduct("AI Meter Widget")]

static class AlertHelper {
    internal const string FileName="AiMeterWidget.Forms.exe";
    internal static readonly string Target=Path.Combine(Meter.Home,"hooks",FileName);
    static readonly string Source=typeof(AlertHelper).Assembly.Location;

    // Serialize registration changes and startup refreshes across widget copies.
    internal static void Locked(Action action) {
        using(var guard=new Mutex(false,@"Local\AiMeterAlertSetup")) {
            try {
                if(!guard.WaitOne(0)) throw new IOException("다른 창에서 알림을 설정하고 있습니다. 잠시 후 다시 시도하세요.");
            } catch(AbandonedMutexException) {}
            try {action();} finally {guard.ReleaseMutex();}
        }
    }

    static Version VersionOf(string path) {
        if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0 ||
           System.Diagnostics.FileVersionInfo.GetVersionInfo(path).ProductName!="AI Meter Widget")
            throw new InvalidDataException("알림 도우미 위치에 다른 파일이 있습니다. "+path);
        var name=AssemblyName.GetAssemblyName(path);
        if(name.Name!="AiMeterWidget.Forms") throw new InvalidDataException("도우미 파일을 확인하세요. "+path);
        return name.Version;
    }
    static byte[] Hash(string path) {
        using(var sha=SHA256.Create())
        using(var stream=File.OpenRead(path)) return sha.ComputeHash(stream);
    }
    internal static bool Installed() {
        return File.Exists(Target) && VersionOf(Target)!=null;
    }

    // Only the approved connection flow can create the first copy.
    internal static void Install(bool allowCreate) {
        bool exists=File.Exists(Target);
        if(!exists && !allowCreate) return;
        var version=VersionOf(Source);
        if(exists && VersionOf(Target)>=version) return;
        Directory.CreateDirectory(Path.GetDirectoryName(Target));
        string temp=Target+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.Copy(Source,temp);
            if(VersionOf(temp)!=version || !Hash(temp).SequenceEqual(Hash(Source)))
                throw new IOException("복사한 알림 도우미를 검증하지 못했습니다.");
            // The old executable remains in place until the verified file is ready.
            if(exists) File.Replace(temp,Target,null);
            else File.Move(temp,Target);
        } finally {if(File.Exists(temp)) File.Delete(temp);}
    }
    internal static void UpdateInstalled() {
        try {Locked(delegate {Install(false);});}
        catch(Exception) { /* A running relay may be locked. Retry on the next registration probe. */ }
    }
    internal static void Uninstall() {
        if(Installed() && !String.Equals(Source,Target,StringComparison.OrdinalIgnoreCase)) File.Delete(Target);
    }
}
