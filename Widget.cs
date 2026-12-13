using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;
using Forms=System.Windows.Forms;

class Widget : Window {
    class State {
        public List<Meter> Rows=new List<Meter>();
        public DateTime Updated, Queried;
        public string Error;
        public bool Busy;
        public TextBlock Status;
    }
    readonly Dictionary<string,State> states=new Dictionary<string,State>();
    readonly System.Threading.SemaphoreSlim cliSlot=new System.Threading.SemaphoreSlim(1,1);
    readonly List<Action> countdowns=new List<Action>();
    readonly DispatcherTimer clock=new DispatcherTimer {Interval=TimeSpan.FromSeconds(30)};
    readonly StackPanel body=new StackPanel();
    readonly Forms.NotifyIcon tray=new Forms.NotifyIcon();
    readonly string config=Path.Combine(Meter.Home,"widget.txt");
    readonly DispatcherTimer poll=new DispatcherTimer {Interval=TimeSpan.FromMinutes(3)};
    readonly DispatcherTimer saveDelay=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(300)};
    readonly TextBlock mode;
    readonly TextBlock updated=Text("",10,muted);
    readonly TextBlock metric=Text("",11,white);
    readonly Button metricButton=new Button();
    // A single animation clock keeps the labels and bars in sync across redraws.
    readonly List<Action<double>> percentageRows=new List<Action<double>>();
    static readonly DependencyProperty UsageWeightProperty=DependencyProperty.Register(
        "UsageWeight",typeof(double),typeof(Widget),new PropertyMetadata(0d, (sender,e)=>{
            foreach(var render in ((Widget)sender).percentageRows) render((double)e.NewValue);
        }));
    double UsageWeight {get {return (double)GetValue(UsageWeightProperty);}}
    bool mini,used;
    const string muted="#B3B3B3", white="#E3E3E3", bright="#FFFFFF", surface="#1C1C1C";

    [STAThread]
    static void Main() {
        bool first;
        using(var guard=new System.Threading.Mutex(true,@"Local\AiMeterWidget",out first)) {
            if(first) {
                using(var self=System.Diagnostics.Process.GetCurrentProcess()) Meter.LowerPriority(self);
                new Application().Run(new Widget());
            }
        }
    }
    static readonly Dictionary<string,Brush> palette=new Dictionary<string,Brush>();
    static Brush Ink(string hex) {
        Brush brush;
        if(!palette.TryGetValue(hex,out brush)) {
            brush=(Brush)new BrushConverter().ConvertFromString(hex);
            brush.Freeze();
            palette.Add(hex,brush);
        }
        return brush;
    }
    static TextBlock Text(string value,double size,string color) {
        return new TextBlock {Text=value,FontSize=size,Foreground=Ink(color),VerticalAlignment=VerticalAlignment.Center,
            TextTrimming=TextTrimming.CharacterEllipsis};
    }
    static Grid Pair(FrameworkElement left,FrameworkElement right) {
        var g=new Grid();
        g.ColumnDefinitions.Add(new ColumnDefinition());
        g.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
        Grid.SetColumn(right,1);
        g.Children.Add(left);
        g.Children.Add(right);
        return g;
    }
    static TextBlock ActionLink(string label,string hint,Action act) {
        var text=Text(label,16,white);
        text.Padding=new Thickness(7,1,7,3);
        text.Cursor=System.Windows.Input.Cursors.Hand;
        text.ToolTip=hint;
        text.MouseLeftButtonDown+=(s,e)=>{e.Handled=true;act();};
        return text;
    }
    Widget() {
        Title="AI Meter";
        ShowActivated=false;
        WindowStyle=WindowStyle.None;
        AllowsTransparency=true;
        Background=Brushes.Transparent;
        ShowInTaskbar=false;
        ResizeMode=ResizeMode.NoResize;
        SizeToContent=SizeToContent.Height;
        Topmost=true;
        UseLayoutRounding=true;
        FontFamily=new FontFamily("Segoe UI, Malgun Gothic");
        var area=SystemParameters.WorkArea;
        Left=area.Right-340;
        Top=area.Top+24;
        Directory.CreateDirectory(Meter.Home);
        string[] settings=File.Exists(config)?File.ReadAllLines(config):new[]{"Codex","Antigravity"};
        foreach(string key in Meter.Sources.Where(settings.Contains)) states[key]=new State();
        mini=settings.Contains("mini");
        used=settings.Contains("used");
        SetValue(UsageWeightProperty,used?1d:0d);
        double x,y;
        if(settings.Length>=2 && double.TryParse(settings[0],out x) && double.TryParse(settings[1],out y)
            && x>=SystemParameters.VirtualScreenLeft && x+80<SystemParameters.VirtualScreenLeft+SystemParameters.VirtualScreenWidth
            && y>=SystemParameters.VirtualScreenTop && y+40<SystemParameters.VirtualScreenTop+SystemParameters.VirtualScreenHeight) {
            Left=x;Top=y;
        }
        saveDelay.Tick+=delegate {Save();};
        ContextMenu=new ContextMenu();
        Menu("설정",OpenSettings);
        Menu("새로 고침",UpdateAll);
        Menu("트레이로 숨기기",Hide);
        Menu("종료",Close);
        var links=new StackPanel {Orientation=Orientation.Horizontal};
        mode=ActionLink("","보기 전환",Toggle);
        mode.FontFamily=new FontFamily("Segoe UI Emoji, Segoe UI Symbol");
        mode.FontSize=12;
        links.Children.Add(mode);
        links.Children.Add(ActionLink("⋯","메뉴",delegate {ContextMenu.PlacementTarget=this;ContextMenu.IsOpen=true;}));
        var logo=Text("AI Meter",12,muted);
        logo.FontWeight=FontWeights.SemiBold;
        var title=new StackPanel {Orientation=Orientation.Horizontal};
        title.Children.Add(logo);
        ConfigureMetricButton();
        metricButton.Margin=new Thickness(10,0,0,0);
        title.Children.Add(metricButton);
        var head=Pair(title,links);
        head.Background=Brushes.Transparent;
        head.MouseLeftButtonDown+=(s,e)=>{if(e.ClickCount==2)Toggle();else {DragMove();Save();}};
        var layout=new StackPanel();
        layout.Children.Add(head);
        layout.Children.Add(new ScrollViewer {Content=body,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,MaxHeight=area.Height*.72});
        layout.Children.Add(Footer(settings));
        Content=new Border {CornerRadius=new CornerRadius(17),Padding=new Thickness(14,10,14,9),Background=Ink(surface),
            BorderBrush=Ink("#424242"),BorderThickness=new Thickness(1),Child=layout};
        tray.Icon=System.Drawing.SystemIcons.Information;
        tray.Text=Title;
        tray.MouseClick+=delegate {Show();Activate();};
        tray.Visible=true;
        Closed+=delegate {if(saveDelay.IsEnabled) Save();poll.Stop();clock.Stop();tray.Dispose();};
        IsVisibleChanged+=delegate {
            if(!IsVisible) {poll.Stop();clock.Stop();return;}
            Draw();
            foreach(var pair in states.ToArray()) {
                if(DateTime.Now-pair.Value.Queried>=poll.Interval) Refresh(pair.Key);
            }
            poll.Start();
            clock.Start();
        };
        poll.Tick+=delegate {UpdateAll();};
        clock.Tick+=delegate {foreach(var update in countdowns) update();};
        SizeChanged+=delegate {if(Top>=area.Top && Top<area.Bottom && Left>=area.Left && Left<area.Right)
            Top=Math.Min(Top,area.Bottom-ActualHeight);};
    }
    void ConfigureMetricButton() {
        var caption=new StackPanel {Orientation=Orientation.Horizontal};
        caption.Children.Add(metric);
        var swap=Text("⇄",12,white);
        swap.FontFamily=new FontFamily("Segoe UI Symbol");
        swap.Margin=new Thickness(3,0,0,0);
        caption.Children.Add(swap);
        metricButton.Content=caption;
        metricButton.HorizontalAlignment=HorizontalAlignment.Left;
        metricButton.Cursor=System.Windows.Input.Cursors.Hand;
        metricButton.Template=(ControlTemplate)System.Windows.Markup.XamlReader.Parse(@"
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
        metricButton.Click+=delegate {SetMetric(!used);};
    }
    FrameworkElement Footer(string[] settings) {
        var slider=new Slider {Minimum=0,Maximum=80,TickFrequency=1,IsSnapToTickEnabled=true,
            IsMoveToPointEnabled=true,Width=80,Height=20,VerticalAlignment=VerticalAlignment.Center};
        // Keep the full track clickable while drawing a thin rail and a small thumb.
        slider.Template=(ControlTemplate)System.Windows.Markup.XamlReader.Parse(@"
            <ControlTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation'
                             xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml' TargetType='Slider'>
              <Grid Background='Transparent'>
                <Border Height='3' Background='#616161' CornerRadius='1.5' Margin='5,0'/>
                <Track x:Name='PART_Track'>
                  <Track.Thumb>
                    <Thumb Width='12' Cursor='Hand'>
                      <Thumb.Template>
                        <ControlTemplate TargetType='Thumb'>
                          <Grid Background='Transparent'>
                            <Ellipse Width='9' Height='9' Fill='#D0D0D0'/>
                          </Grid>
                        </ControlTemplate>
                      </Thumb.Template>
                    </Thumb>
                  </Track.Thumb>
                </Track>
              </Grid>
            </ControlTemplate>");
        System.Windows.Automation.AutomationProperties.SetName(slider,"투명도");
        int percent;
        var saved=settings.FirstOrDefault(s=>s.StartsWith("transparency="));
        if(saved!=null && int.TryParse(saved.Split('=')[1],out percent)) slider.Value=percent;
        Opacity=1-slider.Value/100;
        var value=Text(slider.Value+"%",10,muted);
        value.Width=26;
        value.TextAlignment=TextAlignment.Right;
        slider.ValueChanged+=delegate {
            Opacity=1-slider.Value/100;
            value.Text=slider.Value+"%";
            saveDelay.Stop();
            saveDelay.Start();
        };
        var control=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Left,
            ToolTip="위젯 투명도 (0~80%)"};
        control.Children.Add(slider);
        control.Children.Add(value);
        var queries=new StackPanel {Orientation=Orientation.Horizontal};
        var interval=Text(poll.Interval.TotalMinutes+"분마다",11,muted);
        interval.ToolTip="자동 새로 고침 간격";
        updated.Margin=new Thickness(8,0,0,0);
        updated.ToolTip="최근 조회 시각";
        var refresh=new Button {Content="↻",FontSize=16,Foreground=Ink(white),Width=23,
            Cursor=System.Windows.Input.Cursors.Hand,ToolTip="새로 고침",Template=metricButton.Template};
        System.Windows.Automation.AutomationProperties.SetName(refresh,"새로 고침");
        refresh.Click+=delegate {UpdateAll();};
        queries.Children.Add(interval);
        queries.Children.Add(updated);
        queries.Children.Add(refresh);
        var bar=Pair(control,queries);
        bar.Margin=new Thickness(3,6,0,0);
        bar.SizeChanged+=delegate {slider.Width=bar.ActualWidth<250?56:80;};
        return bar;
    }
    const string RunKey=@"Software\Microsoft\Windows\CurrentVersion\Run";
    const string StartupName="AiMeter";
    static readonly string StartupCommand="\""+System.Reflection.Assembly.GetExecutingAssembly().Location+"\"";

    static bool StartupRegistration(string path,bool? enabled) {
        using(var key=enabled.HasValue ? Microsoft.Win32.Registry.CurrentUser.CreateSubKey(path)
                                     : Microsoft.Win32.Registry.CurrentUser.OpenSubKey(path)) {
            if(key==null) return false;
            object existing=key.GetValue(StartupName);
            if(existing!=null && !String.Equals(existing as string,StartupCommand,StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("다른 경로의 AiMeter 시작 항목이 이미 있습니다.");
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
        startup.Click+=delegate {
            bool requested=startup.IsChecked==true;
            try {startup.IsChecked=StartupRegistration(RunKey,requested);}
            catch(Exception ex) {
                startup.IsChecked=!requested;
                MessageBox.Show(dialog,"자동 실행 설정을 변경하지 못했습니다.\n"+ex.Message,
                    "AI Meter",MessageBoxButton.OK,MessageBoxImage.Warning);
            }
        };
    }
    void OpenSettings() {
        Window dialog;
        using(var stream=typeof(Widget).Assembly.GetManifestResourceStream("Settings.xaml"))
            dialog=(Window)System.Windows.Markup.XamlReader.Load(stream);
        dialog.Owner=this;
        dialog.MaxHeight=SystemParameters.WorkArea.Height-24;
        ((Button)dialog.FindName("CloseButton")).Template=metricButton.Template;
        ((Grid)dialog.FindName("Header")).MouseLeftButtonDown+=delegate {dialog.DragMove();};
        ConfigureStartup(dialog,(CheckBox)dialog.FindName("Startup"));
        var remaining=(RadioButton)dialog.FindName("Remaining");
        var usage=(RadioButton)dialog.FindName("Used");
        remaining.IsChecked=!used;
        usage.IsChecked=used;
        remaining.Click+=delegate {SetMetric(false);};
        usage.Click+=delegate {SetMetric(true);};
        var hints=new Dictionary<string,string> {
            {"Codex","Codex CLI 로그인 · 사용 한도"},
            {"Antigravity","agy 로그인 · 모델 그룹별 한도"},
            {"Claude Code","상태 표시줄 연동 · 사용 한도"},
            {"OpenRouter","API 키 · 크레딧 잔액"},
            {"DeepSeek","API 키 · 통화별 잔액"},
            {"Custom","custom.json · 직접 연결"}
        };
        var count=(TextBlock)dialog.FindName("Count");
        Action updateCount=delegate {count.Text=states.Count+" / "+Meter.Sources.Length+" 선택";};
        updateCount();
        var sources=(StackPanel)dialog.FindName("Sources");
        foreach(string source in Meter.Sources) {
            var item=new CheckBox {Content=source,IsChecked=states.ContainsKey(source),Tag=hints[source]};
            item.Click+=delegate {
                if(item.IsChecked==true) {states[source]=new State();Refresh(source);}
                else states.Remove(source);
                updateCount();Draw();Save();
            };
            sources.Children.Add(item);
        }
        dialog.ShowDialog();
    }
    void Menu(string label,Action act) {
        var item=new MenuItem {Header=label};
        item.Click+=delegate {act();};
        ContextMenu.Items.Add(item);
    }
    void Save() {
        saveDelay.Stop();
        var lines=new List<string>{Left.ToString(),Top.ToString()};
        lines.Add("transparency="+Math.Round((1-Opacity)*100));
        lines.AddRange(states.Keys);
        if(mini) lines.Add("mini");
        if(used) lines.Add("used");
        try {File.WriteAllLines(config,lines);} catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    void Toggle() {mini=!mini;Draw();Save();}
    void SetMetric(bool showUsed) {
        if(used==showUsed) return;
        double from=UsageWeight;
        used=showUsed;
        UpdateMetricLabel();
        double target=used?1d:0d;
        if(SystemParameters.ClientAreaAnimation && percentageRows.Count>0) {
            var transition=new DoubleAnimation(from,target,TimeSpan.FromMilliseconds(420)) {
                EasingFunction=new CubicEase {EasingMode=EasingMode.EaseOut},
                FillBehavior=FillBehavior.Stop
            };
            BeginAnimation(UsageWeightProperty,transition);
        } else BeginAnimation(UsageWeightProperty,null);
        SetValue(UsageWeightProperty,target);
        Save();
    }
    void UpdateAll() {
        if(!IsVisible || states.Values.Any(s=>s.Busy)) return;
        foreach(string key in states.Keys.ToArray()) Refresh(key);
    }
    async void Refresh(string key) {
        State st=states[key];
        if(st.Busy) return;
        st.Busy=true;
        if(st.Status!=null) st.Status.Text="조회 중…";
        bool acquired=false;
        try {
            if(key=="Codex" || key=="Antigravity") {
                await cliSlot.WaitAsync();
                acquired=true;
                State current;
                if(!IsVisible || !states.TryGetValue(key,out current) || current!=st) return;
            }
            DateTime time=DateTime.Now;
            st.Rows=await Task.Run(()=>Meter.Read(key,out time));
            st.Updated=time;
            st.Queried=DateTime.Now;
            st.Error=null;
        } catch(InvalidDataException ex) {st.Error=ex.Message;}
        catch(System.Net.WebException) {st.Error="API 키·네트워크 확인";}
        catch(Exception) {st.Error="조회 실패 · 설치 및 응답 형식 확인";}
        finally {
            if(acquired) cliSlot.Release();
            st.Busy=false;
            if(IsVisible) Draw();
        }
    }
    static string Until(DateTimeOffset? reset) {
        if(!reset.HasValue) return "—";
        var diff=reset.Value-DateTimeOffset.Now;
        if(diff.TotalSeconds<=0) return "갱신 대기";
        if(diff.Days>0) return diff.Days+"일 "+diff.Hours+"시간";
        if(diff.Hours>0) return diff.Hours+"시간 "+diff.Minutes+"분";
        return diff.Minutes<1?"1분 미만":diff.Minutes+"분";
    }
    void UpdateMetricLabel() {
        metric.Text=used?"사용률":"잔여율";
        metricButton.ToolTip=used?"잔여율로 전환":"사용률로 전환";
        System.Windows.Automation.AutomationProperties.SetName(metricButton,metric.Text+" · "+metricButton.ToolTip);
    }
    void Draw() {
        Width=mini?260:316;
        mode.Text=mini?"↗️":"↙️";
        mode.ToolTip=mini?"기본 보기로 확대":"미니 보기로 축소";
        UpdateMetricLabel();
        var latest=states.Values.Select(s=>s.Queried).DefaultIfEmpty().Max();
        updated.Text=latest==default(DateTime)?"":latest.ToString(latest.Date==DateTime.Today?"HH:mm":"MM/dd HH:mm");
        percentageRows.Clear();
        countdowns.Clear();
        body.Children.Clear();
        if(states.Count==0) body.Children.Add(Text("⋯ → 설정에서 AI를 연결하세요",12,muted));
        foreach(string key in Meter.Sources.Where(states.ContainsKey)) {
            var st=states[key];
            var card=new StackPanel();
            var name=Text(key,14,white);
            name.FontWeight=FontWeights.SemiBold;
            if(st.Updated!=default(DateTime)) name.ToolTip="데이터 시각  "+st.Updated.ToString("yyyy-MM-dd HH:mm");
            var status=st.Rows.Any(r=>r.Snapshot)?"세션 기록":"";
            if(st.Updated!=default(DateTime) && (latest-st.Updated).TotalMinutes>=poll.Interval.TotalMinutes)
                status=(status+" "+st.Updated.ToString(st.Updated.Date==DateTime.Today?"HH:mm":"MM/dd HH:mm")).Trim();
            st.Status=Text(st.Busy?"조회 중…":status,11,muted);
            card.Children.Add(Pair(name,st.Status));
            if(st.Error!=null) card.Children.Add(Text(st.Error+(st.Rows.Count>0?" · 이전 값":""),11,"#FFAF83"));
            foreach(var group in st.Rows.GroupBy(m=>m.Group)) {
                if(!String.IsNullOrEmpty(group.Key)) {
                    var sub=Text(group.Key,12,"#CBCBCB");
                    sub.Margin=new Thickness(0,6,0,0);
                    sub.ToolTip=group.Key;
                    card.Children.Add(sub);
                }
                foreach(var m in group.OrderBy(m=>m.Label=="5시간"?0:1)) {
                    var label=Text(m.Label,12,muted);
                    label.Width=48;
                    label.HorizontalAlignment=HorizontalAlignment.Left;
                    if(!m.Remaining.HasValue) {card.Children.Add(Pair(label,Text(m.Amount,13,bright)));continue;}
                    double left=m.Remaining.Value;
                    var color=left<=10?"#FF9999":left<=30?"#FFD08A":"#D5D5D5";
                    var value=Text("",12,left<=30?color:bright);
                    value.FontWeight=FontWeights.SemiBold;
                    value.Width=57;
                    value.TextAlignment=TextAlignment.Right;
                    var track=new Border {Height=5,CornerRadius=new CornerRadius(3),Background=Ink("#505050"),VerticalAlignment=VerticalAlignment.Center};
                    var scale=new ScaleTransform(1,1);
                    var fill=new Border {Background=Ink(color),CornerRadius=new CornerRadius(3),RenderTransform=scale};
                    track.Child=fill;
                    Action<double> render=weight=>{
                        double pct=left*(1-weight)+(100-left)*weight;
                        scale.ScaleX=pct/100;
                        value.Text=(pct>0 && pct<.01?"<0.01":pct.ToString("0.##"))+"%";
                    };
                    percentageRows.Add(render);
                    render(UsageWeight);
                    var line=new DockPanel {Margin=new Thickness(0,mini?3:7,0,0)};
                    DockPanel.SetDock(value,Dock.Right);
                    line.Children.Add(label);
                    line.Children.Add(value);
                    TextBlock reset=null;
                    if(!mini) {
                        reset=Text("",11,m.Reset.HasValue?white:muted);
                        reset.Width=82;
                        reset.TextAlignment=TextAlignment.Right;
                        DockPanel.SetDock(reset,Dock.Right);
                        line.Children.Add(reset);
                    }
                    line.Children.Add(track);
                    Action update=delegate {
                        string remaining=Until(m.Reset);
                        if(reset!=null && reset.Text!=remaining) reset.Text=remaining;
                    };
                    update();
                    if(!mini && m.Reset.HasValue) countdowns.Add(update);
                    line.ToolTip="초기화 정보 없음";
                    if(m.Reset.HasValue) line.ToolTipOpening+=delegate {
                        line.ToolTip="한도 초기화까지 "+Until(m.Reset)+"  ·  "+m.Reset.Value.LocalDateTime.ToString("yyyy-MM-dd HH:mm");
                    };
                    card.Children.Add(line);
                }
            }
            body.Children.Add(new Border {Child=card,Background=Ink("#2B2B2B"),CornerRadius=new CornerRadius(10),
                Padding=new Thickness(10,mini?6:10,10,mini?6:10),Margin=new Thickness(0,7,0,0)});
        }
    }
}
