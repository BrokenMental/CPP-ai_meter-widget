using System;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;

// Run only while the settings window is open. The widget owns the saved state.
static class Settings {
    static bool SystemLight() {
        try {
            object value=Microsoft.Win32.Registry.GetValue(
                @"HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize","AppsUseLightTheme",0);
            return value is int && (int)value!=0;
        } catch(UnauthorizedAccessException) {return false;}
          catch(System.Security.SecurityException) {return false;}
          catch(System.IO.IOException) {return false;}
    }
    static void ConfigureTheme(Window dialog,string[] args) {
        if(nativeOwner==IntPtr.Zero) {
            ((FrameworkElement)dialog.FindName("ThemeSection")).Visibility=Visibility.Collapsed;
            return;
        }
        var system=(RadioButton)dialog.FindName("SystemTheme");
        var light=(RadioButton)dialog.FindName("LightTheme");
        var dark=(RadioButton)dialog.FindName("DarkTheme");
        var palette=new Dictionary<string,string> {
            {"Text","#1E2736"},{"Secondary","#535E6F"},{"Rail","#A0ACBC"},
            {"Knob","#FFFFFF"},{"Selected","#2F4158"},{"Contrast","#FFFFFF"},
            {"Hover","#E4EAF2"},{"Border","#CBD3DF"},{"Panel","#F2F4F7"},
            {"Divider","#D1D8E2"},{"Inset","#E2E7EF"},{"Slider","#A0ACBC"},{"Caption","#3E4C5F"}
        };
        var converter=new System.Windows.Media.BrushConverter();
        var darkBrushes=new Dictionary<string,object>();
        var lightBrushes=new Dictionary<string,object>();
        foreach(var entry in palette) {
            string key="Meter"+entry.Key;
            darkBrushes[key]=dialog.Resources[key];
            lightBrushes[key]=converter.ConvertFromString(entry.Value);
        }
        Action<bool> apply=delegate(bool enabled) {
            foreach(var brush in enabled?lightBrushes:darkBrushes)
                dialog.Resources[brush.Key]=brush.Value;
        };
        var initial=args.Contains("--system-theme")?system:args.Contains("--light")?light:dark;
        initial.IsChecked=true;
        apply(initial==system?SystemLight():initial==light);
        RoutedEventHandler changed=delegate {
            bool follow=system.IsChecked==true;
            apply(follow?SystemLight():light.IsChecked==true);
            Emit(follow?"theme=system":light.IsChecked==true?"theme=light":"theme=dark");
        };
        system.Checked+=changed;
        light.Checked+=changed;
        dark.Checked+=changed;
        dialog.SourceInitialized+=delegate {
            var source=(System.Windows.Interop.HwndSource)PresentationSource.FromVisual(dialog);
            source.AddHook(delegate(IntPtr hwnd,int message,IntPtr w,IntPtr l,ref bool handled) {
                const int WM_SETTINGCHANGE=0x1A, WM_THEMECHANGED=0x31A;
                if((message==WM_SETTINGCHANGE || message==WM_THEMECHANGED) && system.IsChecked==true)
                    apply(SystemLight());
                return IntPtr.Zero;
            });
        };
    }
    // Notify the native owner after flushing. Only the pipe carries settings data.
    const uint SettingsReady=0x8002;
    const int PassThroughChanged=0x8003;
    static IntPtr nativeOwner;
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern int GetWindowLongW(IntPtr window,int index);
    static void ConfigurePassThrough(Window dialog) {
        if(nativeOwner==IntPtr.Zero) {
            ((FrameworkElement)dialog.FindName("PassThroughSection")).Visibility=Visibility.Collapsed;
            return;
        }
        var toggle=(CheckBox)dialog.FindName("PassThrough");
        bool syncing=false;
        Action sync=delegate {
            const int GWL_EXSTYLE=-20, WS_EX_TRANSPARENT=0x20;
            syncing=true;
            toggle.IsChecked=(GetWindowLongW(nativeOwner,GWL_EXSTYLE)&WS_EX_TRANSPARENT)!=0;
            syncing=false;
        };
        // Updating IsChecked from the tray must not send a second user command.
        RoutedEventHandler changed=delegate {
            if(!syncing) Emit(toggle.IsChecked==true?"pass=on":"pass=off");
        };
        toggle.Checked+=changed;
        toggle.Unchecked+=changed;
        dialog.SourceInitialized+=delegate {
            var source=(System.Windows.Interop.HwndSource)PresentationSource.FromVisual(dialog);
            source.AddHook(delegate(IntPtr hwnd,int message,IntPtr w,IntPtr l,ref bool handled) {
                if(message==PassThroughChanged) sync();
                return IntPtr.Zero;
            });
            sync();
        };
        dialog.Activated+=delegate {sync();};
    }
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
            ConfigureTheme(dialog,args);
            ConfigurePassThrough(dialog);
            var refreshAlerts=new List<Action>();
            ((Button)dialog.FindName("ConnectAi")).Click+=delegate {
                AiLauncher.ConnectOnly();
                foreach(var refresh in refreshAlerts) refresh();
            };
            ((Button)dialog.FindName("OpenCodexTab")).Click+=delegate {
                if(AiLauncher.Open()) dialog.Close();
            };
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
                      <Setter TargetName='HitArea' Property='Background' Value='{DynamicResource MeterHover}'/>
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
            Action updateSelection=delegate {
                count.Text=states.Count+" / "+Meter.Sources.Length+" 선택";
                remaining.IsEnabled=usage.IsEnabled=states.Count>0;
            };
            updateSelection();
            var sources=(StackPanel)dialog.FindName("Sources");
            foreach(string source in Meter.Sources) {
                var item=new CheckBox {Content=source,IsChecked=states.Contains(source),ToolTip=hints[source]};
                System.Windows.Automation.AutomationProperties.SetHelpText(item,hints[source]);
                RoutedEventHandler changed=delegate {
                    if(item.IsChecked==true) states.Add(source);
                    else states.Remove(source);
                    updateSelection();Emit((item.IsChecked==true?"+":"-")+source);
                };
                item.Checked+=changed;
                item.Unchecked+=changed;
                if(nativeOwner==IntPtr.Zero) {
                    sources.Children.Add(item);
                    continue;
                }
                var row=new Grid {Height=40};
                row.Children.Add(item);
                var alerts=new Button {
                    HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Center,
                    Margin=new Thickness(0,0,59,0),Padding=new Thickness(8,3,8,3),FontSize=12,
                    Cursor=System.Windows.Input.Cursors.Hand,Visibility=Visibility.Collapsed
                };
                System.Windows.Automation.AutomationProperties.SetAutomationId(alerts,"Alert-"+source);
                ToolTipService.SetShowOnDisabled(alerts,true);
                Action refresh=delegate {
                    var status=item.IsChecked==true?AiLauncher.Status(source):AiLauncher.Registration.Unsupported;
                    alerts.Visibility=status==AiLauncher.Registration.Unsupported?Visibility.Collapsed:Visibility.Visible;
                    alerts.IsEnabled=status!=AiLauncher.Registration.MissingCli;
                    switch(status) {
                    case AiLauncher.Registration.Registered:
                        alerts.Content="알림 등록됨";
                        alerts.ToolTip="등록된 작업 알림의 연결 상태를 확인합니다.";
                        break;
                    case AiLauncher.Registration.MissingCli:
                        alerts.Content="알림용 CLI 필요";
                        alerts.ToolTip=source+" CLI를 설치한 후 작업 알림을 연결하세요.";
                        break;
                    case AiLauncher.Registration.Check:
                        alerts.Content="알림 설정 확인";
                        alerts.ToolTip="작업 알림 설정을 읽지 못했습니다. 눌러서 확인하세요.";
                        break;
                    default:
                        alerts.Content="작업 알림 연결";
                        alerts.ToolTip=source+"의 작업 완료 알림을 받으려면 한 번만 연결하세요.";
                        break;
                    }
                };
                alerts.Click+=delegate {AiLauncher.ConnectOnly(source);refresh();};
                item.Checked+=delegate {refresh();};
                item.Unchecked+=delegate {refresh();};
                refreshAlerts.Add(refresh);
                row.Children.Add(alerts);
                sources.Children.Add(row);
                refresh();
            }
            dialog.ShowDialog();
        }
    }
}
