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
            {"Reminder","#FFF0C9"},{"ReminderText","#814100"},
            {"Ok","#076849"},{"Error","#B12E36"},{"Accent","#5946C7"},{"Ink","#FFFFFF"},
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
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern IntPtr SendMessageW(IntPtr window,int message,IntPtr wParam,IntPtr lParam);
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
    static void ConfigureMemoryColors(Window dialog,string[] args) {
        var panel=(Expander)dialog.FindName("MemoryColors");
        const string key="memoryLevels=",defaultsKey="memoryDefaults=";
        var current=args.FirstOrDefault(a=>a.StartsWith(key,StringComparison.Ordinal));
        var defaults=args.FirstOrDefault(a=>a.StartsWith(defaultsKey,StringComparison.Ordinal));
        if(current==null || defaults==null) {panel.Visibility=Visibility.Collapsed;return;}
        var fields=((Panel)dialog.FindName("LevelGrid")).Children.OfType<TextBox>().ToArray();
        var hint=(TextBlock)dialog.FindName("LevelHint");
        var apply=(Button)dialog.FindName("LevelApply");
        var reset=(Button)dialog.FindName("LevelReset");
        string[] rows={"위젯 MB","AI 전체 GB","PC 전체 %"};
        string[] colors={"노랑","주황","빨강"};
        var saved=current.Substring(key.Length);
        var choices=((Panel)dialog.FindName("MemoryDelay")).Children.OfType<RadioButton>().ToArray();
        string delay=args.FirstOrDefault(a=>a.StartsWith("memoryDelay=",StringComparison.Ordinal))??"memoryDelay=0";
        string savedDelay=delay;
        foreach(var choice in choices) choice.IsChecked=delay=="memoryDelay="+choice.Tag;
        var original=defaults.Substring(defaultsKey.Length).Split(',');
        var values=saved.Split(',');
        if(values.Length!=9 || original.Length!=9) {panel.Visibility=Visibility.Collapsed;return;}
        for(int i=0;i<fields.Length;i++) {
            fields[i].Text=values[i];
            System.Windows.Automation.AutomationProperties.SetName(fields[i],rows[i/3]+" "+colors[i%3]);
        }
        string pending=null;
        Action validate=delegate {
            apply.IsEnabled=false;
            var levels=new int[9];
            for(int i=0;i<fields.Length;i++) {
                int limit=i<6?99999:100;
                if(!int.TryParse(fields[i].Text,System.Globalization.NumberStyles.None,
                    System.Globalization.CultureInfo.InvariantCulture,out levels[i]) ||
                    levels[i]<1 || levels[i]>limit) {
                    hint.Text=rows[i/3]+" 값은 1부터 "+limit+" 사이의 정수로 입력하세요.";
                    return;
                }
                if(i%3!=0 && levels[i]<=levels[i-1]) {
                    hint.Text=rows[i/3]+" 값을 노랑, 주황, 빨강 순으로 높여 주세요.";
                    return;
                }
            }
            pending=String.Join(",",levels);
            apply.IsEnabled=pending!=saved || delay!=savedDelay;
            hint.Text=apply.IsEnabled?"적용을 눌러 변경 사항을 저장하세요.":"표시 단위를 바꿔도 색상 기준은 유지됩니다.";
        };
        foreach(var field in fields) field.TextChanged+=delegate {validate();};
        foreach(var choice in choices) choice.Checked+=delegate {delay="memoryDelay="+choice.Tag;validate();};
        reset.Click+=delegate {
            choices[0].IsChecked=true;
            for(int i=0;i<fields.Length;i++) fields[i].Text=original[i];
        };
        apply.Click+=delegate {
            if(saved!=pending) Emit(key+pending);
            if(savedDelay!=delay) Emit(delay);
            savedDelay=delay;
            saved=pending;
            validate();
            hint.Text="색상 기준을 적용했습니다.";
        };
        validate();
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
    sealed class AlertPanel {
        readonly Window window;
        readonly HashSet<string> enabled;
        readonly HashSet<string> candidates=new HashSet<string>();
        readonly Dictionary<string,TextBlock> labels=new Dictionary<string,TextBlock>();
        readonly Dictionary<string,AiLauncher.Request> results=new Dictionary<string,AiLauncher.Request>();
        readonly Button connect,approve,decline;
        readonly TextBlock hint;
        readonly FrameworkElement main,review,notice;
        readonly StackPanel list;
        AlertHelper.Problem updateProblem;
        AiLauncher.Removal removal;
        bool busy;
        AiLauncher.Request[] pending;
        static void AddDuration(Window dialog,string[] args,string name,string key) {
            string[] values={"0","5","10","30","-1"};
            string[] titles={"끔","5초","10초","30초","확인할 때까지"};
            var row=new DockPanel {Margin=new Thickness(0,3,0,2)};
            row.Children.Add(new TextBlock {Text=name,Width=53,VerticalAlignment=VerticalAlignment.Center});
            var choices=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center};
            var inset=new Border {Child=choices,CornerRadius=new CornerRadius(8),Padding=new Thickness(2)};
            inset.SetResourceReference(Border.BackgroundProperty,"MeterInset");
            row.Children.Add(inset);
            int selected=Array.FindIndex(values,v=>args.Contains(key+"="+v));
            for(int i=0;i<values.Length;i++) {
                var value=values[i];
                var button=new RadioButton {Content=titles[i],GroupName=key,FontSize=12,
                    Padding=new Thickness(7,5,7,5),IsChecked=i==(selected<0?4:selected)};
                System.Windows.Automation.AutomationProperties.SetAutomationId(button,key+"-"+value);
                System.Windows.Automation.AutomationProperties.SetName(button,name+" 깜빡임 "+titles[i]);
                button.Checked+=delegate {Emit(key+"="+value);};
                choices.Children.Add(button);
            }
            ((StackPanel)dialog.FindName("PulseOptions")).Children.Add(row);
        }
        public AlertPanel(Window dialog,HashSet<string> states,string[] args) {
            window=dialog; enabled=states;
            notice=(FrameworkElement)dialog.FindName("RestartNotice");
            connect=(Button)dialog.FindName("ConnectAi");
            hint=(TextBlock)dialog.FindName("AlertHint");
            const string prefix="helperError=";
            string problem=args.FirstOrDefault(s=>s.StartsWith(prefix,StringComparison.Ordinal));
            if(problem!=null) Enum.TryParse(problem.Substring(prefix.Length),out updateProblem);
            main=(FrameworkElement)dialog.FindName("MainPage");
            review=(FrameworkElement)dialog.FindName("Consent");
            approve=(Button)dialog.FindName("Approve");
            decline=(Button)dialog.FindName("Decline");
            list=(StackPanel)dialog.FindName("ReviewList");
            if(nativeOwner==IntPtr.Zero) {
                ((FrameworkElement)dialog.FindName("Alerts")).Visibility=Visibility.Collapsed;
                return;
            }
            AddDuration(dialog,args,"위젯","widgetPulse");
            AddDuration(dialog,args,"트레이","trayPulse");
            var sound=(CheckBox)dialog.FindName("AlertSound");
            const int SoundChanged=0x8005;
            bool syncing=false;
            Action syncSound=delegate {
                syncing=true;
                sound.IsChecked=SendMessageW(nativeOwner,SoundChanged,IntPtr.Zero,IntPtr.Zero)!=IntPtr.Zero;
                syncing=false;
            };
            syncSound();
            RoutedEventHandler changeSound=delegate {
                if(!syncing) Emit(sound.IsChecked==true?"sound=on":"sound=off");
            };
            sound.Checked+=changeSound;
            sound.Unchecked+=changeSound;
            connect.Click+=delegate {Begin();};
            ((Button)dialog.FindName("DisconnectAi")).Click+=delegate {ReviewRemoval();};
            approve.Click+=delegate {if(removal!=null) Remove();else Run(true);};
            decline.Click+=delegate {Cancel();};
            ((StackPanel)dialog.FindName("ConsentHeader")).MouseLeftButtonDown+=delegate {dialog.DragMove();};
            dialog.PreviewKeyDown+=delegate(object sender,System.Windows.Input.KeyEventArgs e) {
                if(e.Key==System.Windows.Input.Key.Escape && review.IsVisible) {e.Handled=true;Cancel();}
            };
            dialog.SourceInitialized+=delegate {
                var source=(System.Windows.Interop.HwndSource)PresentationSource.FromVisual(dialog);
                source.AddHook(delegate(IntPtr hwnd,int message,IntPtr w,IntPtr l,ref bool handled) {
                    if(message==SoundChanged) dialog.Dispatcher.BeginInvoke(syncSound);
                    if(message==0x8004) dialog.Dispatcher.BeginInvoke(new Action(Begin));
                    return IntPtr.Zero;
                });
            };
            if(updateProblem!=AlertHelper.Problem.None)
                dialog.ContentRendered+=delegate {hint.BringIntoView();};
            if(args.Contains("--connect-ai")) dialog.ContentRendered+=delegate {if(pending==null) Begin();};
        }
        public void AddRow(Grid row,CheckBox item,string name) {
            var label=new TextBlock {HorizontalAlignment=HorizontalAlignment.Right,
                VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0,0,61,0),FontSize=12};
            System.Windows.Automation.AutomationProperties.SetAutomationId(label,"Alert-"+name);
            labels.Add(name,label);
            row.Children.Add(label);
            RoutedEventHandler changed=delegate {results.Remove(name);Refresh();};
            item.Checked+=changed;item.Unchecked+=changed;
        }
        void Set(string name,string text,string color,string help) {
            var label=labels[name];
            label.Text="●  "+text;
            label.SetResourceReference(TextBlock.ForegroundProperty,"Meter"+color);
            label.ToolTip=help;
            System.Windows.Automation.AutomationProperties.SetHelpText(label,help);
        }
        public void Refresh() {
            candidates.Clear();
            bool registered=false;
            foreach(var name in labels.Keys) {
                labels[name].Visibility=enabled.Contains(name)?Visibility.Visible:Visibility.Collapsed;
                if(!enabled.Contains(name)) continue;
                AiLauncher.Request result;
                if(results.TryGetValue(name,out result)) {
                    if(result.Error!=null || result.Details!=null) candidates.Add(name);
                    else registered=true;
                    if(result.Error!=null) Set(name,"연결 실패","Error",result.Error);
                    else if(result.Details==null) Set(name,"연결 성공","Ok","알림 설정을 확인했습니다. AI를 새로 실행하세요.");
                    else Set(name,"미연결","Secondary","개인 설정 변경에 동의해야 합니다.");
                    continue;
                }
                var status=AiLauncher.Status(name);
                if(status==AiLauncher.Registration.Available || status==AiLauncher.Registration.Check || status==AiLauncher.Registration.Migrate)
                    candidates.Add(name);
                switch(status) {
                case AiLauncher.Registration.Migrate:Set(name,"이전 필요","Accent","알림 연결을 눌러 기존 명령의 형식과 경로를 갱신하세요.");break;
                case AiLauncher.Registration.Registered:registered=true;Set(name,"등록됨","Ok","개인 설정에서 알림 명령을 찾았습니다.");break;
                case AiLauncher.Registration.MissingCli:Set(name,"CLI 필요","Error",name+" CLI 설치와 실행 경로를 확인하세요.");break;
                case AiLauncher.Registration.Unsupported:Set(name,"미지원","Secondary","사용량 조회만 지원합니다.");break;
                case AiLauncher.Registration.Check:Set(name,"확인 필요","Error","알림 설정을 읽지 못했습니다.");break;
                default:Set(name,"미연결","Secondary","위의 버튼을 눌러 작업 알림을 연결하세요.");break;
                }
            }
            notice.Visibility=registered?Visibility.Visible:Visibility.Collapsed;
            connect.IsEnabled=candidates.Count>0;
            var errors=results.Values.Where(r=>r.Error!=null && enabled.Contains(r.Name))
                .Select(r=>r.Name+" · "+r.Error).ToList();
            if(errors.Count>0) errors.Add("문제를 해결한 뒤 AI 작업 알림 연결을 다시 누르세요.");
            if(updateProblem!=AlertHelper.Problem.None)
                errors.Add("알림 도우미 업데이트 실패 · "+AlertHelper.Advice(updateProblem)+
                    " 설정을 닫으면 다시 시도합니다.\n"+AlertHelper.Target);
            hint.SetResourceReference(TextBlock.ForegroundProperty,errors.Count>0?"MeterError":"MeterSecondary");
            hint.Text=errors.Count>0?String.Join("\n",errors):connect.IsEnabled?"알림 연결을 누르면 도우미 설치와 기존 연결 이전을 검토합니다.":
                registered?"위젯 하단에서 작업 상태를 확인하세요.":
                enabled.Any(AiLauncher.Supports)?"알림을 받으려면 해당 CLI를 설치한 뒤 설정을 다시 여세요.":"아래에서 알림을 지원하는 AI를 켜세요.";
        }
        void Begin() {
            if(busy || review.IsVisible) return;
            Refresh();
            if(!connect.IsEnabled) return;
            pending=Meter.Sources.Where(candidates.Contains)
                .Select(n=>new AiLauncher.Request(n)).ToArray();
            Run(false);
        }
        void ReviewRemoval() {
            if(busy || review.IsVisible) return;
            try {
                var preview=new AiLauncher.Removal();
                if(preview.Items.Count==0) {hint.Text="해제할 작업 알림이 없습니다.";return;}
                removal=preview;
                list.Children.Clear();
                foreach(var item in removal.Items)
                    list.Children.Add(new TextBlock {Text=item,TextWrapping=TextWrapping.Wrap,Margin=new Thickness(0,5,0,8)});
                approve.Content="알림 전체 해제";
                ShowReview(true);
            } catch(Exception ex) {hint.Text="해제 전 설정을 확인하세요. "+ex.Message;}
        }
        void Remove() {
            try {
                removal.Apply();
                updateProblem=AlertHelper.Problem.None;
                results.Clear();
                ReturnToList();
                Emit("alerts=disconnected");
                hint.Text="작업 알림을 해제했습니다. AI 세션을 다시 시작하세요.";
            } catch(Exception ex) {
                ReturnToList();
                hint.Text="해제 실패 · "+ex.Message;
            }
        }
        void ReturnToList() {
            removal=null;
            review.Visibility=Visibility.Collapsed;
            main.Visibility=Visibility.Visible;
            main.IsEnabled=true;
            Refresh();
            ((FrameworkElement)window.FindName("SourceList")).BringIntoView();
        }
        void Cancel() {
            if(removal==null && pending!=null)
                foreach(var request in pending.Where(r=>r.Details!=null)) results.Remove(request.Name);
            ReturnToList();
            if(updateProblem==AlertHelper.Problem.None && !results.Values.Any(r=>r.Error!=null))
                hint.Text="취소했습니다. 개인 설정은 변경되지 않았습니다.";
            connect.Focus();
        }
        async void Run(bool apply) {
            if(busy) return;
            busy=true;
            review.Visibility=Visibility.Collapsed;
            main.Visibility=Visibility.Visible;
            main.IsEnabled=false;
            try {
                foreach(var request in pending) {
                    if(apply && (request.Details==null || request.Error!=null)) continue;
                    hint.Text=request.Name+(apply?" 알림을 연결하고 있습니다…":" 설정을 확인하고 있습니다…");
                    Set(request.Name,apply?"연결 중":"확인 중","Accent",hint.Text);
                    await System.Threading.Tasks.Task.Run(()=>request.Run(apply));
                    if(!window.IsVisible) return;
                    if(apply && request.Error==null) updateProblem=AlertHelper.Problem.None;
                    results[request.Name]=request;
                }
            } finally {busy=false;main.IsEnabled=true;}
            ReturnToList();
            if(apply && pending.Any(r=>r.Error==null && r.Details==null)) {
                Emit("alerts=connected");
                notice.BringIntoView();
                if(SystemParameters.ClientAreaAnimation) {
                    var flash=new System.Windows.Media.Animation.DoubleAnimation(1,0.55,TimeSpan.FromMilliseconds(550)) {
                        AutoReverse=true,RepeatBehavior=new System.Windows.Media.Animation.RepeatBehavior(4),
                        FillBehavior=System.Windows.Media.Animation.FillBehavior.Stop
                    };
                    notice.BeginAnimation(UIElement.OpacityProperty,flash);
                }
            }
            var changes=pending.Where(r=>r.Details!=null && r.Error==null).ToArray();
            int failed=pending.Count(r=>r.Error!=null);
            if(apply || changes.Length==0) {
                if(failed>0) hint.BringIntoView();
                return;
            }
            list.Children.Clear();
            foreach(var r in changes) {
                var detail=new TextBlock {Text=r.Details,TextWrapping=TextWrapping.Wrap,FontSize=12,Margin=new Thickness(0,8,0,0)};
                var entry=new StackPanel();
                entry.Children.Add(new TextBlock {Text=r.Name+(r.Migrating?" · 경로 이전":""),FontWeight=FontWeights.SemiBold,FontSize=14});
                entry.Children.Add(new TextBlock {Text=r.Name=="Codex"?"이벤트 9개 등록 및 도우미 명령 신뢰":
                    r.Name=="Antigravity"?"앱과 IDE가 공유하는 설정에 등록":"개인 CLI 설정에 알림 명령 등록",
                    Margin=new Thickness(0,3,0,6),FontSize=12,TextWrapping=TextWrapping.Wrap});
                entry.Children.Add(new Expander {Header="변경 내용 보기",Content=detail,Foreground=window.Foreground,FontSize=12});
                list.Children.Add(new Border {Background=(System.Windows.Media.Brush)window.Resources["MeterPanel"],
                    CornerRadius=new CornerRadius(10),Padding=new Thickness(13,10,13,10),Margin=new Thickness(0,0,3,6),Child=entry});
            }
            if(failed>0) list.Children.Add(new TextBlock {Text="연결 불가  ·  "+String.Join(", ",pending.Where(r=>r.Error!=null).Select(r=>r.Name)),TextWrapping=TextWrapping.Wrap});
            approve.Content=changes.Length+"개 AI 연결 동의";
            ShowReview(false);
        }
        void ShowReview(bool removing) {
            ((TextBlock)window.FindName("ReviewTitle")).Text=removing?"작업 알림을 모두 해제할까요?":"작업 알림을 연결할까요?";
            ((TextBlock)window.FindName("ReviewSummary")).Text=removing?
                "꺼 둔 AI도 포함해 아래 개인 설정에서 AI Meter 명령을 제거하고 설치한 도우미를 삭제합니다. 사용량 설정과 Codex의 명령 신뢰 기록은 유지됩니다.":
                "이 PC의 모든 로컬 프로젝트에 적용됩니다. 사용자 폴더에 도우미를 설치하고 기존 알림 명령을 새 경로로 옮깁니다. 새 위젯을 실행하면 도우미도 자동으로 업데이트됩니다.";
            ((FrameworkElement)window.FindName("ConnectionInfo")).Visibility=removing?Visibility.Collapsed:Visibility.Visible;
            review.MaxHeight=Math.Max(240,main.ActualHeight-10);
            main.Visibility=Visibility.Hidden;
            review.Visibility=Visibility.Visible;
            ((ScrollViewer)window.FindName("ReviewScroll")).ScrollToTop();
            decline.Focus();
        }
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
            var alerts=new AlertPanel(dialog,states,args);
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
            ConfigureMemoryColors(dialog,args);
            var units=(FrameworkElement)dialog.FindName("MemoryUnits");
            var scopes=new[]{"off","widget","ai","pc"};
            var buttons=new[]{"MemoryOff","MemoryWidget","MemoryAI","MemoryPC"};
            int selectedScope=Array.FindIndex(scopes,v=>args.Contains("memory="+v));
            units.IsEnabled=selectedScope!=0;
            for(int i=0;i<scopes.Length;i++) {
                var scope=scopes[i];
                var button=(RadioButton)dialog.FindName(buttons[i]);
                button.IsChecked=i==(selectedScope<0?1:selectedScope);
                button.Checked+=delegate {units.IsEnabled=scope!="off";Emit("memory="+scope);};
            }
            var size=(RadioButton)dialog.FindName("MemorySize");
            var percent=(RadioButton)dialog.FindName("MemoryPercent");
            percent.IsChecked=args.Contains("memoryUnit=percent");
            size.IsChecked=percent.IsChecked!=true;
            size.Checked+=delegate {Emit("memoryUnit=size");};
            percent.Checked+=delegate {Emit("memoryUnit=percent");};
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
                alerts.AddRow(row,item,source);
                sources.Children.Add(row);
            }
            alerts.Refresh();
            dialog.ShowDialog();
        }
    }
}
