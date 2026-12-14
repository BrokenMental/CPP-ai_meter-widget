using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Threading.Tasks;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

sealed class Widget : Form {
    class State {
        public List<Meter> Rows=new List<Meter>();
        public DateTime Updated, Queried;
        public string Error;
        public bool Busy;
    }
    sealed class Canvas : Panel {
        public Canvas() {DoubleBuffered=true; ResizeRedraw=true;}
        public void EnableKeyboard() {SetStyle(ControlStyles.Selectable,true);TabStop=true;}
    }
    readonly Dictionary<string,State> states=new Dictionary<string,State>();
    readonly System.Threading.SemaphoreSlim cliSlot=new System.Threading.SemaphoreSlim(1,1);
    readonly string[] nativeOptions;
    bool configReadOnly;
    byte[] savedConfig;
    byte[] ReadConfig() {
        try {return File.ReadAllBytes(config);}
        catch(FileNotFoundException) {return null;}
    }
    string[] LoadOptions() {
        var defaults=new[]{"Codex","Antigravity"};
        try {
            var bytes=savedConfig=ReadConfig();
            if(bytes==null) return defaults;
            string text;
            try {text=new System.Text.UTF8Encoding(false,true).GetString(bytes);}
            catch(System.Text.DecoderFallbackException) {
                configReadOnly=true;
                text=System.Text.Encoding.UTF8.GetString(bytes);
            }
            if(text.IndexOf('\0')>=0) configReadOnly=true;
            return text.TrimStart('\uFEFF').Replace("\r","").Split('\n');
        } catch(IOException) {configReadOnly=true;}
        catch(UnauthorizedAccessException) {configReadOnly=true;}
        return defaults;
    }
    readonly string config=Path.Combine(Meter.Home,"widget.txt");
    readonly Timer saveTimer=new Timer {Interval=300};
    readonly Timer refreshTimer=new Timer();
    readonly Stopwatch cooldown=new Stopwatch();
    readonly ToolStripItem refreshMenu;
    int reads;
    readonly Timer poll=new Timer {Interval=180000};
    readonly Timer clock=new Timer {Interval=30000};
    readonly Timer animation=new Timer {Interval=16};
    readonly Stopwatch elapsed=new Stopwatch();
    readonly NotifyIcon tray=new NotifyIcon();
    readonly Icon meterIcon=Icon.ExtractAssociatedIcon(typeof(Widget).Assembly.Location);
    readonly ContextMenuStrip menu=new ContextMenuStrip();
    readonly ToolTip hints=new ToolTip();
    readonly Panel viewport=new Panel {AutoScroll=true};
    readonly Canvas body=new Canvas(), slider=new Canvas();
    readonly Button metric=new Button(),mode=new Button(),refresh=new Button(),more=new Button();
    readonly Label logo=new Label(),updated=new Label(),interval=new Label();
    readonly List<KeyValuePair<Rectangle,string>> tips=new List<KeyValuePair<Rectangle,string>>();
    readonly Font small=new Font("Segoe UI",8.25f),normal=new Font("Segoe UI",9),
        bold=new Font("Segoe UI Semibold",9),heading=new Font("Segoe UI Semibold",10.5f),
        icon=new Font("Segoe UI Symbol",12),arrow=new Font("Segoe UI Symbol",9);
    static readonly Color surface=Gray(28),muted=Gray(179),white=Gray(227);
    bool mini,used,ready,dragging;
    int transparency;
    float dpi;
    double weight,from;
    Process settings;
    Point dragOrigin;
    string lastTip;

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    internal static void RunWidget() {
        bool first;
        using(var guard=new System.Threading.Mutex(true,@"Local\AiMeterWidget",out first)) {
            if(!first) return;
            using(var self=Process.GetCurrentProcess()) Meter.LowerPriority(self);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using(var widget=new Widget()) Application.Run(widget);
        }
    }
    protected override bool ShowWithoutActivation {get {return true;}}
    static Color Gray(int v) {return Color.FromArgb(v,v,v);}
    int D(double v) {return (int)Math.Round(v*dpi);}
    static GraphicsPath Round(Rectangle r,int radius) {
        var p=new GraphicsPath();
        int d=Math.Min(radius*2,Math.Min(r.Width,r.Height));
        if(d<2) {p.AddRectangle(r);return p;}
        p.AddArc(r.Left,r.Top,d,d,180,90);
        p.AddArc(r.Right-d,r.Top,d,d,270,90);
        p.AddArc(r.Right-d,r.Bottom-d,d,d,0,90);
        p.AddArc(r.Left,r.Bottom-d,d,d,90,90);
        p.CloseFigure();
        return p;
    }
    static void Box(Graphics g,Rectangle r,Color color,int radius) {
        if(r.Width<1 || r.Height<1) return;
        using(var path=Round(r,radius))
        using(var brush=new SolidBrush(color)) g.FillPath(brush,path);
    }
    static void TextAt(Graphics g,string s,Font font,Color color,Rectangle bounds,bool right=false) {
        TextRenderer.DrawText(g,s,font,bounds,color,TextFormatFlags.SingleLine|TextFormatFlags.NoPadding|
            TextFormatFlags.NoPrefix|TextFormatFlags.EndEllipsis|TextFormatFlags.VerticalCenter|
            (right?TextFormatFlags.Right:TextFormatFlags.Left));
    }
    void Link(Button b,string text,string hint,Font font,Action click) {
        b.Text=text;b.Font=font;b.ForeColor=white;b.FlatStyle=FlatStyle.Flat;
        b.FlatAppearance.BorderSize=0;b.FlatAppearance.MouseOverBackColor=Gray(64);
        b.Cursor=Cursors.Hand;b.AccessibleName=hint;hints.SetToolTip(b,hint);
        b.Click+=delegate {click();};
        Controls.Add(b);
    }
    Widget() {
        Text="AI Meter Widget";
        FormBorderStyle=FormBorderStyle.None;StartPosition=FormStartPosition.Manual;
        BackColor=surface;ShowInTaskbar=false;TopMost=true;DoubleBuffered=true;
        AutoScaleMode=AutoScaleMode.None;
        using(var g=CreateGraphics()) dpi=g.DpiX/96f;
        Directory.CreateDirectory(Meter.Home);
        var lines=LoadOptions();
        nativeOptions=lines.Where(line=>line.StartsWith("codexAlerts=",StringComparison.Ordinal) || line.StartsWith("interval.",StringComparison.Ordinal) ||
            line.StartsWith("collapsed.",StringComparison.Ordinal) || line.StartsWith("period.",StringComparison.Ordinal) || line.StartsWith("recent.",StringComparison.Ordinal) || line=="single" || line=="simple").ToArray();
        foreach(var k in Meter.Sources.Where(lines.Contains)) states[k]=new State();
        mini=lines.Contains("mini");used=lines.Contains("used");weight=used?1:0;
        var saved=lines.FirstOrDefault(s=>s.StartsWith("transparency="));
        if(saved!=null) int.TryParse(saved.Split('=')[1],out transparency);
        SetTransparency(transparency);
        var area=Screen.PrimaryScreen.WorkingArea;
        Location=new Point(area.Right-D(340),area.Top+D(24));
        double x,y;
        if(lines.Length>=2 && double.TryParse(lines[0],out x) && double.TryParse(lines[1],out y)
            && Math.Abs(x)<100000 && Math.Abs(y)<100000) Location=new Point(D(x),D(y));

        menu.Items.Add("설정",null,delegate {OpenSettings();});
        refreshMenu=menu.Items.Add("새로 고침",null,delegate {ManualRefresh();});
        menu.Items.Add("트레이로 숨기기",null,delegate {Hide();});
        menu.Items.Add("종료",null,delegate {Close();});
        ContextMenuStrip=menu;
        logo.Text=Text;logo.Font=small;
        interval.Text="3분마다";updated.Font=new Font("Segoe UI",7.5f);
        hints.SetToolTip(interval,"자동 새로 고침 간격");
        hints.SetToolTip(updated,"최근 조회 시각");
        foreach(var label in new[]{logo,interval,updated}) {
            label.TextAlign=ContentAlignment.MiddleLeft;label.ForeColor=muted;
            if(label==interval) label.Font=small;
            Controls.Add(label);
        }
        Link(metric,"","표시 기준",small,delegate {SetMetric(!used);});
        Link(mode,"","보기 전환",arrow,Toggle);
        Link(more,"⋯","메뉴",icon,delegate {menu.Show(more,new Point(0,more.Height));});
        Link(refresh,"↻","새로 고침",icon,ManualRefresh);
        saveTimer.Tick+=delegate {Save();};
        refreshTimer.Tick+=delegate {RefreshStatus();};
        refresh.Paint+=delegate(object sender,PaintEventArgs e) {
            if(reads==0 || states.Count==0) return;
            var g=e.Graphics;
            g.SmoothingMode=SmoothingMode.AntiAlias;
            using(var pen=new Pen(white,D(2)))
                g.DrawArc(pen,(refresh.Width-D(12))/2,(refresh.Height-D(12))/2,D(12),D(12),
                    (Environment.TickCount/100%8)*45,260);
        };
        foreach(Control c in new Control[]{this,logo}) {
            c.MouseDown+=delegate(object s,MouseEventArgs e) {
                if(e.Button!=MouseButtons.Left || PointToClient(MousePosition).Y>D(36)) return;
                if(e.Clicks==2) {Toggle();return;}
                dragOrigin=PointToClient(MousePosition);
                dragging=Capture=true;
            };
        }
        MouseMove+=delegate {
            if(dragging && Capture && MouseButtons==MouseButtons.Left)
                Location=new Point(MousePosition.X-dragOrigin.X,MousePosition.Y-dragOrigin.Y);
        };
        MouseUp+=delegate(object s,MouseEventArgs e) {
            if(dragging && e.Button==MouseButtons.Left){dragging=Capture=false;KeepVisible();Save();}
        };
        slider.Cursor=Cursors.Hand;slider.AccessibleName="투명도";slider.AccessibleRole=AccessibleRole.Slider;
        slider.EnableKeyboard();
        slider.PreviewKeyDown+=(s,e)=>{if(e.KeyCode==Keys.Left || e.KeyCode==Keys.Right) e.IsInputKey=true;};
        slider.KeyDown+=(s,e)=>{
            if(e.KeyCode!=Keys.Left && e.KeyCode!=Keys.Right) return;
            SetTransparency(transparency+(e.KeyCode==Keys.Left?-1:1));DeferSave();e.Handled=true;
        };
        slider.Paint+=PaintSlider;
        slider.MouseDown+=(s,e)=>{if(e.Button==MouseButtons.Left) AdjustSlider(e.X);};
        slider.MouseMove+=(s,e)=>{if(e.Button==MouseButtons.Left && slider.Capture) AdjustSlider(e.X);};
        slider.MouseUp+=(s,e)=>{if(e.Button==MouseButtons.Left) Save();};
        Controls.Add(slider);
        viewport.Controls.Add(body);Controls.Add(viewport);
        body.Paint+=PaintCards;
        body.MouseMove+=(s,e)=>{
            string tip=tips.FirstOrDefault(t=>t.Key.Contains(e.Location)).Value;
            if(tip!=lastTip) hints.SetToolTip(body,lastTip=tip);
        };
        Icon=meterIcon;
        tray.Text=Text;tray.Icon=meterIcon;
        tray.MouseClick+=delegate {Show();Activate();};
        tray.Visible=true;
        if(configReadOnly) tray.ShowBalloonTip(5000,Text,"widget.txt 읽기 오류로 설정 저장을 중지했습니다. 원본 파일을 확인하세요.",ToolTipIcon.Warning);
        clock.Tick+=delegate {if(!mini) body.Invalidate();};
        poll.Tick+=delegate {UpdateAll();};
        animation.Tick+=delegate {
            double t=Math.Min(1,elapsed.Elapsed.TotalMilliseconds/420);
            weight=(used?1:0)+(from-(used?1:0))*Math.Pow(1-t,3);
            if(t>=1) animation.Stop();
            body.Invalidate();
        };
        ready=true;
        LayoutWidget();
    }
    protected override void OnVisibleChanged(EventArgs e) {
        base.OnVisibleChanged(e);
        if(!ready) return;
        if(!Visible) {clock.Stop();poll.Stop();refreshTimer.Stop();return;}
        RefreshStatus();
        body.Invalidate();
        foreach(var pair in states.ToArray())
            if((DateTime.Now-pair.Value.Queried).TotalMilliseconds>=poll.Interval) Refresh(pair.Key);
        poll.Start();clock.Start();
    }
    protected override void OnFormClosed(FormClosedEventArgs e) {
        FlushSave();saveTimer.Dispose();
        ready=false;
        tray.Dispose();meterIcon.Dispose();refreshTimer.Dispose();animation.Dispose();poll.Dispose();clock.Dispose();hints.Dispose();menu.Dispose();
        if(settings!=null) settings.Dispose();
        base.OnFormClosed(e);
    }
    void KeepVisible() {
        var area=Screen.FromControl(this).WorkingArea;
        Left=Math.Max(area.Left,Math.Min(Left,area.Right-Width));
        Top=Math.Max(area.Top,Math.Min(Top,area.Bottom-Height));
    }
    void SetTransparency(int n) {
        transparency=Math.Max(0,Math.Min(n,80));
        Opacity=1-transparency/100d;
        slider.AccessibleDescription=transparency+"%";
        hints.SetToolTip(slider,"위젯 투명도 "+transparency+"%");
        slider.Invalidate();
    }
    void AdjustSlider(int x) {
        SetTransparency((int)Math.Round(80d*(x-D(5))/(slider.Width-D(10))));
    }
    void PaintSlider(object sender,PaintEventArgs e) {
        var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
        int width=slider.Width-D(10),y=slider.Height/2;
        Box(g,new Rectangle(D(5),y-D(1),width,D(3)),Gray(97),D(2));
        Box(g,new Rectangle(width*transparency/80,y-D(4),D(9),D(9)),Gray(208),D(5));
    }
    void MetricLabel() {
        string label=used?"사용률":"잔여율", hint=used?"잔여율로 전환":"사용률로 전환";
        metric.Enabled=states.Count>0;
        metric.Text=label+" ⇄";
        metric.AccessibleName=metric.Enabled?label+" · "+hint:label;
        hints.SetToolTip(metric,metric.Enabled?hint:"");
    }
    void SetMetric(bool showUsed) {
        if(used==showUsed || states.Count==0) return;
        used=showUsed;MetricLabel();from=weight;
        if(SystemInformation.IsMenuAnimationEnabled) {elapsed.Restart();animation.Start();}
        else {animation.Stop();weight=used?1:0;body.Invalidate();}
        Save();
    }
    void Toggle() {mini=!mini;LayoutWidget();Save();}
    void DeferSave() {saveTimer.Stop();saveTimer.Start();}
    void FlushSave() {if(saveTimer.Enabled) Save();}
    void Save() {
        saveTimer.Stop();
        if(configReadOnly) return;
        var lines=new List<string>{(Left/dpi).ToString(),(Top/dpi).ToString(),"transparency="+transparency};
        lines.AddRange(states.Keys);
        lines.AddRange(nativeOptions);
        if(mini) lines.Add("mini");
        if(used) lines.Add("used");
        try {
            string temp=config+".tmp";
            var replacement=System.Text.Encoding.UTF8.GetBytes(String.Join(Environment.NewLine,lines)+Environment.NewLine);
            File.WriteAllBytes(temp,replacement);
            var current=ReadConfig();
            if(current==null?savedConfig!=null:savedConfig==null || !current.SequenceEqual(savedConfig)) {
                configReadOnly=true;
                File.Delete(temp);
                tray.ShowBalloonTip(5000,Text,"외부에서 widget.txt가 변경되어 저장을 중지했습니다. 파일을 확인한 뒤 다시 실행하세요.",ToolTipIcon.Warning);
                return;
            }
            if(current!=null) File.Replace(temp,config,null);
            else File.Move(temp,config);
            savedConfig=replacement;
        } catch(Exception e) {
            if(!(e is IOException || e is UnauthorizedAccessException)) throw;
            tray.ShowBalloonTip(4000,Text,"설정을 저장하지 못했습니다. "+e.Message,ToolTipIcon.Warning);
        }
    }

