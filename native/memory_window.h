#pragma once
// Included in the widget's UI namespace. This window has its own paint surface.
// It shares the widget timer and never launches an additional measurement process.
namespace MemoryPanel {
constexpr int w=480,h=518;
constexpr int spans[]={5,15,60};
constexpr int plotX=87,plotY=142,plotW=354,plotH=110;
constexpr Series rows[]={WidgetRam,CodexRam,ClaudeRam,AgyRam,CopilotRam};
int span=1,series=WidgetRam,hoverX=-1;
COLORREF blue() {return light?RGB(37,85,179):RGB(125,181,255);}
COLORREF tint() {return light?RGB(222,235,255):RGB(42,61,87);}
struct Canvas {
    HDC dc;
    void rect(int x,int y,int width,int height,COLORREF fill,int radius=0) {
        SetDCBrushColor(dc,fill);
        RoundRect(dc,px(x),px(y),px(x+width)+1,px(y+height)+1,px(radius*2),px(radius*2));
    }
    void text(const wstring& word,int x,int y,int width,int height,COLORREF color,int font=1,UINT align=DT_LEFT) {
        RECT area{px(x),px(y),px(x+width),px(y+height)};
        SelectObject(dc,fonts[font]);
        SetTextColor(dc,color);
        DrawTextW(dc,word.c_str(),-1,&area,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|align);
    }
};
wstring amount(ULONGLONG value) {return value==missingBytes?L"—":memorySize(value);}
wstring tickLabel(ULONGLONG value,ULONGLONG range) {
    if(range>=GiB || value<GiB) return amount(value);
    return to_wstring((value+MiB/2)/MiB)+L" MB";
}
void draw(Canvas c) {
    auto& p=colors();
    c.rect(0,0,w,h,p.background);
    if(history.empty()) {c.text(L"측정을 기다리는 중",20,20,w-40,32,p.text);return;}
    auto& last=history.back();
    for(int i=0;i<3;++i) {
        int x=18+i*150;
        c.rect(x,16,144,62,i==series?tint():p.card,10);
        c.text(seriesNames[i],x+13,22,119,20,i==series?blue():p.muted,2);
        c.text(amount(last.bytes[i]),x+13,42,119,28,p.strong,7);
    }
    c.rect(18,90,w-36,199,p.card,12);
    c.text(wstring(seriesNames[series])+L"  ·  사용 추이",33,101,230,25,p.strong,3);
    for(int i=0;i<3;++i) {
        int x=294+51*i;
        if(span==i) c.rect(x,101,49,25,tint(),7);
        c.text(to_wstring(spans[i])+L"분",x,101,49,25,span==i?blue():p.muted,2,DT_CENTER);
    }
    ULONGLONG duration=spans[span]*60000ULL,lo=missingBytes,hi=0;
    for(auto& s:history) if(last.at-s.at<=duration && s.bytes[series]!=missingBytes) {
        lo=min(lo,s.bytes[series]);hi=max(hi,s.bytes[series]);
    }
    if(lo==missingBytes) lo=0;
    auto pad=max(MiB,(hi-lo)/8);
    lo=lo>pad?lo-pad:0;hi+=pad;
    for(int i=0;i<=2;i++) {
        int y=plotY+plotH*i/2;
        c.rect(plotX,y,plotW,1,p.rail);
        auto n=hi-(hi-lo)*i/2;
        c.text(tickLabel(n,hi-lo),20,y-9,61,18,p.muted,6,DT_RIGHT);
    }
    auto pen=CreatePen(PS_SOLID,px(2),blue());
    auto saved=SelectObject(c.dc,pen);
    ULONGLONG prev=0;
    int closest=INT_MAX,mark=0;
    const MemorySample* hit=nullptr;
    for(auto& s:history) {
        auto age=last.at-s.at;
        if(age>duration || s.bytes[series]==missingBytes) {prev=0;continue;}
        int x=plotX+plotW-int(age*plotW/duration);
        int y=plotY+int(double(hi-s.bytes[series])*plotH/(hi-lo));
        if(prev && s.at-prev<=8000) LineTo(c.dc,px(x),px(y));
        else MoveToEx(c.dc,px(x),px(y),nullptr);
        if(!prev || s.at-prev>8000 || s.at==last.at) {
            SetDCBrushColor(c.dc,blue());
            Ellipse(c.dc,px(x-2),px(y-2),px(x+2),px(y+2));
        }
        if(hoverX>=0 && abs(hoverX-x)<closest) {closest=abs(hoverX-x);hit=&s;mark=x;}
        prev=s.at;
    }
    SelectObject(c.dc,saved);
    DeleteObject(pen);
    c.text(to_wstring(spans[span])+L"분 전",plotX,259,70,20,p.muted,6);
    c.text(L"현재",plotX+plotW-45,259,45,20,p.muted,6,DT_RIGHT);
    if(hit && closest<=max(4,int(5000*plotW/duration))) {
        c.rect(mark,plotY,1,plotH,blue());
        auto age=(last.at-hit->at)/1000;
        c.text(to_wstring(age/60)+L"분 "+to_wstring(age%60)+L"초 전   "+amount(hit->bytes[series]),154,258,216,22,blue(),2,DT_CENTER);
    } else if(lo==0 && hi==MiB && last.bytes[series]==missingBytes)
        c.text(L"측정할 수 없습니다",plotX,plotY+36,plotW,38,p.text,2,DT_CENTER);
    c.text(L"프로그램별 사용량",22,297,205,24,p.strong,3);
    c.text(L"AI 전체에서 차지하는 비율",225,297,231,24,p.muted,6,DT_RIGHT);
    auto sum=last.bytes[AllAI];
    for(int i=0;i<5;i++) {
        int y=325+30*i;
        auto id=rows[i];
        auto n=last.bytes[id];
        c.rect(18,y,444,28,id==series?tint():p.card,6);
        c.text(seriesNames[id],31,y,111,28,id==series?blue():p.text,2);
        c.rect(150,y+12,121,4,p.rail,2);
        bool valid=sum!=missingBytes && sum && n!=missingBytes && n;
        double share=valid?100.0*n/sum:0;
        if(valid) c.rect(150,y+12,max(1,int(share*1.21)),4,blue(),2);
        wchar_t pct[24];percent(pct,share);
        c.text(valid?pct:L"—",277,y,62,28,p.muted,8,DT_RIGHT);
        c.text(valid?amount(n):L"—",342,y,106,28,p.strong,2,DT_RIGHT);
    }
    c.text(testing?L"미리보기 · 모의 사용량":last.approximate?L"일부 값은 근삿값입니다.  ·  일반 Node.js와 브라우저 제외":
           L"5초마다 갱신  ·  일반 Node.js와 브라우저 제외  ·  미측정 구간은 공백",20,480,w-40,25,p.muted,6);
}
Buffer surface;
PanelScale scaling;
void paint(HDC target) {
    PanelScale::Paint context(scaling,surface);
    surface.init(target,w,h);
    draw({surface.dc});
    BitBlt(target,0,0,px(w),px(h),surface.dc,0,0,SRCCOPY);
}
LRESULT CALLBACK procedure(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_DPICHANGED:scaling.resize(hwnd,wp,lp);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        paint(BeginPaint(hwnd,&ps));
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINT:
        if(lp&PRF_NONCLIENT) break;
        if(!(lp&PRF_CLIENT)) return 0;
        [[fallthrough]];
    case WM_PRINTCLIENT:paint((HDC)wp);return 0;
    case WM_LBUTTONDOWN:{
        int x=scaling.logical(GET_X_LPARAM(lp)),y=scaling.logical(GET_Y_LPARAM(lp));
        if(y>=16 && y<78 && x>=18 && x<462) series=(x-18)/150;
        if(y>=101 && y<126 && x>=294 && x<447) span=(x-294)/51;
        if(y>=325 && y<475 && x>=18 && x<462) series=rows[(y-325)/30];
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    }
    case WM_MOUSEMOVE:case WM_MOUSELEAVE:{
        int x=scaling.logical(GET_X_LPARAM(lp)),y=scaling.logical(GET_Y_LPARAM(lp));
        int next=(msg==WM_MOUSEMOVE && x>=plotX && x<=plotX+plotW && y>=plotY && y<=plotY+plotH)?x:-1;
        if(next!=hoverX) {
            if(hoverX<0) {
                TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
                TrackMouseEvent(&tracking);
            }
            hoverX=next;InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE) {DestroyWindow(hwnd);return 0;}
        if(wp==VK_LEFT || wp==VK_RIGHT) span=(span+(wp==VK_LEFT?2:1))%3;
        else if(wp==VK_UP || wp==VK_DOWN) series=(series+(wp==VK_UP?SeriesCount-1:1))%SeriesCount;
        else break;
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_DESTROY:
        surface.reset();
        scaling.reset();
        memoryWindow=nullptr;hoverX=-1;
        if(!IsWindowVisible(win) || !memoryHeight()) KillTimer(win,MemoryTimer);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}
void openMemoryWindow() {
    if(memoryWindow) {
        ShowWindow(memoryWindow,SW_RESTORE);SetForegroundWindow(memoryWindow);return;
    }
    auto app=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance=app;cls.lpfnWndProc=MemoryPanel::procedure;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.lpszClassName=testing?L"AiMeterMemoryPreview":L"AiMeterMemory";
    cls.hIcon=plainIcon;
    if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
    RECT rect{0,0,px(MemoryPanel::w),px(MemoryPanel::h)};
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    MemoryPanel::scaling.adjust(rect,style);
    MONITORINFO monitor{sizeof(MONITORINFO),{},{},0};
    GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&monitor);
    auto& area=monitor.rcWork;
    int w=rect.right-rect.left,h=rect.bottom-rect.top;
    MemoryPanel::series=memoryScope==MemoryScope::Off?AllAI:int(memoryScope)-1;
    memoryWindow=CreateWindowExW(0,cls.lpszClassName,L"AI Meter Widget · 메모리",style,
        (area.left+area.right-w)/2,max<LONG>(area.top,(area.top+area.bottom-h)/2),
        w,h,nullptr,nullptr,app,nullptr);
    if(!memoryWindow) return;
    syncMemory();
    // STARTF_USESHOWWINDOW may override the first show for an overlapped window.
    ShowWindow(memoryWindow,SW_SHOW);
    if(!IsWindowVisible(memoryWindow)) ShowWindow(memoryWindow,SW_SHOWNORMAL);
    UpdateWindow(memoryWindow);
    SetForegroundWindow(memoryWindow);
}
