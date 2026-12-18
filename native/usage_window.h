#pragma once
// Included after memory_window.h to reuse its DPI-aware canvas and palette.
namespace UsagePanel {
HWND window=nullptr;
Buffer surface;
PanelScale scaling;
constexpr int w=640,h=474,pageSize=5;
int mode=0,page=0,hover=-1;
wstring selectedUnit=L"%",path;
bool storageError=false;

// A civil hour index keeps local midnight boundaries even across DST changes.
int hourAt(time_t stamp) {
    tm local{};
    if(localtime_s(&local,&stamp)) return -1;
    return int(_mkgmtime(&local)/3600);
}
struct Reading {time_t stamp;double value;};
using Hours=std::map<int,Reading>;
using SeriesMap=std::map<wstring,Hours>;
struct History {
    std::map<wstring,SeriesMap> units;
    bool add(const wstring& unit,const wstring& name,time_t stamp,double value,int today) {
        int hour=hourAt(stamp);
        if(hour<0 || hour/24<today-27 || hour/24>today || !std::isfinite(value) ||
           std::abs(value)>1e15 || (unit==L"%" && (value<0 || value>100))) return false;
        auto& point=units[unit][name][hour];
        if(point.stamp>stamp) return false;
        bool changed=!point.stamp || point.value!=value;
        point={stamp,value};
        return changed;
    }
    bool collect(const Source& source,time_t now) {
        if(!source.error.empty() || source.dataTime<=0 || source.dataTime>now) return false;
        bool changed=false;
        for(auto& row:source.rows) {
            wstring name=source.name+L" · "+(row.group.empty()?L"":row.group+L" · ")+row.label;
            if(name.find_first_of(L"\t\r\n")!=wstring::npos) continue;
            wstring unit=L"%";
            double value=100-row.left;
            if(row.left<0) {
                auto amount=row.amount;
                if(amount.empty()) continue;
                if(amount.front()==L'$') {unit=L"USD";amount.erase(0,1);}
                else {
                    auto space=amount.rfind(L' ');
                    if(space==wstring::npos) continue;
                    unit=amount.substr(space+1);
                    if(unit==L"credits") amount.erase(std::remove(amount.begin(),amount.end(),L','),amount.end());
                    else if(unit.size()!=3 || unit.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ")!=wstring::npos) continue;
                    amount.resize(amount.rfind(L' '));
                }
                wchar_t* end=nullptr;
                value=wcstod(amount.c_str(),&end);
                if(amount.empty() || *end) continue;
            }
            changed|=add(unit,name,source.dataTime,value,hourAt(now)/24);
        }
        return changed;
    }
    bool prune(int today) {
        bool changed=false;
        for(auto u=units.begin();u!=units.end();) {
            auto& series=u->second;
            for(auto s=series.begin();s!=series.end();) {
                auto& hours=s->second;
                auto first=hours.lower_bound((today-27)*24);
                changed|=first!=hours.begin();
                hours.erase(hours.begin(),first);
                if(hours.empty()) s=series.erase(s);else ++s;
            }
            if(series.empty()) u=units.erase(u);else ++u;
        }
        return changed;
    }
    bool saveTo(const wstring& file) const {
        auto tmp=file+L".tmp";
        auto f=_wfopen(tmp.c_str(),L"wb");
        if(!f) return false;
        for(auto& u:units) for(auto& s:u.second) {
            auto key=u.first+L"\t"+s.first;
            std::string bytes(key.size()*4,0);
            int n=WideCharToMultiByte(CP_UTF8,0,key.data(),int(key.size()),bytes.data(),int(bytes.size()),nullptr,nullptr);
            bytes.resize(n);
            for(auto& item:s.second)
                fprintf(f,"%lld\t%.17g\t%s\n",(long long)item.second.stamp,item.second.value,bytes.c_str());
        }
        bool ok=!ferror(f);
        if(fclose(f)==0 && ok && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING)) return true;
        DeleteFileW(tmp.c_str());
        return false;
    }
    bool loadFrom(const wstring& file,time_t now) {
        std::optional<std::string> bytes;
        if(!readBytes(file,bytes)) return false;
        if(!bytes) return true;
        int today=hourAt(now)/24;
        for(auto& line:split(decodeUtf8(*bytes),L'\n')) {
            auto fields=split(line,L'\t');
            if(fields.size()!=4 || fields[2].empty() || fields[3].empty()) continue;
            wchar_t* end=nullptr;
            time_t stamp=wcstoll(fields[0].c_str(),&end,10);
            if(*end || stamp<=0 || stamp>now) continue;
            double value=wcstod(fields[1].c_str(),&end);
            if(!*end && !fields[1].empty()) add(fields[2],fields[3],stamp,value,today);
        }
        return true;
    }
} historyData;
bool readable=true;
void initialize() {
    auto now=time(nullptr);
    if(testing) {
        for(int i=0;i<28*24;++i) {
            if(i%17==6) continue;
            for(int j=0;j<2;++j) {
                Source mock(j?L"Claude Code":L"Codex");
                mock.dataTime=now-i*3600;
                mock.rows={{L"",L"5시간",L"",double((i*9+j*32)%100)},
                           {L"",L"주간",L"",double((i/2+j*23)%85)}};
                historyData.collect(mock,now);
            }
            historyData.add(L"USD",L"OpenRouter · 잔액",now-i*3600,12+i*.04,hourAt(now)/24);
        }
        return;
    }
    path=env(L"LOCALAPPDATA")+L"\\AiMeter\\usage-v1.tsv";
    readable=historyData.loadFrom(path,now);
    storageError=!readable;
}
void record(const Source& source,time_t now) {
    if(testing) return;
    bool changed=historyData.prune(hourAt(now)/24);
    changed|=historyData.collect(source,now);
    if((changed || storageError) && readable) storageError=!historyData.saveTo(path);
    if(window) InvalidateRect(window,nullptr,FALSE);
}

constexpr int counts[]={24,7,4,24};
constexpr const wchar_t* tabs[]={L"24시간",L"일간",L"주간",L"시간대별"};
struct Bucket {double value=0;int count=0;};
using Plot=std::array<Bucket,24>;
Plot summarize(const Hours& hours,int span,int now) {
    Plot result{};
    for(auto& entry:hours) {
        int hour=entry.first,days=now/24-hour/24;
        if(hour>now || days>=28) continue;
        int i=span==0?23-(now-hour):span==1?6-days:span==2?3-days/7:hour%24;
        if(i<0) continue;
        auto& b=result[i];
        ++b.count;
        // Chronological iteration leaves the last reading in each interval.
        if(span==3) b.value+=(entry.second.value-b.value)/b.count;
        else b.value=entry.second.value;
    }
    return result;
}
wstring tick(int span,int i,int now) {
    if(span==0 || span==3) return to_wstring(span==0?(now-23+i)%24:i)+L"시";
    time_t stamp=time_t(now/24-(span==1?6-i:27-7*i))*86400;
    tm date{};gmtime_s(&date,&stamp);
    return to_wstring(date.tm_mon+1)+L"/"+to_wstring(date.tm_mday)+(span==2?L"~":L"");
}
wstring format(double value) {
    wchar_t text[32];
    if(selectedUnit==L"%") {
        wchar_t pct[24];percent(pct,value);return pct;
    }
    swprintf(text,32,L"%.8g",value);
    return text;
}
constexpr int left=232,plotWidth=312;
int pages() {
    auto it=historyData.units.find(selectedUnit);
    return it==historyData.units.end()?1:max(1,(int(it->second.size())+pageSize-1)/pageSize);
}
void draw(MemoryPanel::Canvas c) {
    using MemoryPanel::blue;
    using MemoryPanel::tint;
    auto& p=colors();
    auto& units=historyData.units;
    c.rect(0,0,w,h,p.background);
    c.text(L"사용량 통계",20,12,140,32,p.strong,7);
    for(int i=0;i<4;++i) {
        int x=300+80*i;
        if(mode==i) c.rect(x,14,78,28,tint(),7);
        c.text(tabs[i],x,14,78,28,mode==i?blue():p.muted,2,DT_CENTER);
    }
    if(units.empty()) {
        c.text(storageError?L"기록 파일을 읽지 못했습니다.":L"첫 조회가 끝나면 사용량 추이가 표시됩니다.",10,200,w-20,40,p.text,3,DT_CENTER);
        return;
    }
    if(!units.count(selectedUnit)) selectedUnit=units.begin()->first;
    page=std::clamp(page,0,pages()-1);
    auto& series=units.at(selectedUnit);
    int now=hourAt(time(nullptr)),n=counts[mode],step=plotWidth/n;
    c.rect(18,54,190,30,p.button,8);
    wstring metric=selectedUnit==L"%"?L"한도 사용률 (%)":selectedUnit==L"credits"?L"월 사용 (credits)":L"잔액 ("+selectedUnit+L")";
    c.text(metric+(units.size()>1?L"   ›":L""),22,54,182,30,p.text,2,DT_CENTER);
    int focus=hover<0?(mode==3?now%24:-1):hover/step;
    for(int i=0;i<n;++i) {
        if(n==24 && i%4 && i!=23 && i!=focus) continue;
        if(focus>=0 && i!=focus && abs(i-focus)*step<42) continue;
        c.text(tick(mode,i,now),left+i*step+step/2-22,57,44,26,i==focus?blue():p.muted,0,DT_CENTER);
    }
    c.text(focus<0?L"최근값":tick(mode,focus,now),560,55,62,30,blue(),2,DT_RIGHT);
    double low=0,high=selectedUnit==L"%"?100:0;
    vector<Plot> plots;
    for(auto& item:series) {
        plots.push_back(summarize(item.second,mode,now));
        for(auto b:plots.back()) if(b.count) {low=min(low,b.value);high=max(high,b.value);}
    }
    if(high==low) high=1;
    int index=0;
    for(auto& item:series) {
        int row=index++-page*pageSize;
        if(row<0 || row>=pageSize) continue;
        int y=94+62*row;
        c.rect(16,y,w-32,56,p.card,9);
        auto sep=item.first.find(L" · ");
        c.text(item.first.substr(0,sep),29,y+6,192,22,p.strong,3);
        c.text(sep==wstring::npos?L"":item.first.substr(sep+3),29,y+28,192,20,p.muted,1);
        auto& plot=plots[index-1];
        int zero=y+8+int(40*high/(high-low));
        c.rect(left,zero,plotWidth,1,p.rail);
        wstring value=L"—";
        for(int i=0;i<n;++i) {
            auto b=plot[i];
            int x=left+i*step;
            if(i==focus) c.rect(x,y+4,step-1,48,tint(),3);
            if(!b.count) continue;
            int top=y+8+int(40*(high-b.value)/(high-low));
            c.rect(x+2,min(top,zero),step-4,max(2,abs(top-zero)),i==focus?p.strong:blue(),2);
            if(i==focus || focus<0) value=format(b.value);
        }
        c.text(value,548,y,65,56,p.strong,2,DT_RIGHT);
    }
    c.text(mode==3?L"최근 28일 · 시간대별 평균":mode==2?L"오늘까지 7일씩 · 구간별 마지막 값":L"구간별 마지막 값",20,405,390,27,p.text,2);
    c.text(storageError?L"기록 저장 실패 · 이번 실행 중에만 표시됩니다.":
        testing?L"미리보기 · 모의 사용량":L"빈칸은 미측정 · 막대에 마우스를 올리면 해당 값을 볼 수 있습니다.",
        20,433,580,24,storageError?p.warning:p.muted,1);
    if(pages()>1) {
        c.rect(492,406,128,26,p.button,7);
        c.text(L"‹      "+to_wstring(page+1)+L" / "+to_wstring(pages())+L"      ›",492,406,128,26,p.text,2,DT_CENTER);
    }
}
void paint(HDC dc) {
    PanelScale::Paint context(scaling,surface);
    surface.init(dc,w,h);
    draw({surface.dc});
    BitBlt(dc,0,0,px(w),px(h),surface.dc,0,0,SRCCOPY);
}
LRESULT CALLBACK procedure(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    int x=scaling.logical(GET_X_LPARAM(lp)),y=scaling.logical(GET_Y_LPARAM(lp));
    switch(msg) {
    case WM_DPICHANGED:scaling.resize(hwnd,wp,lp);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        paint(BeginPaint(hwnd,&ps));EndPaint(hwnd,&ps);return 0;
    }
    case WM_PRINTCLIENT:paint((HDC)wp);return 0;
    case WM_TIMER:InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_MOUSEMOVE:case WM_MOUSELEAVE:{
        int next=msg==WM_MOUSEMOVE && x>=left && x<left+plotWidth && y>=94 && y<401?x-left:-1;
        if(next!=hover) {
            if(hover<0) {
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
                TrackMouseEvent(&track);
            }
            hover=next;InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
        if(x>=300 && x<620 && y>=14 && y<42) mode=(x-300)/80;
        if(x>=18 && x<208 && y>=54 && y<84 && !historyData.units.empty()) {
            auto it=historyData.units.upper_bound(selectedUnit);
            selectedUnit=(it==historyData.units.end()?historyData.units.begin():it)->first;
            page=0;
        }
        if(y>=406 && y<432 && x>=492 && x<620) page=(page+pages()+(x<556?-1:1))%pages();
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE) {DestroyWindow(hwnd);return 0;}
        if(wp==VK_LEFT || wp==VK_RIGHT) mode=(mode+(wp==VK_LEFT?3:1))%4;
        else if(wp==VK_UP || wp==VK_DOWN) page=(page+pages()+(wp==VK_UP?-1:1))%pages();
        else break;
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_DESTROY:surface.reset();scaling.reset();window=nullptr;hover=-1;return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void open() {
    if(window) {ShowWindow(window,SW_RESTORE);SetForegroundWindow(window);return;}
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=procedure;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.hIcon=plainIcon;
    cls.lpszClassName=testing?L"AiMeterUsagePreview":L"AiMeterUsage";
    if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
    RECT rect{0,0,px(w),px(h)};
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    scaling.adjust(rect,style);
    MONITORINFO monitor{sizeof(MONITORINFO),{},{},0};
    GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&monitor);
    auto area=monitor.rcWork;
    int width=rect.right-rect.left,height=rect.bottom-rect.top;
    window=CreateWindowExW(0,cls.lpszClassName,L"AI Meter Widget · 사용량 통계",style,
        max<LONG>(area.left,(area.left+area.right-width)/2),max<LONG>(area.top,(area.top+area.bottom-height)/2),
        width,height,nullptr,nullptr,cls.hInstance,nullptr);
    if(!window) return;
    SetTimer(window,1,60000,nullptr);
    ShowWindow(window,SW_SHOW);
    if(!IsWindowVisible(window)) ShowWindow(window,SW_SHOWNORMAL);
    SetForegroundWindow(window);
}
}
