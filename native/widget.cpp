#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <wtsapi32.h>
#include <cstdio>
#include <climits>
#include "model.h"
#include "child.h"
#include "activity.h"

namespace {
constexpr UINT Tray=WM_APP+1;
enum Timer {Poll=1, Clock, Motion, ReadPipe};
enum Action {Settings=1, Refresh, Hide, Exit};
constexpr COLORREF bg=RGB(28,28,28),card=RGB(43,43,43),muted=RGB(179,179,179),
    white=RGB(227,227,227),bright=RGB(255,255,255),gray=RGB(213,213,213);
constexpr int header=36,footer=38;
HWND win,tip;
NOTIFYICONDATAW tray{};
TOOLINFOW tipInfo{};
wstring tipText,config,helper;
UINT taskbarCreated;
HFONT fonts[6]{};
int dpi=96,width,height,viewHeight,scroll=0,maxScroll=0;
int px(int n) {return MulDiv(n,dpi,96);}
int unit(int n) {return MulDiv(n,96,dpi);}
int transparency=0;
bool mini=false,used=false,sliding=false,testing=false;
int startX=INT_MIN,startY=INT_MIN;
double weight=0,from=0;
ULONGLONG motionStart=0;
bool moving=false;
PauseState schedule;
Child worker,dialog;
std::array<Source,6> sources={Source(L"Codex"),Source(L"Antigravity"),Source(L"Claude Code"),
                             Source(L"OpenRouter"),Source(L"DeepSeek"),Source(L"Custom")};
int current=-1;
std::array<ProviderPlan,6> plans{};
FileWatch watches[3];
bool localRead=false,manual=false;
time_t lastQuery=0;
UINT pending=0;
bool discard=false,readingAgy=false;
wstring modulePath() {
    wchar_t path[32768];
    GetModuleFileNameW(nullptr,path,32768);
    return path;
}
wstring env(const wchar_t* key) {
    wchar_t buf[32768];
    auto n=GetEnvironmentVariableW(key,buf,32768);
    return n && n<32768?buf:L"";
}
void load() {
    auto dir=env(L"LOCALAPPDATA")+L"\\AiMeter";
    CreateDirectoryW(dir.c_str(),nullptr);
    config=dir+L"\\widget.txt";
    auto exe=modulePath();
    helper=exe.substr(0,exe.find_last_of(L'\\')+1)+L"AiMeter.Forms.exe";
    auto file=_wfopen(config.c_str(),L"rb");
    if(!file) {sources[0].selected=sources[1].selected=true;return;}
    char buf[8192];
    size_t n=fread(buf,1,sizeof(buf),file);
    fclose(file);
    auto text=decodeUtf8(std::string(buf,n));
    if(!text.empty() && text.front()==0xfeff) text.erase(0,1);
    auto lines=split(text,L'\n');
    for(auto& line:lines) {
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        if(line==L"mini") mini=true;
        if(line==L"used") used=true;
        if(line.find(L"transparency=")==0) transparency=std::clamp(_wtoi(line.c_str()+13),0,80);
        for(auto& s:sources) if(line==s.name) s.selected=true;
    }
    if(lines.size()>=2) {
        startX=_wtoi(lines[0].c_str());
        startY=_wtoi(lines[1].c_str());
    }
    weight=used?1:0;
}
void save() {
    if(testing) return;
    RECT r;
    GetWindowRect(win,&r);
    auto temp=config+L".tmp";
    auto file=_wfopen(temp.c_str(),L"wb");
    if(!file) return;
    fprintf(file,"%d\r\n%d\r\ntransparency=%d\r\n",unit(r.left),unit(r.top),transparency);
    for(auto& s:sources) if(s.selected) fprintf(file,"%ls\r\n",s.name.c_str());
    if(mini) fputs("mini\r\n",file);
    if(used) fputs("used\r\n",file);
    bool ok=!ferror(file);
    if(fclose(file)==0 && ok) MoveFileExW(temp.c_str(),config.c_str(),MOVEFILE_REPLACE_EXISTING);
}
void makeFonts() {
    const int sizes[]={11,12,12,14,16,12};
    for(int i=0;i<6;i++) {
        if(fonts[i]) DeleteObject(fonts[i]);
        fonts[i]=CreateFontW(-px(sizes[i]),0,0,0,i==2||i==3?600:400,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH,i>=4?L"Segoe UI Symbol":L"Segoe UI");
    }
}
struct Line {
    const Row* row;
    int y;
    wstring countdown;
};
struct Hit {RECT bounds;wstring hint;};
vector<Line> lines;
vector<Hit> hits;
struct Buffer {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
    int w=0,h=0;
    void reset() {
        if(dc) {SelectObject(dc,previous);DeleteObject(bitmap);DeleteDC(dc);}
        dc=nullptr;
    }
    void init(HDC target) {
        if(dc && w==px(width) && h==px(height)) return;
        reset();
        w=px(width);h=px(height);
        dc=CreateCompatibleDC(target);
        bitmap=CreateCompatibleBitmap(target,w,h);
        previous=SelectObject(dc,bitmap);
        SetBkMode(dc,TRANSPARENT);
        SelectObject(dc,GetStockObject(DC_BRUSH));
        SelectObject(dc,GetStockObject(NULL_PEN));
    }
} buffer;
void box(int x,int y,int w,int h,COLORREF color,int radius=0) {
    if(w<=0 || h<=0) return;
    auto dc=buffer.dc;
    SetDCBrushColor(dc,color);
    RECT r{px(x),px(y),px(x+w),px(y+h)};
    if(radius) RoundRect(dc,r.left,r.top,r.right+1,r.bottom+1,px(radius*2),px(radius*2));
    else FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
void label(const wchar_t* s,int x,int y,int w,int h,int font=1,COLORREF color=white,UINT align=DT_LEFT) {
    RECT r{px(x),px(y),px(x+w),px(y+h)};
    SelectObject(buffer.dc,fonts[font]);
    SetTextColor(buffer.dc,color);
    DrawTextW(buffer.dc,s,-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|align);
}
int cardSize(const Source& source) {
    int h=(mini?31:39)+(source.error.empty()?0:16);
    wstring group;
    for(auto& r:source.rows) {
        if(group!=r.group && !r.group.empty()) h+=22;
        group=r.group;
        h+=mini?19:23;
    }
    return h;
}
void invalidate() {InvalidateRect(win,nullptr,FALSE);}
void layout(bool first=false) {
    lines.clear();hits.clear();
    RECT old;
    GetWindowRect(win,&old);
    int x=old.left,y=old.top;
    if(first && startX!=INT_MIN) {x=px(startX);y=px(startY);}
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    GetMonitorInfoW(MonitorFromPoint({x,y},MONITOR_DEFAULTTONEAREST),&info);
    RECT area=info.rcWork;
    width=mini?260:316;
    int total=0;
    for(auto& s:sources) if(s.selected) total+=7+cardSize(s);
    if(!total) total=35;
    viewHeight=min(total,unit((area.bottom-area.top)*72/100));
    maxScroll=total-viewHeight;
    scroll=std::clamp(scroll,0,maxScroll);
    height=header+viewHeight+footer;
    if(first && startX==INT_MIN) {x=area.right-px(width+24);y=area.top+px(24);}
    x=max<int>(area.left,min<int>(x,area.right-px(width)));
    y=max<int>(area.top,min<int>(y,area.bottom-px(height)));
    if(old.right-old.left!=px(width) || old.bottom-old.top!=px(height)) {
        SetWindowPos(win,nullptr,x,y,px(width),px(height),SWP_NOACTIVATE|SWP_NOZORDER);
        SetWindowRgn(win,CreateRoundRectRgn(0,0,px(width)+1,px(height)+1,px(32),px(32)),TRUE);
    } else if(first || old.left!=x || old.top!=y)
        SetWindowPos(win,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    invalidate();
}

// Animation reuses the backing bitmap, font handles and stack buffers.
void paintValue(const Line& l) {
    const Row& r=*l.row;
    double n=r.left*(1-weight)+(100-r.left)*weight;
    auto color=r.left<=10?RGB(255,153,153):r.left<=30?RGB(255,208,138):gray;
    int end=width-82-(mini?0:82),len=end-73;
    box(73,l.y,len,16,card);
    box(73,l.y+6,len,5,RGB(80,80,80),3);
    box(73,l.y+6,int(std::round(len*n/100)),5,color,3);
    wchar_t value[24];
    int parts=int(std::round(n*100));
    if(n>0 && n<.01) wcscpy(value,L"<0.01%");
    else if(parts%100==0) swprintf(value,24,L"%d%%",parts/100);
    else if(parts%10==0) swprintf(value,24,L"%d.%d%%",parts/100,parts/10%10);
    else swprintf(value,24,L"%d.%02d%%",parts/100,parts%100);
    box(width-81,l.y,56,16,card);
    label(value,width-81,l.y,56,16,2,r.left<=30?color:bright,DT_RIGHT);
}
void paintAll() {
    lines.clear();hits.clear();
    box(0,0,width,height,bg);
    label(L"AI Meter",15,8,56,26,2,muted);
    label(used?L"사용률":L"잔여율",76,8,36,26,0,white);
    label(L"⇄",113,8,16,26,5);
    label(mini?L"↗":L"↙",width-78,8,32,26,5,white,DT_CENTER);
    label(L"⋯",width-46,8,32,26,4,white,DT_CENTER);
    int bottom=height-21,rail=mini?46:75;
    box(21,bottom-1,rail,3,RGB(97,97,97),2);
    box(17+rail*transparency/80,bottom-4,9,9,gray,5);
    label((to_wstring(transparency)+L"%").c_str(),rail+26,bottom-10,32,20,0,muted,DT_RIGHT);
    int interval=15;
    for(size_t i=0;i<sources.size();i++) if(sources[i].selected) {
        auto& p=plans[i];
        interval=min(interval,p.signal?3:p.watching && sources[i].error.empty()?15:p.fallback.minutes());
    }
    label((to_wstring(interval)+L"분마다").c_str(),width-135,bottom-10,50,20,0,muted,DT_RIGHT);
    label(localTime(lastQuery).c_str(),width-79,bottom-10,35,20,0,muted,DT_RIGHT);
    label(L"↻",width-42,bottom-13,30,26,4,white,DT_CENTER);
    int saved=SaveDC(buffer.dc);
    IntersectClipRect(buffer.dc,0,px(header),px(width),px(header+viewHeight));
    int y=header-scroll;
    auto now=time(nullptr);
    for(size_t i=0;i<sources.size();i++) {
        auto& s=sources[i];
        if(!s.selected) continue;
        int h=cardSize(s);
        y+=7;
        if(y+h<header || y>header+viewHeight) {y+=h;continue;}
        box(15,y,width-30,h,card,10);
        int top=y+(mini?6:10);
        label(s.name.c_str(),25,top,108,19,3);
        wstring status=!s.rows.empty() && s.rows.front().snapshot?L"세션 기록 ":L"";
        if(s.dataTime && lastQuery-s.dataTime>=180) status+=localTime(s.dataTime);
        if(current==int(i) || (pending & (1u<<i))) status=L"조회 중…";
        label(status.c_str(),131,top,width-156,19,0,muted,DT_RIGHT);
        if(s.dataTime) {
            wstring detail=L"데이터 시각  "+localTime(s.dataTime,true);
            if(plans[i].watching) detail+=L"  ·  활동 감지 중";
            if(plans[i].due()) detail+=L"  ·  다음 조회 "+localTime(plans[i].due());
            hits.push_back({{25,top,width-25,top+19},detail});
        }
        top+=19;
        if(!s.error.empty()) {
            label((s.error+(s.rows.empty()?L"":L" · 이전 값")).c_str(),25,top,width-50,16,0,RGB(255,175,131));
            top+=16;
        }
        wstring group;
        for(auto& r:s.rows) {
            if(group!=r.group && !r.group.empty()) {
                label(r.group.c_str(),25,top+6,width-50,16,1,RGB(203,203,203));
                top+=22;
            }
            group=r.group;
            top+=mini?3:7;
            label(r.label.c_str(),25,top,46,16,1,muted);
            if(r.left<0) label(r.amount.c_str(),76,top,width-101,16,2,bright,DT_RIGHT);
            else if(top+16>header && top<header+viewHeight) {
                lines.push_back({&r,top,until(r.reset,now)});
                paintValue(lines.back());
                if(!mini) label(lines.back().countdown.c_str(),width-164,top,82,16,0,r.reset?white:muted,DT_RIGHT);
            }
            top+=16;
        }
        y+=h;
    }
    if(y==header) label(L"⋯ → 설정에서 AI를 연결하세요",16,header+7,width-32,20,1,muted);
    if(maxScroll) box(width-10,header+scroll*(viewHeight-24)/maxScroll,3,24,muted,2);
    RestoreDC(buffer.dc,saved);
}

void setOpacity(int n) {
    transparency=std::clamp(n,0,80);
    SetLayeredWindowAttributes(win,0,BYTE((100-transparency)*255/100),LWA_ALPHA);
    invalidate();
}
void setUsed(bool next) {
    if(next==used) return;
    used=next;
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    if(enabled && !lines.empty()) {
        moving=true;from=weight;motionStart=GetTickCount64();
        SetTimer(win,Motion,16,nullptr);
    } else {moving=false;KillTimer(win,Motion);weight=used?1:0;}
    invalidate();save();
}
void animate() {
    double t=min(1.,double(GetTickCount64()-motionStart)/420.);
    double target=used?1:0;
    weight=target+(from-target)*(1-t)*(1-t)*(1-t);
    if(t>=1) {KillTimer(win,Motion);moving=false;}
    if(!buffer.dc || lines.empty() || GetUpdateRect(win,nullptr,FALSE)) {invalidate();return;}
    int saved=SaveDC(buffer.dc);
    IntersectClipRect(buffer.dc,0,px(header),px(width),px(header+viewHeight));
    HDC dc=GetDC(win);
    for(auto& l:lines) {
        paintValue(l);
        int y=px(max(header,l.y)),end=px(min(header+viewHeight,l.y+16));
        BitBlt(dc,px(73),y,px(width-97),end-y,buffer.dc,px(73),y,SRCCOPY);
    }
    ReleaseDC(win,dc);
    RestoreDC(buffer.dc,saved);
}
void armClock() {
    KillTimer(win,Clock);
    if(schedule.paused() || mini) return;
    time_t now=time(nullptr),wait=LLONG_MAX;
    for(auto& line:lines) {
        auto d=line.row->reset-now;
        if(d>0) wait=min(wait,d<60?d:d%(d>=86400?3600:60)+1);
    }
    if(wait!=LLONG_MAX) SetTimer(win,Clock,UINT(wait*1000),nullptr);
}
void beginPoll(bool force=true);
void updateWatches() {
    if(testing) return;
    bool enabled=!schedule.paused();
    if(enabled && sources[0].selected) {
        auto home=env(L"CODEX_HOME");
        if(home.empty()) home=env(L"USERPROFILE")+L"\\.codex";
        plans[0].watching=watches[0].start(home+L"\\sessions",FileWatch::Sessions);
    } else watches[0].stop();
    if(enabled && sources[1].selected) {
        auto home=env(L"USERPROFILE")+L"\\.gemini\\antigravity-cli";
        plans[1].watching=watches[1].start(home,FileWatch::History);
        watches[2].start(home+L"\\conversations",FileWatch::Conversations);
    } else {watches[1].stop();watches[2].stop();}
}
void armPoll() {
    KillTimer(win,Poll);
    if(schedule.paused() || testing || current>=0) return;
    time_t next=LLONG_MAX;
    for(size_t i=0;i<sources.size();i++) if(sources[i].selected) next=min(next,plans[i].due());
    if(next==LLONG_MAX) return;
    auto wait=next-time(nullptr);
    if(wait<=0) beginPoll(false);
    else SetTimer(win,Poll,UINT(min<time_t>(wait,900)*1000),nullptr);
}
void onActivity(int index) {
    bool hit=watches[index].consume();
    int i=index==0?0:1;
    auto now=time(nullptr);
    if(!watches[index].io.hEvent && index<2) plans[i].watching=false;
    if(!hit || schedule.paused() || !sources[i].selected || current==i || (pending&(1u<<i))) return;
    // agy usage can touch its databases on shutdown. Ignore its own notifications.
    if(index==2 && now-plans[i].lastAttempt<10) return;
    if(plans[i].activity(now)) {armPoll();invalidate();}
}
void finishSource(int i,bool changed,bool direct) {
    time_t now=time(nullptr),reset=0;
    auto& s=sources[i];
    for(auto& r:s.rows)
        if(r.reset>now && (!reset || r.reset<reset)) reset=r.reset;
    plans[i].finish(now,changed,!s.error.empty(),direct,reset);
}
// agy has the largest working set. Let it exit before loading the managed parser.
bool startAgy() {
    auto dirs=split(env(L"PATH"),L';');
    dirs.push_back(env(L"LOCALAPPDATA")+L"\\agy\\bin");
    auto cwd=env(L"LOCALAPPDATA")+L"\\AiMeter";
    for(auto& dir:dirs) {
        if(dir.size()>=2 && dir.front()==L'"' && dir.back()==L'"') dir=dir.substr(1,dir.size()-2);
        if(dir.size()<3 || dir[1]!=L':' || (dir[2]!=L'\\' && dir[2]!=L'/')) continue;
        auto exe=dir+L"\\agy.exe";
        if(GetFileAttributesW(exe.c_str())!=INVALID_FILE_ATTRIBUTES)
            return worker.start(exe,L"usage --json",{},cwd.c_str());
    }
    return false;
}
void nextSource() {
    current=-1;
    if(schedule.paused() && pending) return;
    for(size_t i=0;i<sources.size();i++) {
        if(!(pending&(1u<<i))) continue;
        pending&=~(1u<<i);
        auto& source=sources[i];
        if(!source.selected) continue;
        localRead=i==0 && !manual && plans[i].signal && time(nullptr)<plans[i].fallback.due &&
            !source.rows.empty() && source.error.empty();
        readingAgy=source.name==L"Antigravity" && startAgy();
        if(!readingAgy && !worker.start(helper,localRead?L"--read snapshot":L"--read \""+source.name+L"\"")) {
            source.error=L"AiMeter.Forms.exe 실행 실패";
            finishSource(int(i),true,true);layout();continue;
        }
        current=int(i);
        discard=false;
        SetTimer(win,ReadPipe,100,nullptr);
        invalidate();
        return;
    }
    manual=false;
    armPoll();
    invalidate();
}
void beginPoll(bool force) {
    if(testing || schedule.paused() || current>=0) return;
    KillTimer(win,Poll);
    manual=force;
    for(size_t i=0;i<sources.size();i++)
        if(sources[i].selected && (force || plans[i].due()<=time(nullptr))) pending|=1u<<i;
    if(pending) nextSource();
}
void pauseOrResume() {
    updateWatches();
    if(schedule.paused()) {
        KillTimer(win,Poll);KillTimer(win,Clock);KillTimer(win,Motion);
        moving=false;weight=used?1:0;
    } else {
        for(auto& plan:plans) if(plan.watching && time(nullptr)-plan.lastAttempt>=180)
            plan.fallback.due=0;
        invalidate();
        if(pending && current<0 && !testing) nextSource();
        else armPoll();
    }
}
void settingsChanged(const wstring& command) {
    if(command==L"used" || command==L"remaining") {setUsed(command==L"used");return;}
    if(command.empty() || (command[0]!=L'+' && command[0]!=L'-')) return;
    for(size_t i=0;i<sources.size();i++) {
        auto& s=sources[i];
        if(s.name!=command.substr(1)) continue;
        s.selected=command[0]==L'+';
        if(s.selected) pending|=1u<<i;
        else {
            pending&=~(1u<<i);
            if(current==int(i)) discard=true;
            s.rows.clear();s.error.clear();s.queried=s.dataTime=0;
        }
        lastQuery=0;
        for(auto& item:sources) lastQuery=max(lastQuery,item.queried);
        layout();save();
        plans[i]={};
        updateWatches();
        if(current<0 && pending && !testing) nextSource();
        else armPoll();
        break;
    }
}
void readChildren() {
    if(worker.process) {
        if(worker.collect()) {
            if(readingAgy && !discard) {
                readingAgy=false;
                auto raw=std::move(worker.bytes);
                worker.close();
                if(schedule.paused()) {
                    pending|=1u<<current;
                    current=-1;
                    if(!dialog.process) KillTimer(win,ReadPipe);
                    return;
                }
                if(!worker.overflow && !raw.empty() && worker.start(helper,L"--read --agy-json",std::move(raw))) return;
                worker.bytes="error\tagy 로그인·연결 확인";
            }
            if(!discard) {
                auto& source=sources[current];
                auto message=worker.overflow?L"":decodeUtf8(worker.bytes);
                if(localRead) {
                    Source candidate(L"Codex");
                    candidate.accept(message,time(nullptr));
                    if(!freshSnapshot(source,candidate,time(nullptr))) {
                        worker.close();
                        localRead=false;
                        plans[current].lastActivityRead=time(nullptr);
                        plans[current].signal=0;
                        pending|=1u<<current;
                        nextSource();
                        if(!dialog.process && !worker.process) KillTimer(win,ReadPipe);
                        return;
                    }
                }
                bool changed=source.accept(message,time(nullptr));
                finishSource(current,changed,!localRead);
                lastQuery=max(source.queried,lastQuery);
            }
            worker.close();
            layout();nextSource();
        } else if(GetTickCount64()-worker.started>45000) {
            TerminateProcess(worker.process,1);
        }
    }
    if(dialog.process) {
        bool done=dialog.collect();
        for(;;) {
            auto end=dialog.bytes.find('\n');
            if(end==std::string::npos) break;
            auto cmd=decodeUtf8(dialog.bytes.substr(0,end));
            if(!cmd.empty() && cmd.back()==L'\r') cmd.pop_back();
            settingsChanged(cmd);
            dialog.bytes.erase(0,end+1);
        }
        if(done) {dialog.close();EnableWindow(win,TRUE);}
    }
    if(!dialog.process && !worker.process) KillTimer(win,ReadPipe);
}
void openSettings() {
    if(dialog.process) return;
    auto args=L"--settings "+to_wstring(GetCurrentProcessId())+L" "+to_wstring(INT_PTR(win))+L" --native";
    if(used) args+=L" used";
    for(auto& s:sources) if(s.selected) args+=L" \""+s.name+L"\"";
    if(dialog.start(helper,args)) {
        EnableWindow(win,FALSE);
        SetTimer(win,ReadPipe,100,nullptr);
    } else MessageBoxW(win,L"AiMeter.Forms.exe 파일을 확인하세요.",L"AI Meter",MB_ICONWARNING);
}
void hide() {
    schedule.hidden=true;pauseOrResume();ShowWindow(win,SW_HIDE);
    lines.clear();hits.clear();buffer.reset();
}
void restore() {
    schedule.hidden=false;ShowWindow(win,SW_SHOWNOACTIVATE);pauseOrResume();
}
void popup() {
    auto menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,Settings,L"설정");
    AppendMenuW(menu,MF_STRING,Refresh,L"새로 고침");
    AppendMenuW(menu,MF_STRING,Hide,L"트레이로 숨기기");
    AppendMenuW(menu,MF_STRING,Exit,L"종료");
    POINT pt;GetCursorPos(&pt);
    SetForegroundWindow(win);
    int chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,win,nullptr);
    DestroyMenu(menu);
    if(chosen) SendMessageW(win,WM_COMMAND,chosen,0);
}
wstring hint(int x,int y) {
    if(y<header) {
        if(x>=width-46) return L"메뉴";
        if(x>=width-78) return mini?L"기본 보기로 확대":L"미니 보기로 축소";
        if(x>=69 && x<136) return used?L"잔여율로 전환":L"사용률로 전환";
    } else if(y>=height-footer) {
        if(x>=width-42) return L"새로 고침";
        if(x>=width-82) return L"최근 조회 시각";
        if(x>=width-135) return L"AI별 자동 조회 · 활동 감지 시 앞당김";
        return L"위젯 투명도 (0~80%)";
    } else {
        for(auto& l:lines) if(y>=l.y && y<l.y+16) {
            auto reset=l.row->reset;
            return reset?L"한도 초기화까지 "+until(reset,time(nullptr))+L"  ·  "+localTime(reset,true):L"초기화 정보 없음";
        }
        for(auto& h:hits) if(PtInRect(&h.bounds,{x,y})) return h.hint;
    }
    return {};
}
void mouseMove(int x,int y) {
    if(sliding) {setOpacity(MulDiv(x-21,80,mini?46:75));return;}
    auto next=hint(x,y);
    if(next!=tipText) {
        tipText=next;
        tipInfo.lpszText=tipText.data();
        SendMessageW(tip,TTM_UPDATETIPTEXTW,0,LPARAM(&tipInfo));
    }
    if((y<header && ((x>=69 && x<136) || x>=width-78)) ||
        (y>=height-footer && (x>=width-42 || x<(mini?75:104))))
        SetCursor(LoadCursorW(nullptr,IDC_HAND));
}
void toggle() {mini=!mini;scroll=0;layout();save();}
void click(int x,int y,bool twice) {
    if(y<header) {
        if(x>=width-46) popup();
        else if(x>=width-78) toggle();
        else if(x>=69 && x<136) setUsed(!used);
        else if(twice) toggle();
        else {ReleaseCapture();SendMessageW(win,WM_NCLBUTTONDOWN,HTCAPTION,GetMessagePos());}
    } else if(y>=height-footer) {
        if(x>=width-42) beginPoll();
        else if(x>=13 && x<(mini?75:104)) {sliding=true;SetCapture(win);mouseMove(x,y);}
    }
}

LRESULT CALLBACK proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    if(message==taskbarCreated && taskbarCreated) {Shell_NotifyIconW(NIM_ADD,&tray);return 0;}
    switch(message) {
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        auto dc=BeginPaint(hwnd,&ps);
        if(width && height) {
            buffer.init(dc);
            paintAll();
            BitBlt(dc,0,0,buffer.w,buffer.h,buffer.dc,0,0,SRCCOPY);
            armClock();
        }
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        if(width && height) {
            buffer.init((HDC)wp);paintAll();
            BitBlt((HDC)wp,0,0,buffer.w,buffer.h,buffer.dc,0,0,SRCCOPY);
        }
        return 0;
    case WM_TIMER:
        if(wp==ReadPipe) readChildren();
        if(wp==Motion && moving) animate();
        if(wp==Poll) armPoll();
        if(wp==Clock) {
            auto now=time(nullptr);
            bool dirty=false;
            for(auto& l:lines) if(l.countdown!=until(l.row->reset,now)) {dirty=true;break;}
            if(dirty) invalidate();else armClock();
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if(wp==WTS_SESSION_LOCK || wp==WTS_SESSION_UNLOCK) {
            schedule.locked=wp==WTS_SESSION_LOCK;pauseOrResume();
        }
        return 0;
    case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND || wp==PBT_APMRESUMEAUTOMATIC || wp==PBT_APMRESUMESUSPEND) {
            schedule.suspended=wp==PBT_APMSUSPEND;pauseOrResume();
        }
        return TRUE;
    case WM_COMMAND:
        switch(LOWORD(wp)) {
        case Settings:openSettings();break;
        case Refresh:beginPoll();break;
        case Hide:hide();break;
        case Exit:DestroyWindow(hwnd);break;
        }
        return 0;
    case WM_KEYDOWN:
        if(wp==VK_F5) beginPoll();
        if(wp==VK_LEFT || wp==VK_RIGHT) {setOpacity(transparency+(wp==VK_LEFT?-1:1));save();}
        if(wp=='M') toggle();
        if(wp==VK_SPACE) setUsed(!used);
        if(wp==VK_APPS) popup();
        return 0;
    case WM_MOUSEMOVE:mouseMove(unit(GET_X_LPARAM(lp)),unit(GET_Y_LPARAM(lp)));return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        click(unit(GET_X_LPARAM(lp)),unit(GET_Y_LPARAM(lp)),message==WM_LBUTTONDBLCLK);
        return 0;
    case WM_LBUTTONUP:
        if(sliding) {sliding=false;ReleaseCapture();save();}
        return 0;
    case WM_CAPTURECHANGED:sliding=false;return 0;
    case WM_RBUTTONUP:popup();return 0;
    case WM_MOUSEWHEEL:
        if(maxScroll) {
            scroll=std::clamp(scroll-GET_WHEEL_DELTA_WPARAM(wp)*48/WHEEL_DELTA,0,maxScroll);
            invalidate();
        }
        return 0;
    case WM_EXITSIZEMOVE:layout();save();return 0;
    case WM_DISPLAYCHANGE:if(win) layout();return 0;
    case Tray:
        if(lp==WM_LBUTTONUP || lp==WM_RBUTTONUP) restore();
        return 0;
    case WM_DESTROY:
        WTSUnRegisterSessionNotification(hwnd);
        Shell_NotifyIconW(NIM_DELETE,&tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
void sample() {
    for(auto& s:sources) s.selected=false;
    mini=used=false;weight=0;transparency=0;
    lastQuery=time(nullptr);
    sources[0].selected=sources[1].selected=true;
    sources[0].rows={{L"",L"주간",L"",93,lastQuery+546000}};
    sources[1].rows={{L"Gemini Models",L"5시간",L"",100,lastQuery+17000},
                     {L"Gemini Models",L"주간",L"",0.44,lastQuery+21300},
                     {L"Claude and GPT models",L"5시간",L"",100},
                     {L"Claude and GPT models",L"주간",L"",100}};
}
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR args,int) {
    testing=wstring(args).find(L"--preview")!=wstring::npos;
    HANDLE mutex=CreateMutexW(nullptr,TRUE,testing?L"Local\\AiMeterPreview":L"Local\\AiMeterWidget");
    if(!mutex || GetLastError()==ERROR_ALREADY_EXISTS) return testing?2:0;
    SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
    SetProcessDPIAware();
    auto dc=GetDC(nullptr);dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(nullptr,dc);
    load();
    if(testing) sample();
    makeFonts();
    WNDCLASSW cls{};
    cls.hInstance=app;cls.lpfnWndProc=proc;cls.style=CS_DBLCLKS;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.lpszClassName=L"AiMeterNative";
    if(!RegisterClassW(&cls)) return GetLastError();
    win=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_LAYERED,cls.lpszClassName,
        testing?L"AI Meter preview":L"AI Meter",WS_POPUP,0,0,1,1,nullptr,nullptr,app,nullptr);
    if(!win) return GetLastError();
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&init);
    tip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,win,nullptr,app,nullptr);
    tipInfo.cbSize=sizeof(tipInfo);tipInfo.hwnd=win;
    tipInfo.uFlags=TTF_SUBCLASS|TTF_IDISHWND;tipInfo.uId=UINT_PTR(win);
    tipInfo.lpszText=tipText.data();
    SendMessageW(tip,TTM_ADDTOOLW,0,LPARAM(&tipInfo));
    tray.cbSize=sizeof(tray);tray.hWnd=win;tray.uID=1;
    tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;tray.uCallbackMessage=Tray;
    tray.hIcon=LoadIconW(nullptr,IDI_INFORMATION);
    wcscpy(tray.szTip,L"AI Meter");
    Shell_NotifyIconW(NIM_ADD,&tray);
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    WTSRegisterSessionNotification(win,NOTIFY_FOR_THIS_SESSION);
    setOpacity(transparency);layout(true);
    ShowWindow(win,SW_SHOWNOACTIVATE);
    updateWatches();
    armPoll();
    MSG msg{};
    bool running=true;
    while(running) {
        HANDLE events[3];int ids[3];DWORD count=0;
        for(int i=0;i<3;i++) if(watches[i].io.hEvent) {
            ids[count]=i;events[count++]=watches[i].io.hEvent;
        }
        auto result=MsgWaitForMultipleObjectsEx(count,events,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(result==WAIT_FAILED) break;
        if(result<count) onActivity(ids[result]);
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if(msg.message==WM_QUIT) {running=false;break;}
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    buffer.reset();
    for(auto f:fonts) DeleteObject(f);
    CloseHandle(mutex);
    return 0;
}
