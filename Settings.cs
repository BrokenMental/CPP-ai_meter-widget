using System;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;

// Run only while the settings window is open. The widget owns the saved state.
static class Settings {
    // Notify the native owner after flushing. Only the pipe carries settings data.
    const uint SettingsReady=0x8002;
    static IntPtr nativeOwner;
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern bool PostMessageW(IntPtr window,uint message,IntPtr wParam,IntPtr lParam);
    const string TransparencyKey="transparency=";
    internal static bool TryTransparency(string arg,out int value) {
        value=0;
        return arg.StartsWith(TransparencyKey,StringComparison.Ordinal) &&
            int.TryParse(arg.Substring(TransparencyKey.Length),out value) && value>=0 && value<=80;
    }
    static void ConfigureTransparency(Window dialog,string[] args) {
        var slider=(Slider)dialog.FindName("Transparency");
        var value=(TextBlock)dialog.FindName("TransparencyValue");
        int level;
        foreach(var arg in args) if(TryTransparency(arg,out level)) {slider.Value=level;break;}
        value.Text=(int)slider.Value+"%";
        slider.ValueChanged+=delegate {
            int percent=(int)Math.Round(slider.Value);
            value.Text=percent+"%";
            Emit(TransparencyKey+percent);
        };
    }
    static void Emit(string change) {
        Console.WriteLine(change);
        Console.Out.Flush();
        if(nativeOwner!=IntPtr.Zero) PostMessageW(nativeOwner,SettingsReady,IntPtr.Zero,IntPtr.Zero);
    }
    const string RunKey=@"Software\Microsoft\Windows\CurrentVersion\Run";
    const string StartupName="AiMeter";
    static string StartupCommand="\""+System.Reflection.Assembly.GetExecutingAssembly().Location+"\"";

    static bool StartupRegistration(string path,bool? enabled) {
        using(var key=enabled.HasValue ? Microsoft.Win32.Registry.CurrentUser.CreateSubKey(path)
                                     : Microsoft.Win32.Registry.CurrentUser.OpenSubKey(path)) {
            if(key==null) return false;
            object existing=key.GetValue(StartupName);
            if(existing!=null && !String.Equals(existing as string,StartupCommand,StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("다른 경로의 AI Meter Widget 시작 항목이 이미 있습니다.");
            if(enabled==true) key.SetValue(StartupName,StartupCommand);
            if(enabled==false) key.DeleteValue(StartupName,false);
            return key.GetValue(StartupName)!=null;
        }
    }
    static void ConfigureStartup(Window dialog,CheckBox startup) {
        try {startup.IsChecked=StartupRegistration(RunKey,null);}
        catch(Exception ex) {
            startup.IsEnabled=false;
            startup.Tag="시작 항목을 확인할 수 없습니다";
            startup.ToolTip=ex.Message;
        }
        bool reverting=false;
        RoutedEventHandler changed=delegate {
            if(reverting) return;
            bool requested=startup.IsChecked==true;
            try {startup.IsChecked=StartupRegistration(RunKey,requested);}
            catch(Exception ex) {
                reverting=true;
                startup.IsChecked=!requested;
                reverting=false;
                MessageBox.Show(dialog,"자동 실행 설정을 변경하지 못했습니다.\n"+ex.Message,
                    "AI Meter Widget",MessageBoxButton.OK,MessageBoxImage.Warning);
            }
        };
        startup.Checked+=changed;
        startup.Unchecked+=changed;
    }
    public static void Run(string[] args) {
        if(args.Contains("--native")) {
            nativeOwner=new IntPtr(long.Parse(args[2]));
            string folder=System.IO.Path.GetDirectoryName(typeof(Settings).Assembly.Location);
            StartupCommand="\""+System.IO.Path.Combine(folder,"AiMeterWidget.exe")+"\"";
        }
        var states=new HashSet<string>(args.Where(Meter.Sources.Contains));
        bool used=args.Contains("used");
        using(var parent=System.Diagnostics.Process.GetProcessById(int.Parse(args[1]))) {
            Window dialog;
            using(var stream=typeof(Settings).Assembly.GetManifestResourceStream("Settings.xaml"))
                dialog=(Window)System.Windows.Markup.XamlReader.Load(stream);
            var owner=new System.Windows.Interop.WindowInteropHelper(dialog);
            owner.Owner=new IntPtr(long.Parse(args[2]));
            parent.EnableRaisingEvents=true;
            parent.Exited+=delegate {dialog.Dispatcher.BeginInvoke(new Action(dialog.Close));};
            dialog.MaxHeight=SystemParameters.WorkArea.Height-24;
            ((Button)dialog.FindName("CloseButton")).Template=(ControlTemplate)System.Windows.Markup.XamlReader.Parse(@"
                <ControlTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' TargetType='Button'>
                  <Border Name='HitArea' Background='Transparent' CornerRadius='4' Padding='1,0'>
                    <ContentPresenter VerticalAlignment='Center' HorizontalAlignment='Center'/>
                  </Border>
                  <ControlTemplate.Triggers>
                    <Trigger Property='IsMouseOver' Value='True'>
                      <Setter TargetName='HitArea' Property='Background' Value='#444444'/>
                    </Trigger>
                  </ControlTemplate.Triggers>
                </ControlTemplate>");
            ((Grid)dialog.FindName("Header")).MouseLeftButtonDown+=delegate {dialog.DragMove();};
            ConfigureTransparency(dialog,args);
            ConfigureStartup(dialog,(CheckBox)dialog.FindName("Startup"));
            var remaining=(RadioButton)dialog.FindName("Remaining");
            var usage=(RadioButton)dialog.FindName("Used");
            remaining.IsChecked=!used;
            usage.IsChecked=used;
            remaining.Checked+=delegate {Emit("remaining");};
            usage.Checked+=delegate {Emit("used");};
            var hints=new Dictionary<string,string> {
                {"Codex","Codex CLI 로그인 · 사용 한도"},
                {"Antigravity","agy 로그인 · 모델 그룹별 한도"},
                {"Claude Code","상태 표시줄 연동 · 사용 한도"},
                {"OpenRouter","API 키 · 크레딧 잔액"},
                {"DeepSeek","API 키 · 통화별 잔액"},
                {"GitHub Copilot","개인 결제 · 이번 달 AI 크레딧 사용량"},
                {"Custom","custom.json · 직접 연결"}
            };
            var count=(TextBlock)dialog.FindName("Count");
            Action updateCount=delegate {count.Text=states.Count+" / "+Meter.Sources.Length+" 선택";};
            updateCount();
            var sources=(StackPanel)dialog.FindName("Sources");
            foreach(string source in Meter.Sources) {
                var item=new CheckBox {Content=source,IsChecked=states.Contains(source),Tag=hints[source]};
                RoutedEventHandler changed=delegate {
                    if(item.IsChecked==true) states.Add(source);
                    else states.Remove(source);
                    updateCount();Emit((item.IsChecked==true?"+":"-")+source);
                };
                item.Checked+=changed;
                item.Unchecked+=changed;
                sources.Children.Add(item);
            }
            dialog.ShowDialog();
        }
    }
}
