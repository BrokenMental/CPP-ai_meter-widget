using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

// Increase the revision whenever the installed relay changes, including between releases.
[assembly: AssemblyVersion("1.5.1.0")]
[assembly: AssemblyProduct("AI Meter Widget")]

static class AlertHelper {
    internal const string FileName="AiMeterWidget.Forms.exe";
    internal const string PackageAlias="AiMeterWidgetHook.exe";
    internal static readonly bool Packaged=HasPackageIdentity();
    internal static readonly string Target=Packaged?
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Microsoft","WindowsApps",PackageAlias):
        Path.Combine(Meter.Home,"hooks",FileName);
    static readonly string Source=typeof(AlertHelper).Assembly.Location;

    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)]
    static extern int GetCurrentPackageFullName(ref int length,StringBuilder name);
    static bool HasPackageIdentity() {
        try {
            int length=0;
            return GetCurrentPackageFullName(ref length,null)==122; // ERROR_INSUFFICIENT_BUFFER
        } catch(EntryPointNotFoundException) {return false;}
    }

    // Only this numeric code crosses the status pipe. Never forward exception text to the tray.
    internal enum Problem : byte { None, Busy, Locked, Denied, Full, Invalid, Other }
    internal static Problem Classify(Exception ex) {
        if(ex is TimeoutException) return Problem.Busy;
        if(ex is UnauthorizedAccessException) return Problem.Denied;
        if(ex is InvalidDataException || ex is BadImageFormatException || ex is FileNotFoundException)
            return Problem.Invalid;
        switch(ex.HResult&0xffff) {
        case 32: case 33: case 1224:return Problem.Locked;
        case 39: case 112:return Problem.Full;
        case 5:return Problem.Denied;
        default:return Problem.Other;
        }
    }
    internal static string Advice(Problem problem) {
        switch(problem) {
        case Problem.Busy:return "다른 창에서 작업 알림을 설정 중입니다. 해당 작업이 끝날 때까지 기다리세요.";
        case Problem.Locked:return "파일을 사용 중입니다. 작업이 끝나면 파일을 사용 중인 프로그램을 닫으세요.";
        case Problem.Denied:return "접근이 거부되었습니다. 폴더 쓰기 권한과 파일 잠금을 확인하세요.";
        case Problem.Full:return "저장 공간이 부족합니다. 디스크 여유 공간을 확보하세요.";
        case Problem.Invalid:return Packaged?
            "MSIX 작업 알림 실행 별칭을 확인하세요. Windows 설정의 앱 실행 별칭에서 AiMeterWidgetHook.exe를 켜세요.":
            "도우미 파일을 확인할 수 없습니다. 위젯 옆 원본과 설치 경로의 파일을 확인하세요.";
        default:return "도우미 파일과 설치 폴더의 쓰기 권한을 확인하세요.";
        }
    }

    // Serialize registration changes and startup refreshes across widget copies.
    internal static void Locked(Action action) {
        using(var guard=new Mutex(false,@"Local\AiMeterAlertSetup")) {
            try {
                if(!guard.WaitOne(0)) throw new TimeoutException("다른 창에서 알림을 설정하고 있습니다. 잠시 후 다시 시도하세요.");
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
    static bool Exists() {
        try {File.GetAttributes(Target);return true;}
        catch(FileNotFoundException) {return false;}
        catch(DirectoryNotFoundException) {return false;}
    }
    internal static bool Installed() {
        if(Packaged) return Exists();
        return Exists() && VersionOf(Target)!=null;
    }

    // Only the approved connection flow can create the first copy.
    internal static bool Install(bool allowCreate) {
        if(Packaged) {
            if(!Exists()) throw new FileNotFoundException("MSIX 실행 별칭을 확인하세요.",Target);
            return false;
        }
        bool exists=Exists();
        if(!exists && !allowCreate) return false;
        var version=VersionOf(Source);
        if(exists && VersionOf(Target)>=version) return false;
        Directory.CreateDirectory(Path.GetDirectoryName(Target));
        string temp=Target+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.Copy(Source,temp);
            if(VersionOf(temp)!=version || !Hash(temp).SequenceEqual(Hash(Source)))
                throw new IOException("복사한 알림 도우미를 검증하지 못했습니다.");
            // The old executable remains in place until the verified file is ready.
            if(exists) File.Replace(temp,Target,null);
            else File.Move(temp,Target);
            return !exists;
        } finally {if(File.Exists(temp)) File.Delete(temp);}
    }
    internal static Problem UpdateInstalled() {
        if(Packaged) return Exists()?Problem.None:Problem.Invalid;
        try {Locked(delegate {Install(false);});return Problem.None;}
        catch(Exception ex) {return Classify(ex);}
    }
    internal static void UndoCreation() {
        if(Packaged) return;
        if(!Exists()) return;
        if(!Hash(Target).SequenceEqual(Hash(Source))) throw new IOException("도우미 파일이 변경되었습니다.");
        Uninstall();
    }
    internal static void Uninstall() {
        if(Packaged) return;
        if(Installed() && !String.Equals(Source,Target,StringComparison.OrdinalIgnoreCase)) File.Delete(Target);
    }
}
