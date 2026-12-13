using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using Forms=System.Windows.Forms;

class Widget : Window {
    class State {
        public List<Meter> Rows=new List<Meter>();
        public DateTime Updated;
        public string Error;
        public bool Busy;
    }
    readonly Dictionary<string,State> states=new Dictionary<string,State>();
    readonly StackPanel body=new StackPanel();
    readonly Forms.NotifyIcon tray=new Forms.NotifyIcon();
    readonly string config=Path.Combine(Meter.Home,"widget.txt");
    readonly DispatcherTimer poll=new DispatcherTimer {Interval=TimeSpan.FromMinutes(3)};
    readonly DispatcherTimer saveDelay=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(300)};
    readonly TextBlock mode;
    bool mini,used;
    const string muted="#A2B1C7", white="#F0F5FF", mint="#65E3C2";

    [STAThread]
    static void Main() {
        bool first;
        using(var guard=new System.Threading.Mutex(true,@"Local\AiMeterWidget",out first)) {
            if(first) new Application().Run(new Widget());
        }
    }
    static Brush Ink(string hex) {return (Brush)new BrushConverter().ConvertFromString(hex);}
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
        links.Children.Add(ActionLink("↻","새로 고침",UpdateAll));
        mode=ActionLink("미니","보기 전환",Toggle);
        mode.FontSize=12;
        mode.Foreground=Ink(mint);
        links.Children.Add(mode);
        links.Children.Add(ActionLink("⋯","메뉴",delegate {ContextMenu.PlacementTarget=this;ContextMenu.IsOpen=true;}));
        var logo=Text("AI Meter",12,muted);
        logo.FontWeight=FontWeights.SemiBold;
        var head=Pair(logo,links);
        head.Background=Brushes.Transparent;
        head.MouseLeftButtonDown+=(s,e)=>{if(e.ClickCount==2)Toggle();else {DragMove();Save();}};
        var layout=new StackPanel();
        layout.Children.Add(head);
        layout.Children.Add(new ScrollViewer {Content=body,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,MaxHeight=area.Height*.72});
        layout.Children.Add(TransparencyBar(settings));
        Content=new Border {CornerRadius=new CornerRadius(17),Padding=new Thickness(14,10,14,14),Background=Ink("#141B29"),
            BorderBrush=Ink("#344259"),BorderThickness=new Thickness(1),Child=layout};
        tray.Icon=System.Drawing.SystemIcons.Information;
        tray.Text=Title;
        tray.MouseClick+=delegate {Show();Activate();};
        tray.Visible=true;
        Closed+=delegate {if(saveDelay.IsEnabled) Save();poll.Stop();tray.Dispose();};
        Loaded+=delegate {UpdateAll();poll.Start();};
        poll.Tick+=delegate {UpdateAll();};
        var clock=new DispatcherTimer {Interval=TimeSpan.FromSeconds(30)};
        clock.Tick+=delegate {if(IsVisible) Draw();};
        clock.Start();
        SizeChanged+=delegate {if(Top>=area.Top && Top<area.Bottom && Left>=area.Left && Left<area.Right)
            Top=Math.Min(Top,area.Bottom-ActualHeight);};
        Draw();
    }
    FrameworkElement TransparencyBar(string[] settings) {
        var slider=new Slider {Minimum=0,Maximum=80,TickFrequency=1,IsSnapToTickEnabled=true,
            IsMoveToPointEnabled=true,Margin=new Thickness(10,0,8,0),VerticalAlignment=VerticalAlignment.Center};
        System.Windows.Automation.AutomationProperties.SetName(slider,"투명도");
        int percent;
        var saved=settings.FirstOrDefault(s=>s.StartsWith("transparency="));
        if(saved!=null && int.TryParse(saved.Split('=')[1],out percent)) slider.Value=percent;
        Opacity=1-slider.Value/100;
        var value=Text(slider.Value+"%",11,white);
        value.Width=32;
        value.TextAlignment=TextAlignment.Right;
        slider.ValueChanged+=delegate {
            Opacity=1-slider.Value/100;
            value.Text=slider.Value+"%";
            saveDelay.Stop();
            saveDelay.Start();
        };
        var bar=new DockPanel {Margin=new Thickness(3,6,3,0)};
        DockPanel.SetDock(value,Dock.Right);
        bar.Children.Add(Text("투명도",11,muted));
        bar.Children.Add(value);
        bar.Children.Add(slider);
        return bar;
    }
    void OpenSettings() {
        var panel=new StackPanel {Margin=new Thickness(22)};
        var dialog=new Window {
            Title="AI Meter 설정",Owner=this,ShowInTaskbar=false,Topmost=true,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,Width=304,
            SizeToContent=SizeToContent.Height,ResizeMode=ResizeMode.NoResize,
            Background=Ink("#141B29"),Content=panel,FontFamily=FontFamily
        };
        panel.Children.Add(Text("표시 기준",13,mint));
        var options=new StackPanel {Orientation=Orientation.Horizontal,Margin=new Thickness(0,12,0,20)};
        foreach(bool showUsed in new[]{false,true}) {
            var option=new RadioButton {Content=showUsed?"사용률":"잔여율",IsChecked=used==showUsed,
                Foreground=Ink(white),Margin=new Thickness(0,0,26,0)};
            options.Children.Add(option);
            option.Click+=delegate {used=showUsed;Draw();Save();};
        }
        panel.Children.Add(options);
        panel.Children.Add(Text("AI 연결",13,mint));
        foreach(string source in Meter.Sources) {
            var item=new CheckBox {Content=source,IsChecked=states.ContainsKey(source),
                Foreground=Ink(white),Margin=new Thickness(0,12,0,0)};
            item.Click+=delegate {
                if(item.IsChecked==true) {states[source]=new State();Refresh(source);}
                else states.Remove(source);
                Draw();Save();
            };
            panel.Children.Add(item);
        }
        var close=new Button {Content="닫기",IsCancel=true,Padding=new Thickness(14,4,14,4)};
        var footer=Pair(Text("변경 즉시 저장됩니다",11,muted),close);
        footer.Margin=new Thickness(0,22,0,0);
        panel.Children.Add(footer);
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
    void UpdateAll() {foreach(string key in states.Keys.ToArray()) Refresh(key);}
    async void Refresh(string key) {
        State st=states[key];
        if(st.Busy) return;
        st.Busy=true;
        Draw();
        try {
            DateTime time=DateTime.Now;
            st.Rows=await Task.Run(()=>Meter.Read(key,out time));
            st.Updated=time;
            st.Error=null;
        } catch(InvalidDataException ex) {st.Error=ex.Message;}
        catch(System.Net.WebException) {st.Error="API 키·네트워크 확인";}
        catch(Exception) {st.Error="조회 실패 · 설치 및 응답 형식 확인";}
        finally {st.Busy=false;Draw();}
    }
    static string Until(DateTimeOffset? reset) {
        if(!reset.HasValue) return "—";
        var diff=reset.Value-DateTimeOffset.Now;
        if(diff.TotalSeconds<=0) return "갱신 대기";
        if(diff.Days>0) return diff.Days+"일 "+diff.Hours+"시간";
        if(diff.Hours>0) return diff.Hours+"시간 "+diff.Minutes+"분";
        return diff.Minutes<1?"1분 미만":diff.Minutes+"분";
    }
    void Draw() {
        Width=mini?260:316;
        mode.Text=mini?"기본":"미니";
        mode.ToolTip=mode.Text+" 보기로 전환";
        body.Children.Clear();
        if(states.Count==0) body.Children.Add(Text("⋯ → 설정에서 AI를 연결하세요",12,muted));
        foreach(string key in Meter.Sources.Where(states.ContainsKey)) {
            var st=states[key];
            var card=new StackPanel();
            var name=Text(key,14,white);
            name.FontWeight=FontWeights.SemiBold;
            var stamp=st.Updated==default(DateTime)?"":st.Updated.ToString(st.Updated.Date==DateTime.Today?"HH:mm":"MM/dd HH:mm");
            if(st.Rows.Any(r=>r.Snapshot)) stamp="세션 기록 "+stamp;
            card.Children.Add(Pair(name,Text(st.Busy?"조회 중…":stamp,11,muted)));
            if(st.Error!=null) card.Children.Add(Text(st.Error+(st.Rows.Count>0?" · 이전 값":""),11,"#FFAF83"));
            foreach(var group in st.Rows.GroupBy(m=>m.Group)) {
                if(!String.IsNullOrEmpty(group.Key)) {
                    var sub=Text(group.Key,12,"#B0BDFF");
                    sub.Margin=new Thickness(0,6,0,0);
                    sub.ToolTip=group.Key;
                    card.Children.Add(sub);
                }
                foreach(var m in group.OrderBy(m=>m.Label=="5시간"?0:1)) {
                    var label=Text(m.Label,12,white);
                    label.Width=48;
                    label.HorizontalAlignment=HorizontalAlignment.Left;
                    if(!m.Remaining.HasValue) {card.Children.Add(Pair(label,Text(m.Amount,13,mint)));continue;}
                    double left=m.Remaining.Value;
                    double pct=used?100-left:left;
                    var color=left<=10?"#FF858C":left<=30?"#F9C06B":mint;
                    var value=Text((pct>0 && pct<.01?"<0.01":pct.ToString("0.##"))+"%",12,color);
                    value.Width=57;
                    value.TextAlignment=TextAlignment.Right;
                    var track=new Border {Height=5,CornerRadius=new CornerRadius(3),Background=Ink("#344158"),VerticalAlignment=VerticalAlignment.Center};
                    var fill=new Border {Background=Ink(color),CornerRadius=new CornerRadius(3),HorizontalAlignment=HorizontalAlignment.Left};
                    track.Child=fill;
                    track.SizeChanged+=delegate {fill.Width=track.ActualWidth*pct/100;};
                    var line=new DockPanel {Margin=new Thickness(0,mini?3:7,0,0)};
                    DockPanel.SetDock(value,Dock.Right);
                    line.Children.Add(label);
                    line.Children.Add(value);
                    if(!mini) {
                        var reset=Text(Until(m.Reset),11,muted);
                        reset.Width=82;
                        reset.TextAlignment=TextAlignment.Right;
                        DockPanel.SetDock(reset,Dock.Right);
                        line.Children.Add(reset);
                    }
                    line.Children.Add(track);
                    line.ToolTip=m.Reset.HasValue?"초기화  "+m.Reset.Value.LocalDateTime.ToString("yyyy-MM-dd HH:mm"):"초기화 정보 없음";
                    card.Children.Add(line);
                }
            }
            body.Children.Add(new Border {Child=card,Background=Ink("#202C3E"),CornerRadius=new CornerRadius(10),
                Padding=new Thickness(10,mini?6:10,10,mini?6:10),Margin=new Thickness(0,7,0,0)});
        }
        var foot=Text((used?"사용률":"잔여율")+(mini?"":"   ·   초기화까지")+"      /      3분마다 조회",11,muted);
        foot.Margin=new Thickness(3,9,0,0);
        body.Children.Add(foot);
    }
}