    void OpenSettings() {
        if(settings!=null) return;
        string args;
        using(var self=Process.GetCurrentProcess())
            args="--settings "+self.Id+" "+Handle.ToInt64()+" transparency="+transparency+(used?" used":"");
        foreach(string key in states.Keys) args+=" \""+key+"\"";
        var child=new Process {StartInfo=new ProcessStartInfo(typeof(Widget).Assembly.Location,args) {
            UseShellExecute=false,RedirectStandardOutput=true,CreateNoWindow=true
        }};
        // Coalesce slider events queued before the UI thread gets its next turn.
        int pendingLevel=-1;
        child.OutputDataReceived+=(s,e)=>{
            if(!ready || IsDisposed) return;
            int level=0;
            bool isSlider=e.Data!=null && Settings.TryTransparency(e.Data,out level);
            if(isSlider && System.Threading.Interlocked.Exchange(ref pendingLevel,level)>=0) return;
            try { BeginInvoke(new Action(delegate {
                if(!ready) return;
                if(isSlider) {
                    SetTransparency(System.Threading.Interlocked.Exchange(ref pendingLevel,-1));
                    DeferSave();
                    return;
                }
                if(e.Data==null) {
                    FlushSave();Enabled=true;settings=null;child.Dispose();Activate();return;
                }
                if(e.Data=="used" || e.Data=="remaining") {SetMetric(e.Data=="used");return;}
                if(e.Data.Length<2) return;
                string key=e.Data.Substring(1);
                if(!Meter.Sources.Contains(key)) return;
                if(e.Data[0]=='+') {states[key]=new State();Refresh(key);}
                else if(e.Data[0]=='-') states.Remove(key);
                RefreshStatus();
                LayoutWidget();Save();
            })); } catch(InvalidOperationException) {}
        };
        try {
            child.Start();settings=child;Enabled=false;child.BeginOutputReadLine();
        } catch(System.ComponentModel.Win32Exception) {
            child.Dispose();Enabled=true;settings=null;
            MessageBox.Show(this,"설정 창을 열 수 없습니다.",Text);
        }
    }
    int WaitMilliseconds() {
        return cooldown.IsRunning?(int)Math.Max(0L,5000L-cooldown.ElapsedMilliseconds):0;
    }
    void RefreshStatus() {
        if(!ready || !Visible) return;
        int wait=WaitMilliseconds();
        bool connected=states.Count>0;
        bool busy=connected && reads>0,available=connected && !busy && wait==0;
        refresh.Enabled=connected;
        refreshMenu.Enabled=available;
        refresh.Cursor=available?Cursors.Hand:Cursors.Default;
        refresh.ForeColor=available?white:Gray(105);
        refresh.Text=busy?"":"↻";
        string hint=!connected?"":busy?"조회 중…":available?"새로 고침":((wait+999)/1000)+"초 후 새로고침 가능";
        if(hints.GetToolTip(refresh)!=hint) hints.SetToolTip(refresh,hint);
        refresh.Invalidate();
        if(!connected || available) refreshTimer.Stop();
        else {
            refreshTimer.Interval=busy?100:(wait-1)%1000+1;
            refreshTimer.Start();
        }
    }
    void ManualRefresh() {
        if(states.Count>0 && reads==0 && WaitMilliseconds()==0) UpdateAll();
    }
    void UpdateAll() {
        if(!Visible || states.Values.Any(s=>s.Busy)) return;
        foreach(string key in states.Keys.ToArray()) Refresh(key);
    }
    async void Refresh(string key) {
        State st=states[key];
        if(st.Busy) return;
        st.Busy=true;
        reads++;
        RefreshStatus();
        body.Invalidate();
        bool acquired=false;
        try {
            if(key=="Codex" || key=="Antigravity") {
                await cliSlot.WaitAsync();
                acquired=true;
                State current;
                if(!Visible || !states.TryGetValue(key,out current) || current!=st) return;
            }
            DateTime time=DateTime.Now;
            var rows=await Task.Run(()=>Meter.Read(key,out time));
            if(key=="Codex" && rows.Any(row=>row.Snapshot) && (time>DateTime.Now || time<=st.Updated))
                throw new InvalidDataException("더 새로운 세션 기록 없음");
            st.Rows=rows;
            st.Updated=time;
            st.Queried=DateTime.Now;
            st.Error=null;
        } catch(InvalidDataException ex) {st.Error=ex.Message;}
        catch(System.Net.WebException) {st.Error="API 키·네트워크 확인";}
        catch(Exception) {st.Error="조회 실패 · 설치 및 응답 형식 확인";}
        finally {
            if(acquired) cliSlot.Release();
            st.Busy=false;
            if(--reads==0) cooldown.Restart();
            RefreshStatus();
            if(ready && Visible) LayoutWidget();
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

    int CardHeight(State state) {
        return (mini?31:39)+(state.Error==null?0:16)+state.Rows.Count*(mini?19:23)
            +state.Rows.Select(m=>m.Group).Distinct().Count(s=>!String.IsNullOrEmpty(s))*22;
    }
    DateTime latest;
    void LayoutWidget() {
        SuspendLayout();
        latest=states.Values.Select(s=>s.Queried).DefaultIfEmpty().Max();
        updated.Text=latest==default(DateTime)?"":latest.ToString(latest.Date==DateTime.Today?"HH:mm":"MM/dd HH:mm");
        int width=D(mini?260:316);
        int content=states.Count==0?D(35):states.Values.Sum(s=>D(CardHeight(s))+D(7));
        int visible=Math.Min(content,(int)(Screen.FromControl(this).WorkingArea.Height*.72));
        int height=D(74)+visible;
        if(Width!=width || Height!=height || Region==null) {
            ClientSize=new Size(width,height);
            var old=Region;
            using(var path=Round(ClientRectangle,D(17))) Region=new Region(path);
            if(old!=null) old.Dispose();
        }
        KeepVisible();
        MetricLabel();
        logo.SetBounds(D(15),D(9),D(98),D(26));
        metric.SetBounds(D(113),D(9),D(66),D(26));
        mode.Text=mini?"↗":"↙";
        mode.AccessibleName=mini?"기본 보기로 확대":"미니 보기로 축소";
        hints.SetToolTip(mode,mode.AccessibleName);
        mode.SetBounds(width-D(78),D(9),D(32),D(26));
        more.SetBounds(width-D(46),D(9),D(32),D(26));
        int y=height-D(33);
        slider.SetBounds(D(17),y,D(mini?83:110),D(24));
        refresh.SetBounds(width-D(42),y-D(2),D(30),D(28));
        int timeWidth=D(updated.Text.Length>5?68:37);
        updated.SetBounds(refresh.Left-timeWidth,y,timeWidth,D(24));
        interval.SetBounds(updated.Left-D(49),y,D(49),D(24));
        viewport.SetBounds(D(15),D(36),width-D(30),visible);
        body.Size=new Size(viewport.Width-(content>visible?SystemInformation.VerticalScrollBarWidth:0),content);
        ResumeLayout(true);
        body.Invalidate();
    }
    void PaintCards(object sender,PaintEventArgs e) {
        var g=e.Graphics;
        g.SmoothingMode=SmoothingMode.AntiAlias;
        tips.Clear();
        var summary=new List<string>();
        int y=0,w=body.Width;
        if(states.Count==0) TextAt(g,"설정에서 AI를 연결하세요.",normal,muted,body.ClientRectangle);
        foreach(string key in Meter.Sources.Where(states.ContainsKey)) {
            var state=states[key];
            summary.Add(key);
            if(state.Error!=null) summary.Add(state.Error);
            int h=D(CardHeight(state));
            y+=D(7);
            Box(g,new Rectangle(0,y,w,h),Gray(43),D(10));
            int x=D(10),inner=w-2*x;
            int top=y+D(mini?6:10);
            var head=new Rectangle(x,top,inner,D(19));
            TextAt(g,key,heading,white,head);
            string status=state.Rows.Any(r=>r.Snapshot)?"세션 기록":"";
            if(state.Updated!=default(DateTime)) {
                tips.Add(new KeyValuePair<Rectangle,string>(head,"데이터 시각  "+state.Updated.ToString("yyyy-MM-dd HH:mm")));
                if((latest-state.Updated).TotalMilliseconds>=poll.Interval)
                    status=(status+" "+state.Updated.ToString(state.Updated.Date==DateTime.Today?"HH:mm":"MM/dd HH:mm")).Trim();
            }
            TextAt(g,state.Busy?"조회 중…":status,small,muted,new Rectangle(x+D(97),top,inner-D(97),D(19)),true);
            top+=D(19);
            if(state.Error!=null) {
                string error=state.Error+(state.Rows.Count>0?" · 이전 값":"");
                TextAt(g,error,small,Color.FromArgb(255,175,131),new Rectangle(x,top,inner,D(16)));
                top+=D(16);
            }
            foreach(var group in state.Rows.GroupBy(m=>m.Group)) {
                if(!String.IsNullOrEmpty(group.Key)) {
                    summary.Add(group.Key);
                    top+=D(6);
                    var sub=new Rectangle(x,top,inner,D(16));
                    TextAt(g,group.Key,normal,Gray(203),sub);
                    tips.Add(new KeyValuePair<Rectangle,string>(sub,group.Key));
                    top+=D(16);
                }
                foreach(var m in group.OrderBy(m=>m.Label=="5시간"?0:1)) {
                    top+=D(mini?3:7);
                    var line=new Rectangle(x,top,inner,D(16));
                    DrawRow(g,m,line);
                    if(!animation.Enabled) summary.Add(m.Label+" "+(m.Remaining.HasValue?
                        Percent(used?100-m.Remaining.Value:m.Remaining.Value)+" "+Until(m.Reset):m.Amount));
                    top+=D(16);
                }
            }
            y+=h;
        }
        if(!animation.Enabled) body.AccessibleName=String.Join("  ",summary);
    }
    static string Percent(double pct) {return (pct>0 && pct<.01?"<0.01":pct.ToString("0.##"))+"%";}
    void DrawRow(Graphics g,Meter m,Rectangle line) {
        int y=line.Y,h=line.Height;
        TextAt(g,m.Label,normal,muted,new Rectangle(line.X,y,D(46),h));
        if(!m.Remaining.HasValue) {TextAt(g,m.Amount,bold,Color.White,line,true);return;}
        double left=m.Remaining.Value,pct=left*(1-weight)+(100-left)*weight;
        var color=left<=10?Color.FromArgb(255,153,153):left<=30?Color.FromArgb(255,208,138):Gray(213);
        string percent=Percent(pct);
        TextAt(g,percent,bold,left<=30?color:Color.White,line,true);
        int end=line.Right-D(57);
        if(!mini) {
            end-=D(82);
            TextAt(g,Until(m.Reset),small,m.Reset.HasValue?white:muted,new Rectangle(end,y,D(82),h),true);
        }
        var rail=new Rectangle(line.X+D(48),y+D(6),end-line.X-D(48),D(5));
        Box(g,rail,Gray(80),D(3));
        rail.Width=(int)Math.Round(rail.Width*pct/100);
        Box(g,rail,color,D(3));
        tips.Add(new KeyValuePair<Rectangle,string>(line,m.Reset.HasValue?
            "한도 초기화까지 "+Until(m.Reset)+"  ·  "+m.Reset.Value.LocalDateTime.ToString("yyyy-MM-dd HH:mm"):"초기화 정보 없음"));
    }
}
