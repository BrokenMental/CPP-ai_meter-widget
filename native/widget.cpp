#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wtsapi32.h>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <climits>
#include "model.h"
#include "reset_alerts.h"
#include "child.h"
#include "activity.h"
#include "codex_status.h"
#include "memory.h"
#include "connectivity.h"
#include "rounded_window.h"

namespace {
constexpr UINT Tray=WM_APP+1,SettingsReady=WM_APP+2,PassThroughChanged=WM_APP+3,ConnectRequested=WM_APP+4,SoundChanged=WM_APP+5;
HICON meterIcon(HINSTANCE app,int size) {
    return static_cast<HICON>(LoadImageW(app,MAKEINTRESOURCEW(101),IMAGE_ICON,size,size,LR_SHARED));
}
enum Timer {Poll=1, Clock, Motion, ReadPipe, Cooldown, SaveConfig, ReadSettings, CheckWatches, ExpireAgy, CheckConsole, PulseTimer, FoldTasks, RestorePosition, MemoryTimer, PointerTimer, TaskClock, ResetTimer, CheckNetwork};
enum Action {Settings=1, Refresh, Hide, Exit, TogglePassThrough, ShowWidget, ConnectAi=8, MemoryView, UsageView, ToggleResets, ReleasePage};
ResetAlerts resetAlerts;
bool resetsEnabled=true;
void syncResets();
struct Palette {
    COLORREF background,card,muted,text,strong,accent,warning,critical,rail,button,group,error;
};
constexpr Palette darkPalette{
    RGB(28,28,28),RGB(43,43,43),RGB(179,179,179),RGB(227,227,227),RGB(255,255,255),
    RGB(213,213,213),RGB(255,208,138),RGB(255,153,153),RGB(80,80,80),RGB(65,65,65),
    RGB(203,203,203),RGB(255,175,131)};
constexpr Palette lightPalette{
    RGB(242,244,247),RGB(255,255,255),RGB(83,94,111),RGB(30,39,54),RGB(12,19,32),
    RGB(47,65,88),RGB(151,81,0),RGB(185,32,47),RGB(209,216,226),RGB(232,237,244),
    RGB(62,76,95),RGB(168,54,18)};
enum class Theme {System,Light,Dark};
Theme theme=Theme::Dark;
bool light=false;
bool systemLight() {
    DWORD value=0,size=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS && value!=0;
}
void applyTheme(Theme choice) {
    theme=choice;
    light=choice==Theme::System?systemLight():choice==Theme::Light;
}
const Palette& colors() {return light?lightPalette:darkPalette;}
constexpr int ringRadius=40;
constexpr int taskHeight=34,controlHeight=38;
int header=24,footer=controlHeight;
bool compactMini=false;
HWND win,tip;
NOTIFYICONDATAW tray{};
TOOLINFOW tipInfo{};
wstring tipText,config,helper;
UINT taskbarCreated;
constexpr int fontSizes[]={11,12,12,14,16,12,10,18,11,13,11,9};
HFONT fonts[std::size(fontSizes)]{};
int dpi=96,width,height,viewHeight,scroll=0,maxScroll=0;
int px(int n) {return MulDiv(n,dpi,96);}
int unit(int n) {return MulDiv(n,96,dpi);}
int transparency=0;
enum View {Full,Mini,Simple};
View view=Full;
View beforePass=Full;
bool startPassThrough=false;
int firstRing=0,ringLimit=0,wheelDelta=0;
bool used=false,sliding=false,testing=false;
constexpr int untilRead=-1;
int widgetPulse=untilRead,trayPulse=untilRead;
bool readPulseOption(const wstring& line) {
    for(int value:{0,5,10,30,untilRead}) {
        if(line==L"widgetPulse="+to_wstring(value)) {widgetPulse=value;return true;}
        if(line==L"trayPulse="+to_wstring(value)) {trayPulse=value;return true;}
    }
    return false;
}
// Logical coordinates chosen by the user survive temporary monitor loss at sign-in.
std::optional<POINT> preferredPosition;
wstring preferredDisplay;
POINT displayOffset{};
int systemDpi=96;
bool perMonitor=false,placing=false;
using MonitorDpi=HRESULT(WINAPI*)(HMONITOR,int,UINT*,UINT*);
MonitorDpi monitorDpi=nullptr;
void initScaling() {
    auto enable=reinterpret_cast<BOOL(WINAPI*)(HANDLE)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
    if(enable) {
        auto shcore=LoadLibraryExW(L"shcore.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(shcore) monitorDpi=reinterpret_cast<MonitorDpi>(GetProcAddress(shcore,"GetDpiForMonitor"));
        perMonitor=monitorDpi && enable(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
    if(!perMonitor) SetProcessDPIAware();
    auto dc=GetDC(nullptr);
    systemDpi=dpi=GetDeviceCaps(dc,LOGPIXELSX);
    ReleaseDC(nullptr,dc);
}
BOOL CALLBACK findDisplay(HMONITOR monitor,HDC,LPRECT,LPARAM data) {
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    if(GetMonitorInfoW(monitor,&info) && preferredDisplay==info.szDevice) {
        *reinterpret_cast<HMONITOR*>(data)=monitor;
        return FALSE;
    }
    return TRUE;
}
POINT restoreOffset(RECT area,POINT offset,int scale) {
    return {area.left+MulDiv(offset.x,scale,96),area.top+MulDiv(offset.y,scale,96)};
}
int taskLift=0; // Temporary vertical offset when the expanded list meets the work area edge.
double weight=0,from=0;
ULONGLONG motionStart=0;
bool moving=false;
PauseState schedule;
// Keep larger output buffers limited to short-lived usage queries.
Child worker{128*1024},dialog,registration,update;
bool updateAttempted=false;
wstring availableRelease;
std::array<Source,7> sources={Source(L"Codex"),Source(L"Antigravity"),Source(L"Claude Code"),
                             Source(L"OpenRouter"),Source(L"DeepSeek"),Source(L"Custom"),Source(L"GitHub Copilot")};
std::array<size_t,7> order={0,1,2,3,4,5,6};
// Browsing is temporary. Only observed activity changes the saved order.
bool single=false;
constexpr size_t noSource=std::tuple_size<decltype(sources)>::value;
size_t browsing=noSource;
size_t visibleSource() {
    if(!compactMini && browsing<sources.size() && sources[browsing].selected) return browsing;
    for(auto i:order) if(sources[i].selected) return i;
    return noSource;
}
bool shown(size_t i) {
    return sources[i].selected && ((!single && !compactMini) || i==visibleSource());
}
size_t adjacent(int step) {
    auto start=std::find(order.begin(),order.end(),visibleSource());
    if(start==order.end()) return noSource;
    int n=int(order.size()),pos=int(start-order.begin());
    for(int k=1;k<n;k++) {
        auto i=order[(pos+k*step+n)%n];
        if(sources[i].selected) return i;
    }
    return noSource;
}
bool promote(size_t index) {
    auto it=std::find(order.begin(),order.end(),index);
    if(it==order.begin() || it==order.end()) return false;
    std::rotate(order.begin(),it,it+1);
    return true;
}
void save();
bool followActivities(const std::vector<size_t>& ids) {
    if(ids.empty()) return false;
    auto before=order;
    auto shownBefore=visibleSource();
    for(auto i:ids) promote(i);
    browsing=noSource;
    bool switched=single && shownBefore!=visibleSource();
    if(switched || order!=before) firstRing=scroll=wheelDelta=0;
    if(order!=before) save();
    return switched || order!=before;
}
bool followActivity(size_t i) {return followActivities({i});}
int current=-1;
std::array<ProviderPlan,7> plans{};
FileWatch watches[4];
bool localRead=false;
ULONGLONG manualUntil=0;
time_t lastQuery=0;
UINT pending=0;
constexpr unsigned fileProviders=(1u<<2)|(1u<<5);
bool online=true;
unsigned reconnectMask=0;
bool external(size_t i) {return !(fileProviders&(1u<<i));}
bool localSelected() {return sources[2].selected || sources[5].selected;}
bool canUseSnapshot(time_t now) {
    auto& plan=plans[0];
    return plan.lastActivity>=plan.lastAttempt && now-plan.lastActivity<=180 &&
           plan.lastDirect && now<plan.lastDirect+900 && !sources[0].rows.empty() && sources[0].error.empty();
}
bool pollAllowed(size_t i,time_t now) {
    return online || !external(i) || (i==0 && canUseSnapshot(now));
}
HMENU activeMenu=nullptr;
ULONGLONG refreshReady=0;
void queryFinished() {refreshReady=GetTickCount64()+5000;}
int waitSeconds(ULONGLONG now) {
    return now>=refreshReady?0:int((refreshReady-now+999)/1000);
}
bool canRefresh() {return (online || localSelected()) && !schedule.paused() && visibleSource()!=noSource && current<0 && !pending && !waitSeconds(GetTickCount64());}
wstring refreshStatus() {
    if(visibleSource()==noSource) return L"";
    if(current>=0 || pending) return L"조회 중…";
    if(!online && !localSelected()) return L"오프라인 · 연결되면 자동 갱신";
    int seconds=waitSeconds(GetTickCount64());
    return seconds?to_wstring(seconds)+L"초 후 새로고침 가능":online?L"새로 고침":L"오프라인 · 로컬 파일만 새로 고침";
}
void syncRefresh();
bool discard=false,readingAgy=false;
struct DeferredAgy {
    std::string raw;
    time_t received=0;
    ULONGLONG expires=0;
    bool fresh() const {return !raw.empty() && GetTickCount64()<expires;}
    void clear() {
        KillTimer(win,ExpireAgy);
        std::string().swap(raw);
        expires=0;
        received=0;
    }
    void keep(std::string data) {
        clear();
        constexpr UINT lifetime=60000; // Shortest selectable polling interval.
        if(!SetTimer(win,ExpireAgy,lifetime,nullptr)) return;
        raw=std::move(data);
        received=time(nullptr);
        expires=GetTickCount64()+lifetime;
    }
} deferredAgy;
time_t parsingAgyFrom=0;
bool manualActive() {return GetTickCount64()<manualUntil;}
bool requested(size_t i,time_t now) {
    if(i==1 && deferredAgy.fresh()) return true;
    return pollAllowed(i,now) && (plans[i].due(now) || manualActive() || (online && (reconnectMask&(1u<<i))));
}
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
bool pendingSave=false,configReadable=true;
void loadConfig();
void load() {
    auto dir=env(L"LOCALAPPDATA")+L"\\AiMeter";
    CreateDirectoryW(dir.c_str(),nullptr);
    config=dir+L"\\widget.txt";
    if(!testing) codexLog.path=dir+L"\\codex-events.tsv";
    auto exe=modulePath();
    helper=exe.substr(0,exe.find_last_of(L'\\')+1)+L"AiMeterWidget.Forms.exe";
    loadConfig();
}
// nullopt distinguishes a missing file from an existing empty one.
std::optional<std::string> savedConfig;
bool readBytes(const wstring& path,std::optional<std::string>& result) {
    auto file=_wfopen(path.c_str(),L"rb");
    if(!file) {result.reset();return errno==ENOENT;}
    auto& bytes=result.emplace();
    char buf[8192];
    while(auto n=fread(buf,1,sizeof(buf),file)) bytes.append(buf,n);
    bool ok=!ferror(file);
    return fclose(file)==0 && ok;
}
void loadConfig() {
    resetsEnabled=true;
    codexLog.enabled=true;
    longTaskMinutes=10;
    preferredPosition.reset();
    preferredDisplay.clear();
    startPassThrough=false;
    configReadable=readBytes(config,savedConfig);
    // Legacy files omitted the theme entry for a fixed dark palette.
    applyTheme(configReadable && !savedConfig?Theme::System:Theme::Dark);
    if(!configReadable || !savedConfig) {
        codexLog.enabled=configReadable;
        sources[0].selected=sources[1].selected=true;return;
    }
    const auto& bytes=*savedConfig;
    auto text=decodeUtf8(bytes);
    if((!bytes.empty() && text.empty()) || text.find(L'\0')!=wstring::npos) {
        // Recover intact lines in memory only. Never replace an undecodable file.
        configReadable=false;
        codexLog.enabled=false;
        int count=MultiByteToWideChar(CP_UTF8,0,bytes.data(),int(bytes.size()),nullptr,0);
        text.resize(count);
        if(count) MultiByteToWideChar(CP_UTF8,0,bytes.data(),int(bytes.size()),text.data(),count);
    }
    if(!text.empty() && text.front()==0xfeff) text.erase(0,1);
    auto lines=split(text,L'\n');
    for(auto& line:lines) {
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        if(line==L"single") single=true;
        wchar_t device[32];
        POINT offset{};
        if(swscanf(line.c_str(),L"display=%ld %ld %31ls",&offset.x,&offset.y,device)==3 &&
           offset.x>=0 && offset.x<100000 && offset.y>=0 && offset.y<100000) {
            preferredDisplay=device;
            displayOffset=offset;
        }
        if(line==L"light") applyTheme(Theme::Light);
        if(line==L"theme=system") applyTheme(Theme::System);
        if(line==L"mini") view=Mini;
        if(line==L"simple") view=Simple;
        if(line==L"passThrough") startPassThrough=true;
        if(line==L"used") used=true;
        if(line==L"resetAlerts=off") resetsEnabled=false;
        if(line==L"codexEventLog=off") codexLog.enabled=false;
        for(auto minutes:longTaskChoices)
            if(line==L"longTaskMinutes="+to_wstring(minutes)) longTaskMinutes=minutes;
        if(readPulseOption(line) || readMemoryOption(line) || readMemoryLevels(line)) continue;
        if(line.find(L"codexAlerts=")==0) {
            auto value=line.substr(12);
            if(!value.empty() && value.size()<=2 && value.find_first_not_of(L"0123456789")==wstring::npos &&
               _wtoi(value.c_str())<=31) codexOptions=_wtoi(value.c_str());
        }
        if(line.find(L"transparency=")==0) transparency=std::clamp(_wtoi(line.c_str()+13),0,80);
        for(size_t i=0;i<sources.size();i++) {
            auto key=L"collapsed."+sources[i].name+L"=";
            if(line.find(key)==0 && line.size()>key.size()) sources[i].collapsed.insert(line.substr(key.size()));
            auto periodKey=L"period."+sources[i].name+L"=";
            if(line.find(periodKey)==0) {
                auto start=periodKey.size();
                auto sep=line.find(L'\t',start);
                if(sep==wstring::npos) sep=line.find(L':',start);
                if(sep!=wstring::npos && sep>start)
                    sources[i].periods[line.substr(sep+1)]=line.substr(start,sep-start);
            }
            if(line==L"recent."+sources[i].name) promote(i);
            if(line==sources[i].name) sources[i].selected=true;
            auto prefix=L"interval."+sources[i].name+L"=";
            if(line.find(prefix)==0) plans[i].interval(_wtoi(line.c_str()+prefix.size()));
        }
    }
    if(lines.size()>=2) preferredPosition=POINT{_wtoi(lines[0].c_str()),_wtoi(lines[1].c_str())};
    weight=used?1:0;
}
void rememberPosition() {
    RECT r;
    if(!GetWindowRect(win,&r)) return;
    preferredPosition=POINT{unit(r.left),unit(r.top+taskLift)};
    preferredDisplay.clear();
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    if(GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&info)) {
        preferredDisplay=info.szDevice;
        displayOffset={unit(r.left-info.rcWork.left),unit(r.top+taskLift-info.rcWork.top)};
    }
}
bool writeConfig() {
    if(!configReadable) return false;
    if(!preferredPosition) rememberPosition();
    if(!preferredPosition) return false;
    auto temp=config+L".tmp";
    auto file=_wfopen(temp.c_str(),L"wb");
    if(!file) return false;
    fprintf(file,"%ld\r\n%ld\r\ntransparency=%d\r\n",preferredPosition->x,preferredPosition->y,transparency);
    for(auto& s:sources) if(s.selected) fprintf(file,"%ls\r\n",s.name.c_str());
    for(size_t i=0;i<sources.size();i++)
        fprintf(file,"interval.%ls=%d\r\n",sources[i].name.c_str(),plans[i].minutes);
    for(auto it=order.rbegin();it!=order.rend();++it)
        fprintf(file,"recent.%ls\r\n",sources[*it].name.c_str());
    auto writeOption=[&](const wstring& value) {
        int n=WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
        std::string bytes(n,0);
        WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),bytes.data(),n,nullptr,nullptr);
        fprintf(file,"%s\r\n",bytes.c_str());
    };
    for(auto& s:sources) {
        for(auto& group:s.collapsed) writeOption(L"collapsed."+s.name+L"="+group);
        for(auto& entry:s.periods) {
            auto delimiter=entry.second.find(L':')==wstring::npos?L":":L"\t";
            writeOption(L"period."+s.name+L"="+entry.second+delimiter+entry.first);
        }
    }
    if(single) fputs("single\r\n",file);
    if(theme==Theme::Light) fputs("light\r\n",file);
    if(theme==Theme::System) fputs("theme=system\r\n",file);
    auto savedView=compactMini?beforePass:view;
    if(compactMini) fputs("passThrough\r\n",file);
    if(savedView==Mini) fputs("mini\r\n",file);
    if(savedView==Simple) fputs("simple\r\n",file);
    if(used) fputs("used\r\n",file);
    if(!resetsEnabled) fputs("resetAlerts=off\r\n",file);
    if(!codexLog.enabled) fputs("codexEventLog=off\r\n",file);
    fprintf(file,"longTaskMinutes=%d\r\n",longTaskMinutes);
    if(!preferredDisplay.empty())
        writeOption(L"display="+to_wstring(displayOffset.x)+L" "+to_wstring(displayOffset.y)+L" "+preferredDisplay);
    writeOption(memoryKeys[int(memoryScope)]);
    writeOption(memoryPercent?L"memoryUnit=percent":L"memoryUnit=size");
    writeOption(L"memoryLevels="+formatLevels(memoryLevels));
    writeOption(L"memoryDelay="+to_wstring(memoryDelay));
    fprintf(file,"codexAlerts=%d\r\n",codexOptions);
    fprintf(file,"widgetPulse=%d\r\ntrayPulse=%d\r\n",widgetPulse,trayPulse);
    bool ok=!ferror(file);
    std::optional<std::string> replacement,currentBytes;
    if(fclose(file)==0 && ok && readBytes(temp,replacement) && replacement && readBytes(config,currentBytes)) {
        if(currentBytes!=savedConfig) configReadable=false;
        else if(MoveFileExW(temp.c_str(),config.c_str(),savedConfig?MOVEFILE_REPLACE_EXISTING:0)) {
            savedConfig=std::move(replacement);
            return true;
        }
    }
    DeleteFileW(temp.c_str());
    return false;
}
void warnConfig(const wchar_t* message) {
    tray.uFlags=NIF_INFO;
    wcscpy(tray.szInfoTitle,L"AI Meter Widget");
    wcscpy(tray.szInfo,message);
    tray.dwInfoFlags=NIIF_WARNING;
    Shell_NotifyIconW(NIM_MODIFY,&tray);
    tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
}
void save() {
    KillTimer(win,SaveConfig);
    if(testing || !configReadable) return;
    static bool warned=false;
    pendingSave=!writeConfig();
    if(pendingSave && !warned) {
        warnConfig(configReadable?L"설정을 저장하지 못했습니다. widget.txt 파일과 폴더 권한을 확인하세요.":
                   L"외부에서 widget.txt가 변경되어 저장을 중지했습니다. 파일을 확인한 뒤 다시 실행하세요.");
    }
    warned=pendingSave;
}
void deferSave() {
    if(testing || !configReadable) return;
    pendingSave=true;
    if(!SetTimer(win,SaveConfig,300,nullptr)) save();
}
void flushSave() {
    if(pendingSave) save();
}
void makeFonts() {
    for(size_t i=0;i<std::size(fontSizes);i++) {
        if(fonts[i]) DeleteObject(fonts[i]);
        fonts[i]=CreateFontW(-px(fontSizes[i]),0,0,0,i==2||i==3||i==7||i==8?600:400,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH,(i==4 || i==5 || i==9 || i==10)?L"Segoe UI Symbol":L"Segoe UI");
    }
}
struct Line {
    const Row* row;
    int y;
    wstring countdown;
    bool idle;
    int x=25;
};
struct Hit {RECT bounds;wstring hint;int provider=-1;wstring group={},nextPeriod={};};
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
    void init(HDC target,int logicalWidth=width,int logicalHeight=height) {
        if(dc && w==px(logicalWidth) && h==px(logicalHeight)) return;
        reset();
        w=px(logicalWidth);h=px(logicalHeight);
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
void label(const wchar_t* s,int x,int y,int w,int h,int font=1,COLORREF color=colors().text,UINT align=DT_LEFT) {
    RECT r{px(x),px(y),px(x+w),px(y+h)};
    SelectObject(buffer.dc,fonts[font]);
    SetTextColor(buffer.dc,color);
    DrawTextW(buffer.dc,s,-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|align);
}
bool pairedMini() {return view==Mini && !compactMini;}
int rowHeight(const Row& row) {return compactMini && row.left>=0?24:16;}
int cardSize(const Source& source) {
    int h=(view==Mini?31:39)+(source.error.empty()?0:16);
    wstring group;
    for(size_t j=0;j<source.rows.size();j++) {
        const auto& r=source.rows[j];
        if(pairedMini() && source.paired(j)) ++j;
        if(group!=r.group && !r.group.empty()) h+=22;
        group=r.group;
        if(compactMini || !source.folded(group)) h+=rowHeight(r)+(view==Mini?3:7);
    }
    return h;
}
void invalidate() {InvalidateRect(win,nullptr,FALSE);}
int contentHeight() {
    if(view==Simple) return 2*ringRadius+14;
    int total=0;
    for(auto i:order) if(shown(i)) total+=7+cardSize(sources[i]);
    return total?total:35;
}
bool clickThrough() {
    return (GetWindowLongPtrW(win,GWL_EXSTYLE)&WS_EX_TRANSPARENT)!=0;
}
enum class TaskList {Closed,Preview,Open};
TaskList taskList=TaskList::Closed;
constexpr int pageSize=4,entryHeight=40;
int taskPage=0;
void closeTasks() {
    if(taskList==TaskList::Preview) KillTimer(win,FoldTasks);
    taskList=TaskList::Closed;
    taskPage=0;
}
constexpr int stackStep=3;
int stackDepth(int count) {return std::clamp(count-1,0,2)*stackStep;}
int taskExtraHeight() {
    return taskList==TaskList::Closed?stackDepth(unreadCount()):entryHeight*min(pageSize,unreadCount());
}
int memoryHeight() {return memoryScope==MemoryScope::Off?0:memoryRowHeight;}
int bodyHeight() {return height-memoryHeight();}
int memoryInset() {return compactMini?25:20;}
int memoryChipCenter() {return memoryInset()+6;}
int memoryTop() {return bodyHeight();}
bool onMemoryRow(int y) {return y>=memoryTop() && y<memoryTop()+memoryHeight();}
bool onMemoryIcon(int x,int y) {
    return onMemoryRow(y) && x>=memoryChipCenter()-14 && x<memoryChipCenter()+14;
}
HRGN widgetRegion() {
    return CreateRoundRectRgn(0,0,px(width)+1,px(height)+1,px(32),px(32));
}
RoundedWindow frame;
bool useRegion=false;
void applyRegion() {
    auto region=widgetRegion();
    if(!SetWindowRgn(win,region,TRUE)) DeleteObject(region);
}
constexpr int fadeRange=48,nearAlpha=15;
int pointerDistance=fadeRange;
BYTE widgetOpacity() {
    int normal=(100-transparency)*255/100;
    return BYTE(nearAlpha+MulDiv(normal-nearAlpha,pointerDistance,fadeRange));
}
void setPointerDistance(int distance) {
    auto previous=widgetOpacity();
    pointerDistance=min(distance,fadeRange);
    auto alpha=widgetOpacity();
    if(alpha==previous) return;
    if(useRegion) SetLayeredWindowAttributes(win,0,alpha,LWA_ALPHA);
    else if(frame.lastAlpha<0 || frame.w!=px(width) || frame.h!=px(height) ||
            !frame.composite(win,alpha,{0,0,frame.w,frame.h})) invalidate();
}
void present(RECT area) {
    if(!useRegion) {
        if(frame.show(win,buffer.dc,buffer.w,buffer.h,px(16),widgetOpacity(),area)) return;
        // Fall back to the original clipped GDI window if compositing fails.
        useRegion=true;
        frame.reset();
        SetLayeredWindowAttributes(win,0,widgetOpacity(),LWA_ALPHA);
        applyRegion();
        invalidate();
    }
    auto dc=GetDC(win);
    BitBlt(dc,area.left,area.top,area.right-area.left,area.bottom-area.top,buffer.dc,area.left,area.top,SRCCOPY);
    ReleaseDC(win,dc);
}
int footerHeight() {
    return (compactMini?7:controlHeight)+memoryHeight()+(featuredTask()?taskHeight+taskExtraHeight():0);
}
bool onTaskRow(int y) {
    return !compactMini && y>=height-footer && y<bodyHeight()-controlHeight;
}
void changeScale(int scale);
void layout(bool restorePosition=false,const RECT* suggested=nullptr) {
    compactMini=view==Mini && clickThrough();
    if(compactMini || unreadCount()<2) closeTasks();
    header=compactMini?0:24;
    footer=footerHeight();
    lines.clear();hits.clear();
    RECT old;
    GetWindowRect(win,&old);
    int x=old.left,y=old.top+taskLift;
    HMONITOR target=nullptr;
    if(suggested) {x=suggested->left;y=suggested->top;}
    if(restorePosition && preferredPosition) {
        x=MulDiv(preferredPosition->x,systemDpi,96);
        y=MulDiv(preferredPosition->y,systemDpi,96);
        if(!preferredDisplay.empty()) {
            EnumDisplayMonitors(nullptr,nullptr,findDisplay,reinterpret_cast<LPARAM>(&target));
            if(!target) target=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
        }
    }
    if(!target) target=MonitorFromPoint({x,y},restorePosition?MONITOR_DEFAULTTOPRIMARY:MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    if(!GetMonitorInfoW(target,&info)) return;
    RECT area=info.rcWork;
    UINT dx,dy;
    if(perMonitor && SUCCEEDED(monitorDpi(target,0,&dx,&dy))) changeScale(dx);
    if(restorePosition && !preferredDisplay.empty()) {
        auto point=restoreOffset(area,displayOffset,dpi);
        x=point.x;y=point.y;
    }
    width=view==Full?316:view==Mini?260:240;
    int total=contentHeight();
    viewHeight=min(total,max(1,min(unit((area.bottom-area.top)*72/100),unit(area.bottom-area.top)-header-footer)));
    maxScroll=total-viewHeight;
    scroll=std::clamp(scroll,0,maxScroll);
    height=header+viewHeight+footer;
    if(restorePosition && !preferredPosition) {x=area.right-px(width+24);y=area.top+px(24);}
    x=max<int>(area.left,min<int>(x,area.right-px(width)));
    int anchor=y;
    y=max<int>(area.top,min<int>(y,area.bottom-px(height)));
    taskLift=std::clamp(anchor-y,0,px(taskExtraHeight()));
    placing=true;
    if(old.right-old.left!=px(width) || old.bottom-old.top!=px(height)) {
        SetWindowPos(win,nullptr,x,y,px(width),px(height),SWP_NOACTIVATE|SWP_NOZORDER);
    } else if(restorePosition || old.left!=x || old.top!=y)
        SetWindowPos(win,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    placing=false;
    if(useRegion) applyRegion();
    invalidate();
}

void syncTaskList(bool incoming) {
    int count=unreadCount();
    if(compactMini || count<2 || schedule.paused()) closeTasks();
    else if(incoming) {
        taskPage=0;
        if(taskList!=TaskList::Open)
            taskList=SetTimer(win,FoldTasks,3000,nullptr)?TaskList::Preview:TaskList::Closed;
    }
    taskPage=min(taskPage,max(0,count-1)/pageSize);
    if(footer!=footerHeight()) layout();
    else invalidate();
}
CodexStatus* taskAt(int index) {
    for(auto& item:codexStatuses)
        if(item.unread && index--==0) return &item;
    return nullptr;
}
void updateContent() {
    // accept() replaces row storage even if the visible geometry is unchanged.
    lines.clear();hits.clear();
    if(contentHeight()!=viewHeight+maxScroll) layout();
    else invalidate();
}

void percent(wchar_t (&value)[24],double n) {
    int parts=int(std::round(n*100));
    if(n>0 && n<.01) wcscpy(value,L"<0.01%");
    else if(parts%100==0) swprintf(value,24,L"%d%%",parts/100);
    else if(parts%10==0) swprintf(value,24,L"%d.%d%%",parts/100,parts/10%10);
    else swprintf(value,24,L"%d.%02d%%",parts/100,parts%100);
}
// Animation reuses the backing bitmap, font handles and stack buffers.
void paintValue(const Line& l) {
    const Row& r=*l.row;
    double n=r.left*(1-weight)+(100-r.left)*weight;
    auto color=r.left<=10?colors().critical:r.left<=30?colors().warning:colors().accent;
    if(!pairedMini()) {
        int x=compactMini?25:73, len=compactMini?width-50:width-237;
        int y=l.y+(compactMini?18:6), h=compactMini?4:5;
        if(!compactMini) box(x,l.y,len,16,colors().card);
        box(x,y,len,h,colors().rail,3);
        box(x,y,int(std::round(len*n/100)),h,color,3);
    }
    wchar_t value[24];
    percent(value,n);
    if(pairedMini()) {
        box(l.x+37,l.y,56,16,colors().card);
        label(value,l.x+37,l.y,56,16,8,r.left<=30?color:colors().strong);
        return;
    }
    box(width-81,l.y,56,16,colors().card);
    label(value,width-81,l.y,56,16,2,r.left<=30?color:colors().strong,DT_RIGHT);
}
constexpr int track=86;
int trackLeft() {return width-134;}
bool aiArrows() {return !compactMini && single && adjacent(1)!=noSource;}
time_t displayedQuery() {
    if(!single) return lastQuery;
    auto i=visibleSource();
    return i==noSource?0:sources[i].queried;
}
bool trackBusy() {
    return current>=0 && (!single || size_t(current)==visibleSource());
}
int upcoming(time_t now) {
    int best=-1;
    for(size_t i=0;i<sources.size();i++) {
        if(!shown(i) || !pollAllowed(i,now) || !plans[i].scheduled(now)) continue;
        if(best<0 || plans[i].next<plans[best].next) best=int(i);
    }
    return best;
}
const wchar_t* queryState(size_t i,time_t now) {
    if(!online && external(i)) return L"오프라인";
    if(current==int(i)) return L"조회 중";
    if(((pending&(1u<<i)) && requested(i,now)) || (current>=0 && plans[i].due(now))) return L"조회 대기 중";
    return nullptr;
}
wstring refreshHint(time_t now) {
    auto stamp=displayedQuery();
    wstring result=stamp?L"마지막 갱신 "+localTime(stamp,true):L"갱신 기록 없음";
    int next=upcoming(now);
    for(size_t i=0;i<sources.size();i++) if(shown(i)) {
        auto& plan=plans[i];
        result+=L"\n"+sources[i].name+L"  ·  "+to_wstring(plan.minutes)+L"분마다 갱신";
        if(auto state=queryState(i,now)) result+=wstring(L" (")+state+L")";
        else if(plan.idle(now)) result+=L" (대기)";
        else if(next>=0 && plan.next==plans[next].next) result+=L" (다음 "+localTime(plan.next)+L")";
        else if(!plan.scheduled(now)) result+=L" (대기 예정)";
    }
    return result;
}
void paintTrack(time_t now) {
    int next=upcoming(now),left=trackLeft(),y=bodyHeight()-15;
    box(left,y,track,3,colors().rail);
    if(next>=0 && !trackBusy()) box(left,y,plans[next].remaining(now,track),3,colors().accent);
}
// The middle and background stay fixed. Only the antialiased stroke changes.
auto ringColors() {
    return std::array<COLORREF,4>{light?colors().rail:RGB(73,73,73),colors().accent,colors().warning,colors().critical};
}
void drawRing(int cx,int cy,double fill,int tone) {
    auto ringPalette=ringColors();
    struct StrokePixel {int offset;double angle;DWORD colors[std::tuple_size<decltype(ringPalette)>::value];};
    static vector<StrokePixel> stroke;
    static vector<DWORD> pixels;
    static int cachedDpi=0;
    constexpr double tau=6.283185307179586;
    int side=px(2*ringRadius);
    static bool cachedLight=false;
    if(cachedDpi!=dpi || cachedLight!=light) {
        cachedLight=light;
        cachedDpi=dpi;
        stroke.clear();
        pixels.resize(side*side);
        double radius=side*.5,inner=radius-px(4);
        auto dib=[](COLORREF c){return RGB(GetBValue(c),GetGValue(c),GetRValue(c));};
        auto blend=[](COLORREF a,COLORREF b,double t) {
            auto mix=[t](int x,int y){return int(x+(y-x)*std::clamp(t,0.,1.)+.5);};
            return RGB(mix(GetRValue(a),GetRValue(b)),mix(GetGValue(a),GetGValue(b)),mix(GetBValue(a),GetBValue(b)));
        };
        for(int y=0;y<side;y++) for(int x=0;x<side;x++) {
            double dx=x+.5-radius,dy=y+.5-radius,d=sqrt(dx*dx+dy*dy);
            int pos=y*side+x;
            if(d<inner-.5 || d>=radius+.5) {
                pixels[pos]=dib(d<inner?colors().card:colors().background);
                continue;
            }
            double angle=atan2(dx,-dy);
            StrokePixel point{pos,angle<0?angle+tau:angle,{}};
            for(size_t i=0;i<std::size(ringPalette);i++)
                point.colors[i]=dib(blend(blend(colors().card,ringPalette[i],d-inner+.5),colors().background,d-radius+.5));
            stroke.push_back(point);
        }
    }
    double end=fill*tau/100;
    for(auto& p:stroke) pixels[p.offset]=p.colors[p.angle<end?tone:0];
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=side;
    info.bmiHeader.biHeight=-side;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    SetDIBitsToDevice(buffer.dc,px(cx)-side/2,px(cy)-side/2,side,side,0,0,0,side,pixels.data(),&info,DIB_RGB_COLORS);
}
struct Ring {size_t provider,begin,end;};
vector<Ring> rings() {
    vector<Ring> result;
    for(auto i:order) if(shown(i)) {
        auto& rows=sources[i].rows;
        if(rows.empty()) result.push_back({i,0,0});
        for(size_t start=0;start<rows.size();) {
            size_t end=start+1;
            if(rows[start].left>=0)
                while(end<rows.size() && rows[end].left>=0 && rows[end].group==rows[start].group) ++end;
            result.push_back({i,start,end});
            start=end;
        }
    }
    return result;
}
wstring readingInfo(size_t i) {
    auto& s=sources[i];
    if(s.rows.empty()) return s.name;
    const wchar_t* origins[]={s.rows.front().snapshot?L"세션 기록":L"Codex CLI",
        L"agy CLI",L"claude.json",L"OpenRouter API",L"DeepSeek API",L"custom.json",L"GitHub API"};
    auto result=wstring(L"조회 출처  ")+origins[i];
    if(s.dataTime) result+=L"\n데이터 시각  "+localTime(s.dataTime,true);
    return result;
}
void paintSimple() {
    auto items=rings();
    ringLimit=max(0,int(items.size())-2);
    firstRing=std::clamp(firstRing,0,ringLimit);
    int cy=header+ringRadius+7;
    if(items.empty()) label(L"설정에서 AI를 연결하세요.",0,cy-12,width,24,1,colors().muted,DT_CENTER);
    if(!aiArrows() && firstRing) label(L"‹",0,cy-18,20,36,7,colors().text,DT_CENTER);
    if(!aiArrows() && firstRing<ringLimit) label(L"›",width-20,cy-18,20,36,7,colors().text,DT_CENTER);
    for(int pos=0;pos<2 && firstRing+pos<int(items.size());pos++) {
        auto item=items[firstRing+pos];
        auto& source=sources[item.provider];
        int cx=width/2+(items.size()==1?0:(2*pos-1)*(ringRadius+7));
        wstring name=source.name,detail=name,caption=L"",value=L"—";
        detail+=L"  ·  "+to_wstring(plans[item.provider].minutes)+L"분마다 조회";
        double usage=0,fill=0;
        vector<std::wstring_view> periods;
        std::unordered_set<std::wstring_view> seen;
        wstring group,nextPeriod;
        if(item.begin<item.end) {
            auto& first=source.rows[item.begin];
            group=first.group;
            if(!first.group.empty()) {
                detail+=L" · "+first.group;
                name=first.group;
                if(source.name==L"Antigravity") {
                    if(name==L"Gemini Models") name=L"Gemini";
                    if(name==L"Claude and GPT models") name=L"Claude+GPT";
                }
            }
            detail+=L"\n"+readingInfo(item.provider);
            if(first.left<0) {
                value=first.amount;caption=first.label;
                detail+=L"\n"+caption+L" "+value;
            } else {
                auto preferred=source.periods.find(group);
                bool matched=false;
                for(size_t j=item.begin;j<item.end;j++) {
                    auto& r=source.rows[j];
                    wchar_t text[24];
                    double shown=used?100-r.left:r.left;
                    percent(text,shown);
                    detail+=L"\n"+r.label+(used?L" 사용률 ":L" 잔여율 ")+text;
                    if(r.reset) detail+=L"  ·  "+localTime(r.reset,true)+L" 초기화";
                    if(!r.label.empty()) {
                        // Keep display order. The common one- and two-period cases need no hash table.
                        bool unique=item.end-item.begin<=2 ? periods.empty() || periods.front()!=r.label
                                                         : seen.insert(r.label).second;
                        if(unique) periods.push_back(r.label);
                    }
                    bool chosen=preferred!=source.periods.end() && preferred->second==r.label;
                    if(chosen || (!matched && (j==item.begin || 100-r.left>usage))) {
                        matched=chosen;
                        usage=100-r.left;
                        fill=shown;
                        value=text;
                        caption=r.label;
                    }
                }
            }
        } else caption=L"조회 중";
        auto state=queryState(item.provider,time(nullptr));
        if(state) {
            detail+=L"\n";detail+=state;
            if(source.rows.empty()) caption=state;
        }
        if(periods.size()>1) {
            auto pos=std::find(periods.begin(),periods.end(),std::wstring_view(caption));
            nextPeriod=pos==periods.end() || pos+1==periods.end()?periods.front():*(pos+1);
        }
        if(!online && external(item.provider)) {
            caption=L"오프라인";
        } else if(!source.error.empty()) {
            detail+=L"\n"+source.error;
            if(nextPeriod.empty()) caption=source.rows.empty()?L"조회 실패":L"이전 값";
            else caption+=L" · 이전";
        } else if(!state && plans[item.provider].idle(time(nullptr))) {
            detail+=L"\n자동 조회 대기";
            caption+=L" · 대기";
        }
        int tone=usage>=90?3:usage>=70?2:1;
        auto color=ringColors()[tone];
        drawRing(cx,cy,fill,tone);
        label(name.c_str(),cx-30,cy-24,60,14,6,colors().text,DT_CENTER);
        label(value.c_str(),cx-34,cy-11,68,21,value.size()>7?6:3,usage>=70?color:colors().strong,DT_CENTER);
        if(!nextPeriod.empty()) {
            hits.push_back({{cx-30,cy+9,cx+30,cy+29},detail+L"\n클릭하면 "+nextPeriod+L" 기준으로 전환",
                            int(item.provider),group,nextPeriod});
            if((online || !external(item.provider)) && source.error.empty() && !plans[item.provider].idle(time(nullptr))) caption+=L" ⇄";
        } else if(periods.size()==1) {
            hits.push_back({{cx-30,cy+9,cx+30,cy+29},detail+L"\n제공되는 한도는 한 종류입니다."});
        }
        label(caption.c_str(),cx-30,cy+10,60,14,6,nextPeriod.empty()?colors().muted:colors().text,DT_CENTER);
        hits.push_back({{cx-ringRadius,cy-ringRadius,cx+ringRadius,cy+ringRadius},detail+L"\n클릭하여 자동 조회 간격 변경",int(item.provider)});
    }
}
void shiftRings(int steps) {
    int next=std::clamp(firstRing+steps,0,ringLimit);
    if(firstRing!=next) {firstRing=next;hits.clear();invalidate();}
}
int arrow(int x) {
    if(aiArrows()) return x<22?-1:x>=width-22?1:0;
    if(view!=Simple) return 0;
    if(x<22 && firstRing>0) return -1;
    if(x>=width-22 && firstRing<ringLimit) return 1;
    return 0;
}
int sliderLength() {return view==Full?106:view==Mini?80:64;}
bool onSlider(int x,int y) {
    return x>=13 && x<sliderLength()+29 && y>=bodyHeight()-33 && y<bodyHeight()-9;
}
wstring opacityHint() {return L"위젯 투명도 "+to_wstring(transparency)+L"%";}
void paintRefresh() {
    int cy=bodyHeight()-21;
    if(current<0 || visibleSource()==noSource) {
        label(L"↻",width-42,cy-13,30,26,4,canRefresh()?colors().text:light?RGB(137,147,160):RGB(105,105,105),DT_CENTER);
        return;
    }
    int step=int(GetTickCount64()/100%8);
    for(int i=0;i<8;i++) {
        double angle=(step+i)*0.7853981633974483;
        int x=width-27+int(std::round(6*cos(angle)));
        int y=cy+int(std::round(6*sin(angle)));
        int shade=65+i*24;
        box(x-1,y-1,3,3,RGB(shade,shade,shade),1);
    }
}
// Reuse the worker's pipe timer and redraw only the spinner while polling.
void spinRefresh() {
    if(compactMini || visibleSource()==noSource) return;
    if(current<0 || schedule.paused() || !buffer.dc || GetUpdateRect(win,nullptr,FALSE)) return;
    int left=width-38,top=bodyHeight()-32;
    box(left,top,22,22,colors().background);
    paintRefresh();
    present({px(left),px(top),px(left+22),px(top+22)});
}
constexpr int scopeOffset=78,viewOffset=54,menuOffset=30;
constexpr int metricStart=106;
// Tray dots use a copy of the small icon. The class icon is shared and never modified.
enum class Signal {None,Connected,Done,Waiting,Error};
bool alertsConnected=false;
unsigned helperError=0;
constexpr int fullIntensity=16;
int widgetLevel=0,trayLevel=0;
int paintedLongCount=0;
int stackIntensity(int level) {return 1+level*5/fullIntensity;}
void refreshTaskRow();
bool pulseTimerArmed=false,animateAlerts=true;
std::optional<ULONGLONG> connectedAt;
COLORREF blend(COLORREF from,COLORREF to,int level) {
    auto mix=[level](int a,int b){return a+(b-a)*level/fullIntensity;};
    return RGB(mix(GetRValue(from),GetRValue(to)),mix(GetGValue(from),GetGValue(to)),mix(GetBValue(from),GetBValue(to)));
}
struct PulseFrame {
    int level=0;
    UINT next=0;
};
PulseFrame pulseFrame(int seconds,ULONGLONG elapsed) {
    if(seconds==0 || (seconds>0 && elapsed>=ULONGLONG(seconds)*1000)) return {};
    if(elapsed<5000) return {elapsed%1000<500?fullIntensity:0,UINT(500-elapsed%500)};
    // One gentle cycle every four seconds. Timer delays never extend a selected duration.
    auto phase=(elapsed-5000)%4000;
    int level=int(std::round(8+8*std::cos(phase*0.0015707963267948966)));
    return {level,UINT(125-phase%125)};
}
Signal currentSignal() {
    auto task=featuredTask();
    if(!task || !task->unread) return alertsConnected?Signal::Connected:Signal::None;
    if(task->event==L"done") return Signal::Done;
    return task->event==L"error"?Signal::Error:Signal::Waiting;
}
COLORREF signalColor(Signal signal) {
    switch(signal) {
    case Signal::Connected:return RGB(54,225,144);
    case Signal::Done:return RGB(74,203,255);
    case Signal::Waiting:return RGB(255,184,54);
    case Signal::Error:return RGB(255,100,114);
    default:return colors().muted;
    }
}
HICON markedIcon(HICON icon,COLORREF dot) {
    ICONINFO info{};
    if(!GetIconInfo(icon,&info)) return nullptr;
    BITMAP bitmap{};
    HICON result=nullptr;
    if(GetObjectW(info.hbmColor,sizeof(bitmap),&bitmap)) {
        int w=bitmap.bmWidth,h=bitmap.bmHeight;
        BITMAPINFO fmt{};
        fmt.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB,0,0,0,0,0};
        std::vector<DWORD> pixels(w*h);
        auto dc=GetDC(nullptr);
        if(GetDIBits(dc,info.hbmColor,0,h,pixels.data(),&fmt,DIB_RGB_COLORS)==h) {
            int radius=max(3,w/5),edge=radius+max(1,w/16);
            DWORD fill=0xff000000u|(GetRValue(dot)<<16)|(GetGValue(dot)<<8)|GetBValue(dot);
            for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
                int dx=x-(w-edge),dy=y-(h-edge),d=dx*dx+dy*dy;
                if(d<=edge*edge) pixels[y*w+x]=d<=radius*radius?fill:0xff181524u;
            }
            if(SetDIBits(dc,info.hbmColor,0,h,pixels.data(),&fmt,DIB_RGB_COLORS)==h)
                result=CreateIconIndirect(&info);
        }
        ReleaseDC(nullptr,dc);
    }
    if(info.hbmColor) DeleteObject(info.hbmColor);
    if(info.hbmMask) DeleteObject(info.hbmMask);
    return result;
}
HICON plainIcon=nullptr;
Signal lastSignal=Signal::None;
int lastTrayLevel=-1;
std::array<HICON,fullIntensity+1> trayFrames{};
void releaseTrayFrames() {
    for(auto& icon:trayFrames) {
        if(icon) DestroyIcon(icon);
        icon=nullptr;
    }
}
void syncIndicator() {
    if(!tray.hWnd) return;
    auto signal=currentSignal();
    int count=unreadCount();
    wstring title=L"AI Meter Widget";
    if(count) title+=L" · AI 미확인 "+to_wstring(count)+L"건";
    else if(alertsConnected) title+=L" · 작업 알림 연결됨";
    if(helperError) title+=L" · 도우미 업데이트 실패";
    if(signal==lastSignal && trayLevel==lastTrayLevel && title==tray.szTip) return;
    bool changed=signal!=lastSignal || title!=tray.szTip;
    if(signal!=lastSignal) releaseTrayFrames();
    tray.hIcon=plainIcon;
    if(signal!=Signal::None) {
        auto& icon=trayFrames[trayLevel];
        if(!icon) icon=markedIcon(plainIcon,blend(signalColor(signal),RGB(255,255,255),trayLevel));
        if(icon) tray.hIcon=icon;
    }
    wcscpy(tray.szTip,title.c_str());
    auto change=tray;
    change.uFlags=NIF_ICON|(changed?NIF_TIP:0);
    Shell_NotifyIconW(NIM_MODIFY,&change);
    lastSignal=signal;
    lastTrayLevel=trayLevel;
    if(changed && !schedule.hidden) invalidate();
}
void refreshPulse() {
    const auto now=GetTickCount64();
    auto task=featuredTask();
    bool unread=task && task->unread;
    if(unread || !alertsConnected || (connectedAt && now-*connectedAt>=5000)) connectedAt.reset();
    PulseFrame widgetFrame,trayFrame;
    if(animateAlerts && !schedule.locked && !schedule.suspended &&
            (unread?(codexOptions&alertKind(task->event))!=0:connectedAt.has_value())) {
        auto elapsed=now-(unread?task->received:*connectedAt);
        // A registration confirmation has no read action. Always end it after five seconds.
        auto frame=[&](int seconds) {return pulseFrame(unread || !seconds?seconds:5,elapsed);};
        if(!schedule.hidden) widgetFrame=frame(widgetPulse);
        trayFrame=frame(trayPulse);
    }
    if(widgetLevel!=widgetFrame.level) {
        int previous=widgetLevel;
        widgetLevel=widgetFrame.level;
        if(win && !schedule.hidden && unread && taskList==TaskList::Closed) {
            // Stacked and split cards use only six distinct background shades.
            if((unreadCount()==1 && !paintedLongCount) ||
               stackIntensity(previous)!=stackIntensity(widgetLevel)) refreshTaskRow();
        }
    }
    trayLevel=trayFrame.level;
    syncIndicator();
    UINT delay=widgetFrame.next?widgetFrame.next:trayFrame.next;
    if(trayFrame.next) delay=min(delay,trayFrame.next);
    if(delay && win) pulseTimerArmed=SetTimer(win,PulseTimer,delay,nullptr)!=0;
    else if(pulseTimerArmed) {KillTimer(win,PulseTimer);pulseTimerArmed=false;}
}
void checkAlertMotion() {
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    animateAlerts=enabled!=FALSE;
    refreshPulse();
}
void reportRegistration(bool connected,bool flash) {
    alertsConnected=connected;
    if(flash && connected && !unreadCount()) connectedAt=GetTickCount64();
    refreshPulse();
}
void probeRegistration() {
    if(!testing && !registration.process) registration.start(helper,L"--alert-registration");
}

// A short two-note PCM chime independent of shell notification banners.
const std::vector<BYTE>& alertWave() {
    static const auto wave=[] {
        constexpr DWORD rate=22050,samples=rate*4/10,bytes=samples*2;
        std::vector<BYTE> data(44+bytes);
        auto put=[&](int offset,DWORD value,int length=4) {
            for(int i=0;i<length;i++) data[offset+i]=BYTE(value>>(i*8));
        };
        memcpy(data.data(),"RIFF",4);put(4,36+bytes);
        memcpy(data.data()+8,"WAVEfmt ",8);put(16,16);put(20,1,2);put(22,1,2);
        put(24,rate);put(28,rate*2);put(32,2,2);put(34,16,2);
        memcpy(data.data()+36,"data",4);put(40,bytes);
        for(DWORD i=0;i<samples;i++) {
            double t=double(i)/rate;
            auto note=[](double time,double hz) {
                if(time<=0) return 0.;
                return std::sin(6.283185307*hz*time)*min(1.,time*100)*std::exp(-time*13);
            };
            int value=int(9600*(note(t,660)+note(t-0.115,880))*min(1.,(0.4-t)*100));
            put(44+int(i)*2,DWORD(value),2);
        }
        return data;
    }();
    return wave;
}
bool audible(const CodexStatus* alert) {
    return alert && alert->unread && !schedule.locked && !schedule.suspended &&
        (codexOptions&AlertSound) && (codexOptions&alertKind(alert->event));
}
void paintHeader() {
    constexpr int top=0,button=24;
    label(L"AI Meter Widget",12,top,94,button,6,colors().muted);
    auto metricColor=visibleSource()!=noSource?colors().text:colors().muted;
    label(used?L"사용률":L"잔여율",metricStart+4,top+2,34,button-2,11,metricColor);
    label(L"⇄",metricStart+36,top,16,button,9,metricColor);
    int x=width-scopeOffset+7,y=top+7;
    if(single) {
        box(x,y,10,10,colors().text,3);
        box(x+2,y+2,6,6,colors().background,2);
    } else {
        for(int dx:{0,6}) for(int dy:{0,6}) box(x+dx,y+dy,4,4,colors().text,2);
    }
    label(view==Simple?L"↗":view==Mini?L"◎":L"↙",width-viewOffset,top,button,button,10,colors().text,DT_CENTER);
    label(L"⋯",width-menuOffset,top,button,button,9,colors().text,DT_CENTER);
}
wstring taskHint(const CodexStatus* item=featuredTask()) {
    if(!item) return {};
    auto now=GetTickCount64();
    return item->displayName()+L" · "+item->project+L" · "+item->shortId()+L" · "+item->state(now)+
        L" · "+item->clockText()+item->details(now)+(taskList!=TaskList::Closed?
        (item->tab.empty()?L"\n오른쪽 체크를 눌러 확인":L"\n클릭하여 세션으로 이동"):
        unreadCount()>1?L"\n클릭하여 미확인 알림 펼치기":L"\n클릭하여 전체 작업과 Windows 알림 설정 보기");
}
COLORREF longTaskTone() {return light?RGB(90,57,180):RGB(198,170,255);}
COLORREF taskTone(const CodexStatus& item) {
    if(item.longRunning()) return longTaskTone();
    if(item.event==L"error") return colors().critical;
    if(item.event==L"done") return light?RGB(10,111,82):RGB(114,219,179);
    return item.event==L"input" || item.event==L"approval"?colors().warning:colors().text;
}
void paintEntries(int y,int count,bool splitRow=false) {
    int pages=(count+pageSize-1)/pageSize;
    if(!splitRow && pages>1) {
        label(L"‹",width-134,y,26,28,7,colors().text,DT_CENTER);
        auto page=to_wstring(taskPage+1)+L"/"+to_wstring(pages);
        label(page.c_str(),width-108,y,38,28,8,colors().text,DT_CENTER);
        label(L"›",width-70,y,26,28,7,colors().text,DT_CENTER);
    }
    if(!splitRow) label(L"⌃",width-39,y+2,26,28,4,colors().text,DT_CENTER);
    for(int i=0;i<pageSize;i++) {
        auto item=taskAt(taskPage*pageSize+i);
        if(!item) break;
        int top=y+31+i*entryHeight;
        auto tone=taskTone(*item);
        box(10,top,width-20,37,colors().card,8);
        box(18,top+9,3,19,tone,2);
        auto title=item->displayName()+L" · "+item->project;
        label(title.c_str(),28,top+2,width-112,17,2);
        label(item->clockText().c_str(),width-82,top+2,36,17,8,colors().muted,DT_RIGHT);
        label(statusName(item->event),28,top+18,84,16,8,tone);
        label(item->shortId().c_str(),112,top+18,width-158,16,0,colors().muted,DT_RIGHT);
        label(L"✓",width-41,top,28,37,4,colors().accent,DT_CENTER);
    }
}
void drawPixels(int x,int y,int w,int h,const vector<DWORD>& pixels) {
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w;
    info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    SetDIBitsToDevice(buffer.dc,px(x),px(y),w,h,0,0,0,h,pixels.data(),&info,DIB_RGB_COLORS);
}
DWORD dibColor(COLORREF c) {return RGB(GetBValue(c),GetGValue(c),GetRValue(c));}
int coverage(double distance) {
    return int(std::clamp(distance+.5,0.,1.)*fullIntensity+.5);
}
// Blend edge pixels against the current card color, including during a pulse.
void paintCountBadge(int x,int y,int span,COLORREF fill,COLORREF background) {
    int w=px(x+span)-px(x),h=px(y+20)-px(y);
    static vector<DWORD> pixels;
    pixels.resize(w*h);
    double radius=h*.5;
    for(int j=0;j<h;j++) for(int i=0;i<w;i++) {
        double dx=max(0.,std::abs(i+.5-w*.5)-(w-h)*.5),dy=j+.5-radius;
        pixels[j*w+i]=dibColor(blend(background,fill,coverage(radius-sqrt(dx*dx+dy*dy))));
    }
    drawPixels(x,y,w,h,pixels);
}
void paintStack(int y,int count,COLORREF face,COLORREF accent,int right=0) {
    if(!right) right=width-10;
    int depth=stackDepth(count);
    int w=px(right+depth)-px(10),h=px(y+28+depth)-px(y);
    static vector<DWORD> pixels;
    pixels.assign(w*h,dibColor(compactMini?colors().card:colors().background));
    // The lower cards keep a neutral edge while the top card pulses.
    auto neutral=light?RGB(76,91,115):RGB(204,212,226);
    const int stroke=px(1),radius=px(10);
    for(int layer=min(2,count-1);layer>=0;--layer) {
        int offset=layer*stackStep;
        int left=px(10+offset)-px(10),edge=px(right+offset)-px(10);
        int top=px(y+offset)-px(y),bottom=px(y+offset+28)-px(y);
        auto surface=layer?blend(colors().card,neutral,layer==1?4:2):face;
        auto border=layer?blend(colors().card,neutral,layer==1?6:4):
            blend(colors().card,light?blend(accent,neutral,9):accent,light?7:6);
        for(int j=top;j<bottom;j++) {
            int dy=min(j-top,bottom-1-j);
            double curve=max(0.,radius-dy-.5);
            // Only the bottom and right edges can extend beyond the next card.
            int start=layer && j<bottom-radius-px(stackStep)?edge-radius-px(stackStep):left;
            for(int i=start;i<edge;i++) {
                double dx=min(i-left,edge-1-i)+.5;
                double distance=min(dx,dy+.5);
                if(curve>0 && dx<radius)
                    distance=radius-sqrt((radius-dx)*(radius-dx)+curve*curve);
                auto& p=pixels[j*w+i];
                if(distance>=stroke+.5) p=dibColor(surface);
                else {
                    p=blend(p,dibColor(border),coverage(distance));
                    p=blend(p,dibColor(surface),coverage(distance-stroke));
                }
            }
        }
    }
    drawPixels(10,y,w,h,pixels);
}
int taskDivider() {return width/2;}
void paintTaskCount(int from,int to,int y,int count,const wchar_t* title,
                    COLORREF badge,COLORREF background,COLORREF ink) {
    int span=count<10?20:26;
    RECT bounds{};
    SelectObject(buffer.dc,fonts[2]);
    DrawTextW(buffer.dc,title,-1,&bounds,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
    int textWidth=unit(bounds.right);
    int x=(from+to-span-6-textWidth)/2;
    paintCountBadge(x,y+4,span,badge,background);
    label(to_wstring(count).c_str(),x,y+4,span,20,2,RGB(20,23,38),DT_CENTER);
    label(title,x+span+6,y,to-x-span-6,28,2,ink);
}
void paintSplitTasks(int y,const TaskSummary& summary,int count,ULONGLONG now) {
    auto& p=colors();
    int mid=taskDivider(),end=mid-5;
    bool expanded=taskList!=TaskList::Closed;
    auto accent=count?signalColor(currentSignal()):p.muted;
    auto face=count && !expanded?blend(p.card,accent,stackIntensity(widgetLevel)):p.card;
    if(!expanded && count>1) paintStack(y,count,face,accent,end);
    else box(10,y,end-10,28,face,9);
    if(!count && summary.regular) {
        auto& task=*summary.regular;
        auto elapsed=task.liveTime(now);
        int span=elapsed.size()>5?51:36;
        label(task.provider().c_str(),18,y,end-30-span,28,2,p.text);
        label(elapsed.c_str(),end-8-span,y,span,28,8,p.muted,DT_RIGHT);
    } else {
        paintTaskCount(10,end,y,count,L"미확인",accent,face,count?p.text:p.muted);
        if(expanded && count>pageSize) {
            label(L"‹",10,y,17,28,7,p.text,DT_CENTER);
            label(L"›",end-17,y,17,28,7,p.text,DT_CENTER);
        }
    }
    bool longTasks=summary.longCount>0;
    auto tone=longTasks?longTaskTone():p.accent;
    auto background=blend(p.card,tone,2);
    box(mid+5,y,width-15-mid,28,background,9);
    paintTaskCount(mid+5,width-10,y,longTasks?summary.longCount:summary.regularCount,
                   longTasks?L"장기 작업":L"작업 중",
                   light?blend(p.card,tone,8):tone,background,tone);
    if(expanded) paintEntries(y,count,true);
}
void paintTaskRow() {
    auto now=GetTickCount64();
    auto item=featuredTask(now);
    if(!item) return;
    int y=height-footer+5;
    auto count=unreadCount();
    TaskSummary summary(now);
    paintedLongCount=summary.longCount;
    if(summary.rightPanel()!=TaskFilter::All) {
        paintSplitTasks(y,summary,count,now);
        return;
    }
    auto tone=taskTone(*item);
    auto signal=currentSignal();
    int level=signal==Signal::None?0:widgetLevel;
    bool expanded=taskList!=TaskList::Closed;
    auto background=blend(colors().card,signalColor(signal),expanded?0:level);
    if(!expanded && count>1) {
        auto accent=signalColor(signal);
        background=blend(colors().card,accent,stackIntensity(level));
        paintStack(y,count,background,accent);
    } else {
        box(10,y,width-20,28,background,9);
    }
    bool highlight=level>0 && count<=1;
    int luminance=GetRValue(background)*3+GetGValue(background)*6+GetBValue(background);
    auto ink=highlight?(luminance>1380?RGB(12,15,26):RGB(255,255,255)):colors().text;
    if(highlight) tone=ink;
    int left=20,right=width-(compactMini?20:36);
    if(count>1) {
        int span=count<10?20:26;
        if(compactMini) left=(width-span-46)/2;
        auto badge=signalColor(signal);
        paintCountBadge(left,y+4,span,badge,background);
        label(to_wstring(count).c_str(),left,y+4,span,20,2,RGB(20,23,38),DT_CENTER);
        left+=span+8;
    }
    if(expanded || (compactMini && count>1)) {
        label(L"미확인",left,y,48,28,2,expanded?colors().text:ink);
        if(expanded) paintEntries(y,count);
        return;
    }
    auto name=item->displayName()+L" · "+item->project;
    wstring state=item->state(now);
    auto elapsed=count>1?L"":item->liveTime(now);
    if(!elapsed.empty()) state+=L"  "+elapsed;
    if(count) {
        label(item->clockText().c_str(),right-35,y,35,28,8,highlight?ink:colors().muted,DT_RIGHT);
        right-=39;
    }
    int space=!elapsed.empty()?(elapsed.size()>5?118:99):item->event==L"error"?84:58;
    label(name.c_str(),left,y,right-space-left-4,28,2,ink);
    label(state.c_str(),right-space,y,space,28,8,tone,DT_RIGHT);
    if(!compactMini) label(count>1?L"⌄":L"›",width-33,y,20,27,4,highlight?ink:colors().muted,DT_CENTER);
}
// A layered window can expand a row invalidation to a full WM_PAINT. Like the
// progress track, update the existing surface directly between layout changes.
bool canRefreshRow() {
    return buffer.dc && buffer.w==px(width) && buffer.h==px(height) &&
           !GetUpdateRect(win,nullptr,FALSE);
}
void refreshTaskRow() {
    if(!canRefreshRow() || paintedLongCount!=TaskSummary().longCount) {
        invalidate();
        return;
    }
    paintTaskRow();
    present({0,px(height-footer),buffer.w,px(height-footer+taskHeight)});
}
void paintControls(time_t now) {
    paintHeader();
    int bottom=bodyHeight()-21,rail=sliderLength();
    box(21,bottom-1,rail,3,light?colors().rail:RGB(97,97,97),2);
    box(17+rail*transparency/80,bottom-4,9,9,colors().accent,5);
    if(sliding) label((to_wstring(transparency)+L"%").c_str(),21,bottom+5,rail,14,6,colors().text,DT_CENTER);
    auto query=displayedQuery();
    auto stamp=query?localTime(query):L"--:--";
    label(stamp.c_str(),trackLeft(),bottom-12,track,16,1,colors().text,DT_LEFT);
    paintTrack(now);
    paintRefresh();
    if(aiArrows()) {
        int gutter=view==Simple?22:16;
        int center=header+(viewHeight+(view==Simple?0:7))/2;
        label(L"‹",0,center-18,gutter,36,7,colors().text,DT_CENTER);
        label(L"›",width-gutter,center-18,gutter,36,7,colors().text,DT_CENTER);
    }
}
bool taskTicking=false;
UINT taskDelay=0;
bool taskTimeVisible(const TaskSummary& summary) {
    auto task=featuredTask();
    if(!task) return false;
    if(task->unread) return !summary.longCount && task->waiting() && unreadCount()==1;
    return summary.regular && summary.regular->started;
}
void syncTaskClock() {
    UINT delay=0;
    if(win && !schedule.paused()) {
        auto now=GetTickCount64();
        TaskSummary summary(now);
        if(taskTimeVisible(summary)) delay=1000;
        // When only badges are visible, wake at the first threshold crossing.
        for(auto& item:codexStatuses) {
            if(!item.running() || !item.started || item.longRunning(now)) continue;
            UINT remaining=UINT(longTaskMinutes*60000ULL-item.runTime(now));
            if(!delay || remaining<delay) delay=remaining;
        }
    }
    if(delay && (!taskTicking || delay!=taskDelay)) {
        taskTicking=SetTimer(win,TaskClock,delay,nullptr)!=0;
        taskDelay=delay;
    }
    if(!delay && taskTicking) {KillTimer(win,TaskClock);taskTicking=false;taskDelay=0;}
}
COLORREF memoryTone(int level) {
    constexpr COLORREF dark[]={RGB(74,210,146),RGB(251,216,82),RGB(255,151,63),RGB(255,91,98)};
    constexpr COLORREF pale[]={RGB(9,125,79),RGB(177,138,0),RGB(205,85,0),RGB(193,32,51)};
    return light?pale[level]:dark[level];
}
HWND memoryWindow=nullptr;
MemorySample detail;
MemoryReading sampleUsage(MemoryScope scope,MemorySample& point) {
    if(testing) {
        point.bytes={24*MiB,1560*MiB,12*GiB,800*MiB,400*MiB,336*MiB,0};
        return {point.bytes[int(scope)-1],32*GiB};
    }
    auto reading=measureMemory(scope,&point);
    if(!reading.total) {point=MemorySample{};return {};}
    point.approximate=reading.approximate;
    point.bytes[int(scope)-1]=reading.bytes;
    return reading;
}
wstring detailText() {
    auto now=GetTickCount64();
    if(!detail.at || now-detail.at>=sampleMs) {
        detail=MemorySample{};
        sampleUsage(MemoryScope::AI,detail);
        detail.at=now;
    }
    if(detail.bytes[AllAI]==missingBytes) return L"\nAI별 사용량을 확인할 수 없습니다.";
    wstring result=detail.approximate?L"\n\n앱별 사용량 (근삿값)":L"\n\n앱별 사용량";
    for(auto id:{WidgetRam,CodexRam,ClaudeRam,AgyRam,CopilotRam})
        result+=wstring(L"\n")+seriesNames[id]+L"    "+(detail.bytes[id]?memorySize(detail.bytes[id]):L"—");
    return result+L"\n일반 Node.js와 브라우저는 제외합니다.";
}
wstring memoryValue(bool tooltip) {
    if(!memory.total || memoryScope==MemoryScope::Off) return tooltip?L"메모리 정보를 가져올 수 없습니다":L"—";
    wchar_t pct[24];
    percent(pct,memory.ratio());
    wstring prefix=memory.approximate?L"약 ":L"";
    auto axis=memoryAxis();
    if(!tooltip) {
        if(memoryPercent) return prefix+pct;
        auto value=prefix+memorySize(memory.bytes);
        if(axis==memory.total) return value;
        auto scale=memorySize(axis);
        auto decimal=scale.find(L".0 ");
        if(decimal!=wstring::npos) scale.erase(decimal,2);
        if((axis>=GiB)==(memory.bytes>=GiB)) value.resize(value.size()-3);
        return value+L" / "+scale;
    }
    wstring scope=memoryScope==MemoryScope::PC?L"PC 전체":memoryScope==MemoryScope::AI?
        L"AI 프로그램 전체 (위젯 포함)":L"AI Meter Widget";
    auto text=scope+L" 메모리 사용량\n"+prefix+memorySize(memory.bytes)+L" / "+memorySize(memory.total)+L"  ("+pct+L")";
    text+=axis==memory.total?L"\n막대 기준은 전체 RAM입니다.":L"\n막대 눈금은 "+memorySize(axis)+L"까지이며 사용 한도가 아닙니다.";
    constexpr const wchar_t* names[]={L"초록",L"노랑",L"주황",L"빨강"};
    auto& levels=memoryLevels[int(memoryScope)-1];
    auto unit=memoryScope==MemoryScope::Widget?L" MB":memoryScope==MemoryScope::AI?L" GB":L"%";
    text+=wstring(L"\n현재 ")+names[memoryLevel()]+L" · 노랑 "+to_wstring(levels[0])+unit+
        L" · 주황 "+to_wstring(levels[1])+unit+L" · 빨강 "+to_wstring(levels[2])+unit+L" 이상";
    if(memoryDelay) text+=L"\n색상 상승 기준 "+to_wstring(memoryDelay)+L"초 유지";
    return text+detailText();
}
void paintMemoryChip(int x,int y,COLORREF face) {
    auto ink=colors().text;
    box(x,y,13,7,ink,2);
    box(x+1,y+1,11,5,face,1);
    for(int i:{2,6,10}) box(x+i,y+2,1,3,ink);
    for(int i:{2,4,8,10}) box(x+i,y+7,1,2,ink);
}
void paintMemory() {
    if(!memoryHeight()) return;
    int y=memoryTop(),start=memoryInset()+23,right=width-memoryInset();
    auto value=memoryValue(false);
    SIZE size{};
    SelectObject(buffer.dc,fonts[8]);
    GetTextExtentPoint32W(buffer.dc,value.c_str(),int(value.size()),&size);
    int end=right-unit(size.cx)-10;
    auto face=light?RGB(226,231,238):RGB(22,22,22);
    box(0,y,width,memoryRowHeight,face);
    paintMemoryChip(memoryChipCenter()-6,y+5,face);
    int level=memoryLevel();
    auto tone=memoryTone(level);
    box(start,y+8,end-start,4,light?RGB(188,197,210):colors().rail,2);
    if(memory.total && memory.bytes && end>start)
        box(start,y+8,max(1,int(std::round((end-start)*min(1.0,double(memory.bytes)/memoryAxis())))),4,tone,2);
    label(value.c_str(),end+2,y,right-end-2,memoryRowHeight,8,level>=2?tone:colors().strong,DT_RIGHT);
}
POINT hover{-1,-1};
void refreshMemory(bool periodic=false) {
    if(schedule.suspended || schedule.locked || (!memoryWindow && (!memoryHeight() || schedule.hidden))) return;
    auto scope=memoryWindow?MemoryScope::AI:memoryScope;
    MemorySample point;
    auto next=sampleUsage(scope,point);
    point.at=GetTickCount64();
    if(scope==MemoryScope::AI) detail=point;
    recordMemory(point);
    if(memoryWindow) InvalidateRect(memoryWindow,nullptr,FALSE);
    if(!memoryHeight() || schedule.hidden) return;
    if(next.total) next.bytes=point.bytes[int(memoryScope)-1];
    if(memoryScope==MemoryScope::PC) next.approximate=false;
    bool changed=next.bytes!=memory.bytes || next.total!=memory.total || next.approximate!=memory.approximate;
    memory=next;
    auto before=memoryHold.level;
    memoryHold.update(rawMemoryLevel(),memoryDelay,point.at);
    if(changed || before!=memoryHold.level) {
        // Keep the tooltip and settings changes on the full paint path.
        if(periodic && !onMemoryRow(hover.y) && canRefreshRow()) {
            paintMemory();
            present({0,px(memoryTop()),buffer.w,buffer.h});
        } else invalidate();
    }
}
// Track the chip without intercepting clicks or activating another window.
HWND chipTip=nullptr;
TOOLINFOW chipInfo{};
wstring chipText;
ULONGLONG chipEntered=0;
void hideChipTip() {
    chipEntered=0;
    if(chipTip) {
        DestroyWindow(chipTip);
        chipTip=nullptr;
        chipText.clear();
    }
}
void trackChipAt(int x,int y,ULONGLONG now) {
    if(!compactMini || schedule.paused() || !IsWindowEnabled(win) || !onMemoryIcon(x,y)) {
        hideChipTip();
        return;
    }
    if(!chipEntered) chipEntered=now;
    if(now-chipEntered<300) return;
    auto text=memoryValue(true);
    if(chipTip && text==chipText && IsWindowVisible(chipTip)) return;
    chipText=text;
    chipInfo.lpszText=chipText.data();
    if(!chipTip) {
        chipTip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,nullptr,
            WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,0,0,0,0,win,nullptr,GetModuleHandleW(nullptr),nullptr);
        chipInfo.cbSize=TTTOOLINFOW_V2_SIZE;chipInfo.hwnd=win;chipInfo.uId=1;
        chipInfo.uFlags=TTF_TRACK|TTF_TRANSPARENT;
        if(!SendMessageW(chipTip,TTM_ADDTOOLW,0,LPARAM(&chipInfo))) {hideChipTip();return;}
        SendMessageW(chipTip,TTM_SETMAXTIPWIDTH,0,px(350));
    } else SendMessageW(chipTip,TTM_UPDATETIPTEXTW,0,LPARAM(&chipInfo));
    POINT anchor{px(memoryChipCenter()),px(height+2)};
    ClientToScreen(win,&anchor);
    SendMessageW(chipTip,TTM_TRACKPOSITION,0,MAKELPARAM(anchor.x,anchor.y));
    SendMessageW(chipTip,TTM_TRACKACTIVATE,TRUE,LPARAM(&chipInfo));
}
int distanceToCard(int x,int y) {
    int dx=max({0,-x,x-width}),dy=max({0,-y,y-height});
    return int(std::round(std::hypot(dx,dy)));
}
UINT pointerInterval=0;
void syncPointer() {
    // Click-through windows get no WM_MOUSEMOVE. Poll faster near the card
    // and only use the shortest interval while crossing the fade range.
    bool active=compactMini && !schedule.paused();
    UINT interval=active?125:0;
    POINT p;
    if(active && IsWindowEnabled(win) && GetCursorPos(&p) && ScreenToClient(win,&p)) {
        int x=unit(p.x),y=unit(p.y),distance=distanceToCard(x,y);
        if(distance<160) interval=distance<fadeRange && distance!=pointerDistance?16:50;
        setPointerDistance(distance);
        trackChipAt(x,y,GetTickCount64());
    } else {
        setPointerDistance(fadeRange);
        hideChipTip();
    }
    if(interval==pointerInterval) return;
    if(!interval) KillTimer(win,PointerTimer);
    else if(!SetTimer(win,PointerTimer,interval,nullptr)) {
        setPointerDistance(fadeRange);
        return;
    }
    pointerInterval=interval;
}
void syncMemory() {
    if(memoryScope!=MemoryScope::Widget || schedule.paused()) helpers.reset();
    if(schedule.paused() || (!memoryWindow && memoryScope!=MemoryScope::AI)) nodeCache.items.clear();
    KillTimer(win,MemoryTimer);
    hideChipTip();
    if(!memoryHeight() || schedule.paused()) memoryHold={};
    if(!schedule.locked && !schedule.suspended && (memoryWindow || (memoryHeight() && !schedule.hidden))) {
        refreshMemory();
        if(!testing || memoryWindow) SetTimer(win,MemoryTimer,sampleMs,nullptr);
    }
}
// Panels can stay on another screen when the widget moves. Only exchange
// drawing resources during synchronous off-screen painting.
struct PanelScale {
    int scale=96,created=0;
    HFONT local[std::size(fontSizes)]{};
    void reset() {
        for(auto& font:local) {if(font) DeleteObject(font);font=nullptr;}
        created=0;
    }
    int logical(int n) const {return MulDiv(n,96,scale);}
    void adjust(RECT& rect,DWORD style) {
        scale=dpi;
        static auto adjustDpi=reinterpret_cast<BOOL(WINAPI*)(LPRECT,DWORD,BOOL,DWORD,UINT)>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"),"AdjustWindowRectExForDpi"));
        if(!perMonitor || !adjustDpi || !adjustDpi(&rect,style,FALSE,0,dpi))
            AdjustWindowRect(&rect,style,FALSE);
    }
    struct Paint {
        PanelScale& owner;
        int previous=dpi;
        Paint(PanelScale& panel,Buffer& surface):owner(panel) {
            if(panel.created!=panel.scale) {surface.reset();panel.reset();}
            dpi=panel.scale;
            std::swap(fonts,panel.local);
            if(!panel.created) {makeFonts();panel.created=dpi;}
        }
        ~Paint() {std::swap(fonts,owner.local);dpi=previous;}
    };
    void resize(HWND hwnd,WPARAM wp,LPARAM lp) {
        scale=HIWORD(wp);
        auto& r=*reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
        InvalidateRect(hwnd,nullptr,FALSE);
    }
};
#include "memory_window.h"
#include "usage_window.h"
void changeScale(int scale) {
    if(scale<=0 || scale==dpi) return;
    buffer.reset();
    frame.reset();
    hideChipTip();
    dpi=scale;
    makeFonts();
    if(tip) SendMessageW(tip,TTM_SETMAXTIPWIDTH,0,px(350));
}
void paintContents() {
    lines.clear();hits.clear();
    box(0,0,width,height,compactMini?colors().card:colors().background);
    auto now=time(nullptr);
    paintTaskRow();
    paintMemory();
    if(!compactMini) paintControls(now);
    if(view==Simple) {paintSimple();return;}
    int saved=SaveDC(buffer.dc);
    IntersectClipRect(buffer.dc,0,px(header),px(width),px(header+viewHeight));
    const int bottomEdge=header+viewHeight;
    auto visible=[&](int top,int h){return top<bottomEdge && top+h>header;};
    int y=header-scroll;
    for(size_t i:order) {
        auto& s=sources[i];
        if(!shown(i)) continue;
        int h=cardSize(s);
        y+=7;
        if(y>=bottomEdge) break;
        if(y+h<=header) {y+=h;continue;}
        if(!compactMini) box(15,y,width-30,h,colors().card,10);
        int top=y+(view==Mini?6:10);
        auto& plan=plans[i];
        if(visible(top,19)) {
            label(s.name.c_str(),25,top,108,19,view==Mini?2:3);
            if(compactMini) {
                auto state=queryState(i,now);
                wstring status=state?wstring(state)+(!online && external(i)?L"":L"…"):plan.idle(now)?L"대기":L"";
                bool hasPercent=std::any_of(s.rows.begin(),s.rows.end(),[](const Row& row){return row.left>=0;});
                int right=width-25;
                if(hasPercent) {
                    label(used?L"사용률":L"잔여율",right-56,top,56,19,0,colors().text,DT_RIGHT);
                    right-=50;
                }
                label(status.c_str(),120,top,right-120,19,0,colors().muted,DT_RIGHT);
            } else {
                SIZE size{};
                GetTextExtentPoint32W(buffer.dc,s.name.c_str(),int(s.name.size()),&size);
                int x=32+unit(size.cx);
                box(x,top,48,19,colors().button,6);
                label(L"⚙",x+2,top,16,19,5,colors().text,DT_CENTER);
                label((to_wstring(plan.minutes)+L"분").c_str(),x+18,top,27,19,6,colors().text,DT_CENTER);
                hits.push_back({{x,top,x+48,top+19},s.name+L" 자동 조회 간격",int(i)});
                int right=width-25;
                wstring status;
                if(s.dataTime && lastQuery-s.dataTime>=180) status+=localTime(s.dataTime);
                if(plan.idle(now)) status=L"대기";
                auto state=queryState(i,now);
                if(!online && external(i)) status=L"오프라인";
                else if(state) {
                    status=wstring(state)+L"…";
                    if(view==Mini && right-x-51<(current==int(i)?45:65)) status=L"…";
                }
                label(status.c_str(),x+51,top,right-x-51,19,0,!online && external(i)?colors().warning:colors().muted,DT_RIGHT);
                {
                    wstring detail=readingInfo(i);
                    if(plan.watching) detail+=(i==3 || i==4 || i==6)?L"  ·  로컬 활동 파일 감지 중":L"  ·  활동 감지 중";
                    else if(!testing) detail+=L"  ·  활동 감지 불가";
                    if(state) {detail+=L"  ·  ";detail+=state;}
                    else if(plan.idle(now)) detail+=L"  ·  30분 미사용으로 대기 중";
                    else if(plan.scheduled(now)) detail+=L"  ·  다음 조회 "+localTime(plan.next,true);
                    hits.push_back({{25,top,width-25,top+19},detail});
                }
            }
        }
        top+=19;
        if(!s.error.empty()) {
            if(visible(top,16)) label((s.error+(s.rows.empty()?L"":L" · 이전 값")).c_str(),25,top,width-50,16,0,colors().error);
            top+=16;
        }
        std::wstring_view group;
        bool folded=false;
        for(size_t j=0;j<s.rows.size() && top<bottomEdge;j++) {
            const auto& r=s.rows[j];
            if(group!=r.group) {
                group=r.group;
                folded=!compactMini && s.folded(r.group);
                if(!group.empty()) {
                    if(visible(top+2,21)) {
                        label(r.group.c_str(),25,top+6,width-72,16,view==Mini?0:1,colors().group);
                        if(!compactMini) {
                            label(folded?L"⌄":L"⌃",width-46,top+4,21,19,4,colors().text,DT_CENTER);
                            hits.push_back({{25,top+2,width-25,top+23},r.group+(folded?L" 펼치기":L" 접기"),int(i),r.group});
                        }
                    }
                    top+=22;
                }
            }
            if(folded) continue;
            top+=view==Mini?3:7;
            if(top>=bottomEdge) break;
            bool miniValue=pairedMini() && r.left>=0;
            int count=miniValue && s.paired(j)?2:1;
            int rowH=rowHeight(r);
            if(top+rowH<=header) {j+=count-1;top+=rowH;continue;}
            if(miniValue) {
                for(int k=0;k<count;k++) {
                    const auto& item=s.rows[j+k];
                    int col=count==1?25:31+114*k;
                    if(k) label(L"·",124,top,12,16,2,colors().muted,DT_CENTER);
                    label(item.label.c_str(),col,top,36,16,0,colors().muted);
                    lines.push_back({&item,top,{},plan.idle(now),col});
                    paintValue(lines.back());
                }
                j+=count-1;
                top+=16;
                continue;
            }
            label(r.label.c_str(),25,top,46,16,view==Mini?0:1,colors().muted);
            if(r.left<0) label(r.amount.c_str(),76,top,width-101,16,view==Mini?8:2,colors().strong,DT_RIGHT);
            else {
                bool idle=!compactMini && plan.idle(now);
                lines.push_back({&r,top,idle?L"—":until(r.reset,now),idle});
                paintValue(lines.back());
                auto countdown=lines.back().countdown;
                if(compactMini && r.reset>now) countdown+=L" 남음";
                int left=compactMini?73:width-164;
                label(countdown.c_str(),left,top,width-82-left,16,0,r.reset?colors().text:colors().muted,DT_RIGHT);
            }
            top+=rowH;
        }
        y+=h;
    }
    if(y==header) label(L"설정에서 AI를 연결하세요.",16,header+7,width-32,20,1,colors().muted);
    if(maxScroll) box(width-(aiArrows()?20:10),header+scroll*(viewHeight-24)/maxScroll,3,24,colors().muted,2);
    RestoreDC(buffer.dc,saved);
}

wstring hint(int x,int y);
void updateTip(const wstring& next);
void paintAll() {
    paintContents();
    if(!sliding && hover.x>=0 && hover.y>=0)
        updateTip(hover.x<width && hover.y<height?hint(hover.x,hover.y):L"");
}

void setOpacity(int n) {
    transparency=std::clamp(n,0,80);
    if(useRegion) SetLayeredWindowAttributes(win,0,widgetOpacity(),LWA_ALPHA);
    invalidate();
}
void setUsed(bool next) {
    if(next==used || visibleSource()==noSource) return;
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
    for(auto& l:lines) paintValue(l);
    RestoreDC(buffer.dc,saved);
    present({px(25),px(header),px(width-24),px(header+viewHeight)});
}
void armClock() {
    KillTimer(win,Clock);
    if(schedule.paused()) return;
    time_t now=time(nullptr),wait=LLONG_MAX;
    int next=compactMini?-1:upcoming(now);
    if(next>=0 && !trackBusy()) {
        auto& plan=plans[next];
        int period=plan.waking?12:60*plan.minutes;
        wait=plan.next-now-(plan.remaining(now,track)-1)*period/track;
    }
    if(!pairedMini()) for(auto& line:lines) {
        if(line.idle) continue;
        auto d=line.row->reset-now;
        if(d>0) wait=min(wait,d<60?d:d%(d>=86400?3600:60)+1);
    }
    if(wait!=LLONG_MAX) SetTimer(win,Clock,UINT(wait*1000),nullptr);
}
void beginPoll(bool force=true);
unsigned missingWatches=0;
bool watchTimerArmed=false;
// agy usage can touch its own conversation DB while running or exiting.
// Compare recovered writes against the same cutoff even after a delayed retry.
LONGLONG activityNotBefore(int index) {
    if(index!=2) return 0;
    if(current==1) return LLONG_MAX;
    constexpr LONGLONG unixEpochInSeconds=11644473600LL;
    return (plans[1].lastAttempt+10+unixEpochInSeconds)*10000000LL;
}
bool updateWatches() {
    if(testing) return false;
    static LONGLONG checked[4]{};
    auto stamp=fileClock();
    unsigned wanted=0,missing=0,resumed=0;
    auto connect=[&](int index,const wstring& path,FileWatch::Kind kind) {
        auto& watch=watches[index];
        unsigned bit=1u<<index;
        wanted|=bit;
        bool reconnect=(missingWatches&bit)!=0;
        if(watch.io.hEvent && (watch.location!=path || !watch.sameDirectory())) {
            watch.stop();
            reconnect=true;
        }
        if(!watch.start(path,kind)) {
            missing|=bit;
            if(!checked[index]) checked[index]=stamp;
            return false;
        }
        if(reconnect) {
            if(index==3) {
                for(size_t i=2;i<sources.size();i++)
                    if(watch.baseline[i].change>=checked[index]) resumed|=1u<<i;
            } else {
                auto since=max(checked[index],activityNotBefore(index));
                if(since<=stamp && watch.missedWrite(since)) resumed|=index==0?1u:2u;
            }
        }
        checked[index]=stamp;
        return true;
    };
    if(sources[0].selected) {
        auto home=env(L"CODEX_HOME");
        if(home.empty()) home=env(L"USERPROFILE")+L"\\.codex";
        plans[0].watching=connect(0,home+L"\\sessions",FileWatch::Sessions);
    }
    if(sources[1].selected) {
        auto home=env(L"USERPROFILE")+L"\\.gemini\\antigravity-cli";
        plans[1].watching=connect(1,home,FileWatch::History);
        if(connect(2,home+L"\\conversations",FileWatch::Conversations)) plans[1].watching=true;
    }
    bool local=false;
    for(size_t i=2;i<sources.size();i++) local|=sources[i].selected;
    if(local) {
        bool ok=connect(3,env(L"LOCALAPPDATA")+L"\\AiMeter",FileWatch::Local);
        for(size_t i=2;i<sources.size();i++) plans[i].watching=ok && sources[i].selected;
    }
    for(int i=0;i<4;i++) if(!(wanted&(1u<<i))) {
        watches[i].stop();
        checked[i]=0;
    }
    bool changed=missingWatches!=missing;
    missingWatches=missing;
    if(wanted && !schedule.paused()) {
        if(!watchTimerArmed) watchTimerArmed=SetTimer(win,CheckWatches,60000,nullptr)!=0;
    } else if(watchTimerArmed) {
        KillTimer(win,CheckWatches);
        watchTimerArmed=false;
    }
    auto now=time(nullptr);
    for(size_t i=0;i<sources.size();i++) if(sources[i].selected && (resumed&(1u<<i)))
        plans[i].activity(now);
    if(changed || resumed) invalidate();
    return changed || resumed;
}
void armPoll() {
    KillTimer(win,Poll);
    if(schedule.paused() || testing || current>=0) return;
    time_t now=time(nullptr),next=LLONG_MAX;
    for(size_t i=0;i<sources.size();i++) if(sources[i].selected && pollAllowed(i,now) && !plans[i].idle(now))
        next=min(next,plans[i].deadline());
    if(next==LLONG_MAX) return;
    if(next<=now) beginPoll(false);
    else SetTimer(win,Poll,UINT((next-now)*1000),nullptr);
}
// Clear each bit only when checking the file for a new read. Notifications
// received during the read must still force the following scheduled check.
unsigned dirtyFiles=fileProviders;
void onActivity() {
    auto now=time(nullptr);
    ActivityBatch confirmed;
    unsigned active=0;
    std::wstring paths[3];
    bool restart=false,history=false;
    // Drain ready completions without waiting. Bound work under continuous writes.
    for(int pass=0;pass<8;pass++) {
        bool read=false;
        for(int index=0;index<4;index++) {
            auto& watch=watches[index];
            if(!watch.io.hEvent || WaitForSingleObject(watch.io.hEvent,0)!=WAIT_OBJECT_0) continue;
            read=true;
            auto batch=watch.consume(activityNotBefore(index));
            if(batch.mask && watch.io.hEvent && !watch.sameDirectory()) {
                watch.stop();
                batch={};
            }
            if(!watch.io.hEvent) {
                missingWatches|=1u<<index;
                restart=true;
            }
            if(index==3) dirtyFiles|=batch.mask&fileProviders;
            active|=batch.mask;
            if(batch.unconfirmed) continue;
            if(index==1 && batch.mask) history=true;
            for(auto i:batch.ids) if(sources[i].selected) confirmed.add(i);
            if(!batch.lastPath.empty()) paths[index]=std::move(batch.lastPath);
        }
        if(!read) break;
    }
    bool restored=restart && updateWatches();
    auto& ids=confirmed.ids;
    if(ids.size()>1 && (confirmed.mask&3u)) {
        // Keep local notifications in arrival order. Merge the two other
        // providers by metadata only when different watches compete.
        std::array<LONGLONG,sources.size()> stamp{};
        if(history) stamp[1]=watches[1].baseline[1].change;
        for(int index:{0,2}) if(!paths[index].empty()) {
            auto& value=stamp[index==0?0:1];
            value=max(value,fileVersion(watches[index].root+paths[index]).change);
        }
        LONGLONG local=0;
        for(auto i:ids) if(i>=2) {
            auto change=watches[3].baseline[i].change;
            if(change) stamp[i]=local=max(local,change);
        }
        // Equal or unavailable timestamps retain notification order.
        if(std::all_of(ids.begin(),ids.end(),[&](size_t i){return stamp[i]!=0;}))
            std::stable_sort(ids.begin(),ids.end(),[&](size_t a,size_t b){return stamp[a]<stamp[b];});
    }
    bool changed=followActivities(ids) || restored;
    for(size_t i=0;i<sources.size();i++) if((active&(1u<<i)) && sources[i].selected) {
        auto& plan=plans[i];
        bool wasScheduled=plan.scheduled(now);
        changed|=plan.activity(now);
        changed|=wasScheduled!=plan.scheduled(now);
    }
    if(changed) {
        updateContent();
        if(!schedule.paused()) armPoll();
    }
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
        if(GetFileAttributesW(exe.c_str())!=INVALID_FILE_ATTRIBUTES) {
            // Limit Go parallelism only for this child. Respect user overrides.
            bool limit=env(L"GOMAXPROCS").empty();
            if(limit) SetEnvironmentVariableW(L"GOMAXPROCS",L"2");
            bool started=worker.start(exe,L"usage --json",{},cwd.c_str());
            if(limit) SetEnvironmentVariableW(L"GOMAXPROCS",nullptr);
            return started;
        }
    }
    return false;
}
// File-backed providers need no managed process when the input hasn't changed.
bool unchangedFile(size_t i) {
    static FileVersion previous[sources.size()]{};
    auto path=env(L"LOCALAPPDATA")+L"\\AiMeter\\"+(i==2?L"claude.json":L"custom.json");
    auto latest=fileVersion(path);
    if(!latest.change) return false;
    auto& old=previous[i];
    bool same=old==latest;
    old=latest;
    bool notified=(dirtyFiles&(1u<<i))!=0;
    dirtyFiles&=~(1u<<i);
    return !notified && same && !sources[i].rows.empty() && sources[i].error.empty();
}
void nextSource() {
    current=-1;
    if(schedule.paused() && pending) return;
    for(size_t i=0;i<sources.size();i++) {
        if(!(pending&(1u<<i))) continue;
        pending&=~(1u<<i);
        auto& source=sources[i];
        auto now=time(nullptr);
        if(!source.selected || !requested(i,now)) continue;
        bool manual=manualActive();
        if((fileProviders&(1u<<i)) && unchangedFile(i) && !manual) {
            plans[i].finish(time(nullptr),false);
            continue;
        }
        bool restoring=online && (reconnectMask&(1u<<i));
        if(restoring) reconnectMask&=~(1u<<i);
        localRead=i==0 && (!online || (!manual && !restoring && canUseSnapshot(now)));
        readingAgy=false;
        parsingAgyFrom=0;
        bool started=false;
        if(i==1 && !restoring && deferredAgy.fresh()) {
            parsingAgyFrom=deferredAgy.received;
            started=worker.start(helper,L"--read --agy-json",std::move(deferredAgy.raw));
            deferredAgy.clear();
        } else {
            if(!online && external(i) && !localRead) continue;
            readingAgy=i==1 && startAgy();
            started=readingAgy || worker.start(helper,localRead?L"--read snapshot":L"--read \""+source.name+L"\"");
        }
        if(!started) {
            queryFinished();
            source.error=L"AiMeterWidget.Forms.exe 실행 실패";
            plans[i].finish(time(nullptr),true);updateContent();continue;
        }
        current=int(i);
        syncRefresh();
        discard=false;
        SetTimer(win,ReadPipe,100,nullptr);
        invalidate();
        return;
    }
    manualUntil=0;
    syncRefresh();
    armPoll();
    invalidate();
}
void beginPoll(bool force) {
    if(testing || schedule.paused() || current>=0 || (force && !canRefresh())) return;
    KillTimer(win,Poll);
    updateWatches();
    manualUntil=force?GetTickCount64()+idleSeconds*1000ULL:0;
    for(size_t i=0;i<sources.size();i++)
        if(sources[i].selected && (force?(online || !external(i)):requested(i,time(nullptr)))) pending|=1u<<i;
    if(pending) nextSource();else armPoll();
}
bool setOnline(bool connected,time_t now) {
    if(online==connected) return false;
    online=connected;
    if(!online) {
        // Already launched processes may finish, but their stale responses must
        // not replace the last good reading or commit a failed attempt.
        if(current>=0 && external(current) && !localRead && !(current==1 && parsingAgyFrom))
            discard=true;
        pending&=fileProviders;
        if(deferredAgy.fresh()) pending|=1u<<1;
    } else deferredAgy.clear();
    for(size_t i=0;i<sources.size();++i) {
        if(!sources[i].selected || !external(i)) continue;
        if(!plans[i].idle(now) || current==int(i)) reconnectMask|=1u<<i;
    }
    if(online) pending|=reconnectMask;
    return true;
}
bool checkNetwork() {
    if(testing || schedule.paused()) return false;
    auto connected=network.read();
    // Recheck even with a subscription to recover from lost service events.
    SetTimer(win,CheckNetwork,network.subscribed()?60000:10000,nullptr);
    bool changed=connected && setOnline(*connected,time(nullptr));
    if(online && !updateAttempted) {
        updateAttempted=true;
        update.start(helper,L"--check-update");
    }
    return changed;
}
void networkChanged() {
    if(!checkNetwork()) return;
    syncRefresh();
    invalidate();
    if(current<0) {
        if(pending) nextSource();
        else armPoll();
    }
}
void pauseOrResume() {
    if(schedule.paused()) KillTimer(win,CheckNetwork);
    else checkNetwork();
    syncTaskClock();
    syncMemory();
    syncPointer();
    refreshPulse();
    updateWatches();
    syncRefresh();
    if(schedule.paused()) {
        KillTimer(win,Poll);KillTimer(win,Clock);KillTimer(win,Motion);
        moving=false;weight=used?1:0;
    } else {
        invalidate();
        if(pending && current<0 && !testing) nextSource();
        else armPoll();
    }
}
void setPassThrough(bool enabled);
void settingsChanged(const wstring& command) {
    if(readMemoryLevels(command)) {memoryHold={};syncMemory();invalidate();deferSave();return;}
    auto previousScope=memoryScope;
    auto previousDelay=memoryDelay;
    if(readMemoryOption(command)) {
        if(previousScope!=memoryScope || previousDelay!=memoryDelay) memoryHold={};
        syncMemory();layout();deferSave();return;
    }
    if(readPulseOption(command)) {refreshPulse();deferSave();return;}
    if(command==L"alerts=disconnected") {reportRegistration(false,false);return;}
    if(command==L"alerts=connected") {reportRegistration(true,true);return;}
    if(command==L"sound=on" || command==L"sound=off") {
        if(command==L"sound=on") codexOptions|=AlertSound;
        else codexOptions&=~AlertSound;
        deferSave();return;
    }
    if(command==L"pass=on" || command==L"pass=off") {
        setPassThrough(command==L"pass=on");
        return;
    }
    if(command==L"theme=light" || command==L"theme=dark" || command==L"theme=system") {
        applyTheme(command==L"theme=system"?Theme::System:command==L"theme=light"?Theme::Light:Theme::Dark);
        if(UsagePanel::window) InvalidateRect(UsagePanel::window,nullptr,FALSE);
        invalidate();deferSave();return;
    }
    if(command.find(L"transparency=")==0) {
        setOpacity(_wtoi(command.c_str()+13));deferSave();return;
    }
    if(command==L"used" || command==L"remaining") {setUsed(command==L"used");return;}
    if(command.empty() || (command[0]!=L'+' && command[0]!=L'-')) return;
    for(size_t i=0;i<sources.size();i++) {
        auto& s=sources[i];
        if(s.name!=command.substr(1)) continue;
        s.selected=command[0]==L'+';
        if(!s.selected && browsing==i) browsing=noSource;
        if(s.selected && !online && external(i)) reconnectMask|=1u<<i;
        else if(s.selected) pending|=1u<<i;
        else {
            reconnectMask&=~(1u<<i);
            pending&=~(1u<<i);
            if(i==1) deferredAgy.clear();
            if(current==int(i)) discard=true;
            s.rows.clear();s.error.clear();s.queried=s.dataTime=0;s.dataMillis=0;
            resetAlerts.remove(s.name,true);
            syncResets();
        }
        lastQuery=0;
        for(auto& item:sources) lastQuery=max(lastQuery,item.queried);
        layout();save();
        int minutes=plans[i].minutes;
        plans[i]={};
        plans[i].interval(minutes);
        plans[i].lastActivity=time(nullptr);
        updateWatches();
        syncRefresh();
        if(current<0 && pending && !testing) nextSource();
        else armPoll();
        break;
    }
}
void applySettingsBatch() {
    // Keep partial lines for the next read and apply only the last slider event.
    size_t start=0;
    wstring opacity;
    for(;;) {
        auto end=dialog.bytes.find('\n',start);
        if(end==std::string::npos) break;
        auto cmd=decodeUtf8(dialog.bytes.substr(start,end-start));
        if(!cmd.empty() && cmd.back()==L'\r') cmd.pop_back();
        if(cmd.find(L"transparency=")==0) opacity=std::move(cmd);
        else settingsChanged(cmd);
        start=end+1;
    }
    dialog.bytes.erase(0,start);
    if(!opacity.empty()) settingsChanged(opacity);
}
void readWorker() {
    if(worker.process) {
        if(worker.collect()) {
            queryFinished();
            if(readingAgy && !discard) {
                readingAgy=false;
                auto raw=std::move(worker.bytes);
                worker.close();
                if(schedule.paused() && !worker.overflow && !raw.empty()) {
                    deferredAgy.keep(std::move(raw));
                    pending|=1u<<current;
                    current=-1;
                    KillTimer(win,ReadPipe);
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
                        plans[current].lastDirect=0;
                        pending|=1u<<current;
                        nextSource();
                        if(!worker.process) KillTimer(win,ReadPipe);
                        return;
                    }
                }
                auto now=time(nullptr);
                bool hadData=!source.rows.empty();
                bool changed=source.accept(message,now);
                if(current==1 && parsingAgyFrom && source.error.empty()) {
                    source.dataTime=source.queried=parsingAgyFrom;
                    source.dataMillis=0;
                }
                UsagePanel::record(source,now);
                if(resetsEnabled) {
                    resetAlerts.observe(source,now);
                    syncResets();
                }
                if((current==3 || current==4 || current==6) && hadData && changed && source.error.empty()) {
                    plans[current].activity(now);
                    followActivity(current);
                }
                plans[current].finish(now,!localRead);
                lastQuery=max(source.queried,lastQuery);
            }
            worker.close();
            updateContent();nextSource();
        } else if(GetTickCount64()-worker.started>45000) {
            TerminateProcess(worker.process,1);
        }
    }
    if(!worker.process) KillTimer(win,ReadPipe);
}
bool settingsQueued=false;
void readSettings() {
    KillTimer(win,ReadSettings);
    settingsQueued=false;
    if(!dialog.process) return;
    bool done=dialog.collect();
    applySettingsBatch();
    if(done) {flushSave();dialog.close();EnableWindow(win,TRUE);probeRegistration();}
}
HWND settingsWindow() {
    if(!dialog.process) return nullptr;
    HWND popup=GetWindow(win,GW_ENABLEDPOPUP);
    DWORD pid=0;
    if(popup && popup!=win) GetWindowThreadProcessId(popup,&pid);
    return pid && pid==GetProcessId(dialog.process)?popup:nullptr;
}
void openSettings(bool connect=false) {
    if(dialog.process) {
        if(auto window=settingsWindow()) {
            SetForegroundWindow(window);
            if(connect) PostMessageW(window,ConnectRequested,0,0);
        }
        return;
    }
    auto args=L"--settings "+to_wstring(GetCurrentProcessId())+L" "+to_wstring(INT_PTR(win))+L" --native";
    if(connect) args+=L" --connect-ai";
    if(helperError) args+=L" helperError="+to_wstring(helperError);
    args+=L" transparency="+to_wstring(transparency);
    args+=L" ";args+=memoryKeys[int(memoryScope)];
    args+=L" memoryLevels="+formatLevels(memoryLevels)+L" memoryDefaults="+formatLevels(defaultLevels);
    args+=L" memoryDelay="+to_wstring(memoryDelay);
    if(memoryPercent) args+=L" memoryUnit=percent";
    args+=L" widgetPulse="+to_wstring(widgetPulse)+L" trayPulse="+to_wstring(trayPulse);
    if(theme==Theme::Light) args+=L" --light";
    if(theme==Theme::System) args+=L" --system-theme";
    if(used) args+=L" used";
    for(auto& s:sources) if(s.selected) args+=L" \""+s.name+L"\"";
    if(dialog.start(helper,args)) {
        EnableWindow(win,FALSE);
    } else MessageBoxW(win,L"AiMeterWidget.Forms.exe 파일을 확인하세요.",L"AI Meter Widget",MB_ICONWARNING);
}
void hide() {
    schedule.hidden=true;pauseOrResume();ShowWindow(win,SW_HIDE);
    lines.clear();hits.clear();buffer.reset();frame.reset();
}
void restore() {
    schedule.hidden=false;ShowWindow(win,SW_SHOWNOACTIVATE);pauseOrResume();
}
bool applyPassThrough(bool enabled) {
    auto style=GetWindowLongPtrW(win,GWL_EXSTYLE);
    if(bool(style&WS_EX_TRANSPARENT)!=enabled &&
       SetWindowLongPtrW(win,GWL_EXSTYLE,style^WS_EX_TRANSPARENT)) {
        if(tip) SendMessageW(tip,TTM_POP,0,0);
        if(enabled) {
            beforePass=view;
            view=Mini;
        } else view=beforePass;
        scroll=0;
        return true;
    }
    return false;
}
void setPassThrough(bool enabled) {
    if(applyPassThrough(enabled)) {
        layout();
        syncMemory();
        syncPointer();
        save();
        UpdateWindow(win);
        if(activeMenu) CheckMenuItem(activeMenu,TogglePassThrough,MF_BYCOMMAND|(enabled?MF_CHECKED:MF_UNCHECKED));
    }
    if(auto window=settingsWindow()) PostMessageW(window,PassThroughChanged,0,0);
}
HMENU widgetMenu() {
    auto menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,Settings,helperError?L"설정 · 알림 도우미 업데이트 실패":L"설정");
    AppendMenuW(menu,MF_STRING|(clickThrough()?MF_CHECKED:MF_UNCHECKED),TogglePassThrough,L"클릭 투과 모드");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING|(canRefresh()?MF_ENABLED:MF_GRAYED),Refresh,L"새로 고침");
    AppendMenuW(menu,MF_STRING,ConnectAi,L"AI 작업 알림 연결");
    appendCodexStatuses(menu);
    AppendMenuW(menu,MF_STRING,MemoryView,L"메모리");
    AppendMenuW(menu,MF_STRING,UsageView,L"사용량 통계");
    AppendMenuW(menu,MF_STRING|(resetsEnabled?MF_CHECKED:MF_UNCHECKED),ToggleResets,L"한도 초기화 알림");
    if(schedule.hidden) AppendMenuW(menu,MF_STRING,ShowWidget,L"위젯 표시");
    else AppendMenuW(menu,MF_STRING,Hide,L"트레이로 숨기기");
    if(!availableRelease.empty())
        AppendMenuW(menu,MF_STRING,ReleasePage,(L"새 버전 "+availableRelease+L" 보기").c_str());
    AppendMenuW(menu,MF_STRING,Exit,L"종료");
    return menu;
}
void popup(bool fromTray=false,bool tasks=false,TaskFilter filter=TaskFilter::All) {
    if(activeMenu || (!fromTray && !IsWindowEnabled(win))) return;
    // The modal settings window normally disables its owner. The tray menu
    // needs an enabled owner for foreground activation and keyboard input.
    bool modal=fromTray && !IsWindowEnabled(win);
    if(modal) EnableWindow(win,TRUE);
    auto menu=tasks?taskMenu(filter):widgetMenu();
    POINT pt;GetCursorPos(&pt);
    SetForegroundWindow(win);
    activeMenu=menu;
    int chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,win,nullptr);
    activeMenu=nullptr;
    DestroyMenu(menu);
    if(modal && dialog.process) {
        EnableWindow(win,FALSE);
        if(auto window=settingsWindow()) SetForegroundWindow(window);
    }
    if(fromTray) PostMessageW(win,WM_NULL,0,0);
    if(chosen) SendMessageW(win,WM_COMMAND,chosen,0);
}
CodexStatus* entryAt(int y) {
    int offset=y-(height-footer+36);
    if(offset<0 || offset>=pageSize*entryHeight || offset%entryHeight>=37) return nullptr;
    return taskAt(taskPage*pageSize+offset/entryHeight);
}
int pageStep(int x) {
    if(unreadCount()<=pageSize) return 0;
    if(TaskSummary().rightPanel()!=TaskFilter::All) {
        if(x>=10 && x<28) return -1;
        if(x>=taskDivider()-23 && x<taskDivider()-5) return 1;
        return 0;
    }
    if(x>=width-134 && x<width-108) return -1;
    if(x>=width-70 && x<width-44) return 1;
    return 0;
}
wstring hint(int x,int y) {
    if(onMemoryRow(y)) return onMemoryIcon(x,y)?memoryValue(true):L"";
    if(onTaskRow(y)) {
        TaskSummary summary;
        if(summary.rightPanel()!=TaskFilter::All && y<height-footer+taskHeight) {
            if(x>=taskDivider()) {
                if(summary.longCount) return L"장기 작업 "+to_wstring(summary.longCount)+L"건 · 클릭하여 목록 보기";
                return L"작업 중 "+to_wstring(summary.regularCount)+L"건 · 클릭하여 목록 보기";
            }
            if(!unreadCount()) return summary.regular?taskHint(summary.regular):L"미확인 없음 · 전체 작업 보기";
        }
        if(taskList==TaskList::Closed) return taskHint();
        if(auto item=entryAt(y)) return x>=width-44?L"확인 처리":taskHint(item);
        if(pageStep(x)) return pageStep(x)<0?L"이전 페이지":L"다음 페이지";
        return L"알림 접기";
    }
    if(y<header) {
        if(x>=width-menuOffset) return L"메뉴";
        if(x>=width-viewOffset) return view==Simple?L"기본 보기":view==Mini?L"심플 보기":L"미니 보기";
        if(x>=width-scopeOffset) return single?L"전체 AI 보기":L"AI 한 개씩 보기";
        if(x>=metricStart && x<metricStart+56 && visibleSource()!=noSource) return used?L"잔여율로 전환":L"사용률로 전환";
        if(x<metricStart && unreadCount()) return L"AI 미확인 "+to_wstring(unreadCount())+L"건 · 메뉴에서 확인";
    } else if(y>=height-footer) {
        if(x>=width-42) return refreshStatus();
        if(x>=trackLeft()-1) return refreshHint(time(nullptr));
        return onSlider(x,y)?opacityHint():L"";
    } else {
        if(int step=arrow(x)) {
            if(aiArrows()) return (step<0?L"이전 AI · ":L"다음 AI · ")+sources[adjacent(step)].name;
            return step>0?L"다음 항목":L"이전 항목";
        }
        for(auto& l:lines) if(y>=l.y && y<l.y+16 && (view!=Mini || (x>=l.x && x<l.x+93))) {
            auto reset=l.row->reset;
            return reset?L"한도 초기화까지 "+until(reset,time(nullptr))+L"  ·  "+localTime(reset,true):L"초기화 정보 없음";
        }
        for(auto& h:hits) if(PtInRect(&h.bounds,{x,y})) return h.hint;
    }
    return {};
}
void updateTip(const wstring& next) {
    if(next!=tipText) {
        tipText=next;
        tipInfo.lpszText=tipText.data();
        SendMessageW(tip,TTM_UPDATETIPTEXTW,0,LPARAM(&tipInfo));
        SendMessageW(tip,TTM_UPDATE,0,0);
    }
}
void syncRefresh() {
    KillTimer(win,Cooldown);
    if(activeMenu) EnableMenuItem(activeMenu,Refresh,MF_BYCOMMAND|(canRefresh()?MF_ENABLED:MF_GRAYED));
    if(schedule.paused()) return;
    auto now=GetTickCount64();
    if(visibleSource()!=noSource && current<0 && now<refreshReady)
        SetTimer(win,Cooldown,UINT((refreshReady-now-1)%1000+1),nullptr);
    POINT p;
    if(tip && GetCursorPos(&p) && WindowFromPoint(p)==win && ScreenToClient(win,&p)
            && unit(p.x)>=width-42 && unit(p.y)>=bodyHeight()-controlHeight && unit(p.y)<bodyHeight()) {
        updateTip(refreshStatus());
        SetCursor(LoadCursorW(nullptr,canRefresh()?IDC_HAND:IDC_ARROW));
    }
}
void mouseMove(int x,int y) {
    if(hover.x<0) {
        TRACKMOUSEEVENT trackMouse{sizeof(TRACKMOUSEEVENT),TME_LEAVE,win,0};
        TrackMouseEvent(&trackMouse);
    }
    hover={x,y};
    if(sliding) {
        setOpacity(MulDiv(x-21,80,sliderLength()));
        updateTip(opacityHint());
        return;
    }
    auto next=hint(x,y);
    updateTip(next);
    for(auto& h:hits) if(y>=header && y<height-footer && PtInRect(&h.bounds,{x,y})) {
        if(h.provider>=0) SetCursor(LoadCursorW(nullptr,IDC_HAND));
        break;
    }
    if(onTaskRow(y) || (y>=header && y<height-footer && arrow(x)) ||
        (y<header && (x>=width-scopeOffset || (x>=metricStart && x<metricStart+56 && visibleSource()!=noSource))) ||
        (y>=bodyHeight()-controlHeight && y<bodyHeight() && ((x>=width-42 && canRefresh()) || onSlider(x,y))))
        SetCursor(LoadCursorW(nullptr,IDC_HAND));
}
void browse(int step) {
    auto next=adjacent(step);
    if(next==noSource) return;
    browsing=next;
    firstRing=scroll=wheelDelta=0;
    updateContent();
}
void toggle() {
    view=view==Full?Mini:view==Mini?Simple:Full;
    firstRing=scroll=wheelDelta=0;
    layout();save();
}
void intervalMenu(int i) {
    auto menu=CreatePopupMenu();
    auto& plan=plans[i];
    for(int m:intervals)
        AppendMenuW(menu,MF_STRING,m,(to_wstring(m)+L"분").c_str());
    CheckMenuRadioItem(menu,1,15,plan.minutes,MF_BYCOMMAND);
    if(plan.idle(time(nullptr))) {
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,100,L"자동 조회 재개");
    }
    POINT pt;GetCursorPos(&pt);
    SetForegroundWindow(win);
    int chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,win,nullptr);
    DestroyMenu(menu);
    if(!chosen || !sources[i].selected) return;
    if(chosen==100) {
        plan.lastActivity=time(nullptr);
        plan.next=0;
    } else {plan.interval(chosen);save();}
    armPoll();invalidate();
}
void selectSession(const wstring& session);
void updateCodexAlerts(const CodexStatus* alert);
void clickTasks(int x,int y) {
    if(y<height-footer+taskHeight && x>=taskDivider()) {
        auto filter=TaskSummary().rightPanel();
        if(filter!=TaskFilter::All) {popup(false,true,filter);return;}
    }
    if(unreadCount()<2) {popup(false,true);return;}
    if(taskList==TaskList::Closed) {
        taskList=TaskList::Open;
        layout();
        return;
    }
    if(y<height-footer+taskHeight) {
        int step=pageStep(x);
        if(step) {
            int pages=(unreadCount()+pageSize-1)/pageSize;
            int page=(taskPage+step+pages)%pages;
            closeTasks();
            taskList=TaskList::Open;
            taskPage=page;
            invalidate();
        } else {closeTasks();layout();}
        return;
    }
    auto item=entryAt(y);
    if(!item) return;
    if(x>=width-44) {
        item->unread=false;
        updateCodexAlerts(nullptr);
    } else if(!item->tab.empty()) selectSession(item->session);
    else popup(false,true);
}
void click(int x,int y,bool twice) {
    // After a tall card shrinks, its old arrow can land over a footer control.
    static int navX=0,navY=0;
    static ULONGLONG navUntil=0;
    auto now=GetTickCount64();
    if(y>=height-footer && now<navUntil && abs(x-navX)<=GetSystemMetrics(SM_CXDOUBLECLK)
       && abs(y-navY)<=GetSystemMetrics(SM_CYDOUBLECLK)) return;
    navUntil=0;
    if(onMemoryRow(y)) {openMemoryWindow();return;}
    if(onTaskRow(y)) {if(!twice) clickTasks(x,y);return;}
    if(y<header) {
        if(x>=width-menuOffset) popup();
        else if(x>=width-viewOffset) toggle();
        else if(x>=width-scopeOffset) {
            single=!single;browsing=noSource;
            firstRing=scroll=wheelDelta=0;
            layout();save();
        }
        else if(x>=metricStart && x<metricStart+56) setUsed(!used);
        else if(twice) toggle();
        else {ReleaseCapture();SendMessageW(win,WM_NCLBUTTONDOWN,HTCAPTION,GetMessagePos());}
    } else if(y>=height-footer) {
        if(x>=width-42) beginPoll();
        else if(onSlider(x,y)) {sliding=true;SetCapture(win);mouseMove(x,y);}
    } else {
        if(int step=arrow(x)) {
            if(aiArrows()) {
                navX=x;navY=y;navUntil=now+GetDoubleClickTime();
                browse(step);
            } else shiftRings(step);
            return;
        }
        for(auto& h:hits) if(PtInRect(&h.bounds,{x,y})) {
            if(h.provider<0) return;
            if(!h.nextPeriod.empty()) {
                sources[h.provider].periods[h.group]=h.nextPeriod;
                invalidate();save();
            } else if(!h.group.empty()) {
                auto& s=sources[h.provider];
                s.toggleGroup(h.group);
                layout();save();
            } else intervalMenu(h.provider);
            return;
        }
    }
}

constexpr UINT checkTerminalFocus=WM_APP+4;
HWINEVENTHOOK foregroundHook=nullptr,titleHook=nullptr;
wstring balloonSession;
unsigned balloonTrace=0;
ULONGLONG balloonStarted=0;
enum class Notice {None, Reset, Release, Helper};
Notice activeNotice=Notice::None;
bool balloonBusy() {
    return (activeNotice!=Notice::None || !balloonSession.empty()) && GetTickCount64()-balloonStarted<30000;
}
bool showNotice(const wchar_t* title,const wstring& message,Notice kind) {
    QUERY_USER_NOTIFICATION_STATE state;
    if(balloonBusy() || FAILED(SHQueryUserNotificationState(&state)) || state!=QUNS_ACCEPTS_NOTIFICATIONS) return false;
    auto notice=tray;
    notice.uFlags=NIF_INFO|NIF_REALTIME;
    notice.dwInfoFlags=NIIF_INFO|NIIF_RESPECT_QUIET_TIME|NIIF_NOSOUND;
    wcscpy(notice.szInfoTitle,title);
    wcsncpy(notice.szInfo,message.c_str(),std::size(notice.szInfo)-1);
    notice.szInfo[std::size(notice.szInfo)-1]=0;
    if(!Shell_NotifyIconW(NIM_MODIFY,&notice)) return false;
    balloonSession.clear();
    balloonTrace=0;
    activeNotice=kind;
    balloonStarted=GetTickCount64();
    return true;
}
bool showResetNotice(const wstring& message) {
    return showNotice(L"한도 초기화 예정 시각 도달",message,Notice::Reset);
}
void acceptRelease(wstring result) {
    bool fresh=result.find(L"+")==0;
    if(fresh) result.erase(0,1);
    if(result.size()<6 || result.size()>32 || result[0]!=L'v' ||
       result.find_first_not_of(L"0123456789.",1)!=wstring::npos) return;
    availableRelease=result;
    if(fresh && !schedule.paused())
        showNotice(L"AI Meter Widget 새 버전",result+L" 출시 · 클릭하여 GitHub에서 확인",Notice::Release);
}
// A normal probe sends one registration byte. An optional second byte describes an update failure.
void acceptRegistration(const std::string& result) {
    if(result.empty() || result.size()>2 || (result[0]!=0 && result[0]!=1)) return;
    auto previous=helperError;
    helperError=result.size()==2?static_cast<unsigned char>(result[1]):0;
    reportRegistration(result[0]==1,false);
    if(helperError && helperError!=previous && tray.hWnd && !testing && !schedule.paused())
        showNotice(L"작업 알림 도우미 업데이트 실패",
            L"클릭하여 설정에서 원인과 해결 방법을 확인하세요. 설정을 닫으면 다시 시도합니다.",Notice::Helper);
}
void openRelease() {
    if(!availableRelease.empty())
        ShellExecuteW(win,L"open",L"https://github.com/BrokenMental/CPP-ai_meter-widget/releases/latest",nullptr,nullptr,SW_SHOWNORMAL);
}
void syncResets() {
    KillTimer(win,ResetTimer);
    if(testing || !resetsEnabled || !tray.hWnd) return;
    auto now=time(nullptr);
    auto next=resetAlerts.dispatch(now,schedule,showResetNotice);
    if(next!=LLONG_MAX) SetTimer(win,ResetTimer,UINT(min<time_t>(next-now,86400)*1000),nullptr);
}

void CALLBACK terminalChanged(HWINEVENTHOOK,DWORD event,HWND window,LONG object,LONG,DWORD,DWORD) {
    if(event==EVENT_OBJECT_NAMECHANGE && (object!=OBJID_WINDOW || window!=GetForegroundWindow())) return;
    if(win) PostMessageW(win,checkTerminalFocus,0,0);
}
void watchTerminalFocus(bool needed) {
    // Console hosts can omit the foreground WinEvent. Poll only while a console needs attention.
    static bool checkingConsole=false;
    bool pending=needed && std::any_of(codexStatuses.begin(),codexStatuses.end(),
        [](const CodexStatus& item){return item.unread && item.console();});
    if(pending && !checkingConsole) checkingConsole=SetTimer(win,CheckConsole,500,nullptr)!=0;
    if(!pending && checkingConsole) {KillTimer(win,CheckConsole);checkingConsole=false;}
    if(!needed) {
        if(foregroundHook) UnhookWinEvent(foregroundHook);
        if(titleHook) UnhookWinEvent(titleHook);
        foregroundHook=titleHook=nullptr;
        return;
    }
    constexpr DWORD flags=WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS;
    if(!foregroundHook) foregroundHook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,
        nullptr,terminalChanged,0,0,flags);
    if(!titleHook) titleHook=SetWinEventHook(EVENT_OBJECT_NAMECHANGE,EVENT_OBJECT_NAMECHANGE,
        nullptr,terminalChanged,0,0,flags);
}
wstring consoleIdentity(HWND window) {
    wchar_t name[64]{};
    DWORD pid=0;
    if(!IsWindowVisible(window) || !GetClassNameW(window,name,64) || wcscmp(name,L"ConsoleWindowClass") ||
       !GetWindowThreadProcessId(window,&pid)) return {};
    auto host=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!host) return {};
    FILETIME created,exitTime,kernel,user;
    bool ok=GetProcessTimes(host,&created,&exitTime,&kernel,&user);
    CloseHandle(host);
    if(!ok) return {};
    wchar_t key[34]{};
    swprintf(key,34,L"c%08lx%08lx%08lx%08lx",HandleToULong(window),pid,created.dwHighDateTime,created.dwLowDateTime);
    return key;
}
bool wezTermWindow(HWND window) {
    DWORD pid=0;
    if(!GetWindowThreadProcessId(window,&pid)) return false;
    auto host=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!host) return false;
    wchar_t path[1024]{};
    DWORD size=1024;
    bool ok=QueryFullProcessImageNameW(host,0,path,&size);
    CloseHandle(host);
    if(!ok) return false;
    auto base=wcsrchr(path,L'\\');
    return base && !_wcsicmp(base+1,L"wezterm-gui.exe");
}
void checkFocusedSession() {
    if(schedule.locked || schedule.suspended) return;
    auto window=GetForegroundWindow();
    wchar_t name[64]{},title[128]{};
    if(!window || IsIconic(window) || !GetClassNameW(window,name,64)) return;
    wstring key;
    if(!wcscmp(name,L"ConsoleWindowClass")) key=consoleIdentity(window);
    else if(GetWindowTextW(window,title,128)>0 && wcslen(title)<=24 &&
            std::any_of(codexStatuses.begin(),codexStatuses.end(),[&](const CodexStatus& item) {
                return item.unread && !item.console() && item.tabTitle()==title;
            }) && (!wcscmp(name,L"CASCADIA_HOSTING_WINDOW_CLASS") || wezTermWindow(window))) key=title;
    if(window==GetForegroundWindow()) readFocusedTab(key);
}
void selectSession(const wstring& session) {
    for(const auto& item:codexStatuses) {
        if(item.session!=session || item.tab.empty() || item.event==L"end") continue;
        if(item.console()) {
            auto window=static_cast<HWND>(ULongToHandle(wcstoul(item.tab.substr(1,8).c_str(),nullptr,16)));
            if(consoleIdentity(window)!=item.tab) return;
            if(IsIconic(window)) ShowWindowAsync(window,SW_RESTORE);
            SetForegroundWindow(window);
            return;
        }
        Child selector;
        if(selector.start(helper,L"--select-tab "+item.tabTitle()))
            AllowSetForegroundWindow(GetProcessId(selector.process));
        return;
    }
}
Child tabWatcher;
bool directPending() {
    return std::any_of(codexStatuses.begin(),codexStatuses.end(),
        [](const CodexStatus& item){return item.unread && item.direct();});
}
void updateCodexAlerts(const CodexStatus* alert) {
    if(!win || !tray.hWnd) {syncTaskClock();return;}
    int before=unreadCount();
    checkFocusedSession();
    syncTaskClock();
    if(alert || before!=unreadCount() || footer!=footerHeight() || taskPage*pageSize>=max(1,unreadCount()))
        syncTaskList(alert && alert->unread);
    if(directPending() && (!tabWatcher.process || tabWatcher.collect())) {
        tabWatcher.close();
        tabWatcher.start(helper,L"--watch-tabs "+to_wstring(UINT_PTR(win)));
    }
    watchTerminalFocus(std::any_of(codexStatuses.begin(),codexStatuses.end(),
        [](const CodexStatus& item){return item.unread && !item.tab.empty();}));
    refreshPulse();
    if(testing || !alert || !alert->unread || schedule.locked || schedule.suspended) return;
    if(audible(alert))
        PlaySoundW(reinterpret_cast<LPCWSTR>(alertWave().data()),nullptr,SND_ASYNC|SND_MEMORY|SND_NODEFAULT);
    // The tray callback carries no notification ID. Keep one click target per balloon.
    if(balloonBusy()) return;
    QUERY_USER_NOTIFICATION_STATE state;
    if(FAILED(SHQueryUserNotificationState(&state)) || state!=QUNS_ACCEPTS_NOTIFICATIONS) return;
    auto notice=tray;
    notice.uFlags=NIF_INFO|NIF_REALTIME;
    notice.dwInfoFlags=NIIF_INFO|NIIF_RESPECT_QUIET_TIME;
    notice.dwInfoFlags|=NIIF_NOSOUND;
    auto caption=alert->displayName()+L" · "+statusName(alert->event);
    wcscpy(notice.szInfoTitle,caption.c_str());
    auto id=alert->shortId();
    wcscpy(notice.szInfo,(alert->project+L" · "+id).c_str());
    auto session=alert->session;
    auto number=alert->traceNumber;
    auto event=alert->event;
    if(Shell_NotifyIconW(NIM_MODIFY,&notice)) {
        if(number) codexLog.record(number,L"banner_"+event);
        balloonTrace=number;
        balloonSession=session;
        activeNotice=Notice::None;
        balloonStarted=GetTickCount64();
    }
}

LRESULT CALLBACK proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    if(message==taskbarCreated && taskbarCreated) {Shell_NotifyIconW(NIM_ADD,&tray);return 0;}
    switch(message) {
    case WM_APP+7:return testing?frame.lastAlpha:-1;
    case connectivityChanged:
        // Preview can exercise the rendering without touching the PC network.
        if(testing) {online=wp!=0;invalidate();}
        else networkChanged();
        return 0;
    case SoundChanged:return (codexOptions&AlertSound)!=0;
    case checkTerminalFocus:
        updateCodexAlerts(nullptr);
        return 0;
    case WM_COPYDATA: {
        auto packet=reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if(packet && packet->dwData==0x41494D32) {
            if(packet->lpData && packet->cbData==33*sizeof(wchar_t) && !schedule.locked && !schedule.suspended) {
                wstring id(static_cast<const wchar_t*>(packet->lpData),33);
                if(id[0]==L'u' && readFocusedTab(id)) updateCodexAlerts(nullptr);
            }
            if(directPending()) return TRUE;
            tabWatcher.close();
            return FALSE;
        }
        const CodexStatus* alert=nullptr;
        if(!lp || !receiveCodexStatus(*reinterpret_cast<const COPYDATASTRUCT*>(lp),alert)) return FALSE;
        // The visible task can change without a change in the unread count.
        if(win) invalidate();
        updateCodexAlerts(alert);
        return TRUE;
    }
    case WM_SETTINGCHANGE:
        if(win && wp==SPI_SETWORKAREA) layout(true);
        [[fallthrough]];
    case WM_THEMECHANGED:
        checkAlertMotion();
        if(theme==Theme::System) {
            applyTheme(theme);
            InvalidateRect(hwnd,nullptr,FALSE);
        }
        break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        auto dc=BeginPaint(hwnd,&ps);
        if(width && height) {
            buffer.init(dc);
            paintAll();
            present({0,0,buffer.w,buffer.h});
            armClock();
        }
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        if(width && height) {
            buffer.init((HDC)wp);paintAll();
            RECT full{0,0,buffer.w,buffer.h};
            bool rounded=frame.dc && frame.w==buffer.w && frame.h==buffer.h && frame.copy(buffer.dc,full);
            BitBlt((HDC)wp,0,0,buffer.w,buffer.h,rounded?frame.dc:buffer.dc,0,0,SRCCOPY);
        }
        return 0;
    case SettingsReady:
        // Coalesce slider messages for one frame without polling an idle dialog.
        if(dialog.process && !settingsQueued) {
            settingsQueued=SetTimer(win,ReadSettings,16,nullptr)!=0;
            if(!settingsQueued) readSettings();
        }
        return 0;
    case WM_TIMECHANGE:syncResets();break;
    case WM_TIMER:
        if(wp==CheckNetwork) {networkChanged();return 0;}
        if(wp==ResetTimer) {syncResets();return 0;}
        if(wp==TaskClock) {
            syncTaskClock();
            TaskSummary summary;
            if(paintedLongCount!=summary.longCount) invalidate();
            else if(taskTicking && taskTimeVisible(summary)) refreshTaskRow();
            return 0;
        }
        if(wp==PointerTimer) {syncPointer();return 0;}
        if(wp==MemoryTimer) {refreshMemory(true);return 0;}
        if(wp==RestorePosition) {
            KillTimer(win,RestorePosition);
            layout(true);
            return 0;
        }
        if(wp==FoldTasks) {
            if(taskList==TaskList::Preview) {closeTasks();layout();}
            return 0;
        }
        if(wp==PulseTimer) {
            refreshPulse();
            return 0;
        }
        if(wp==CheckConsole) {updateCodexAlerts(nullptr);return 0;}
        if(wp==ReadSettings) readSettings();
        if(wp==SaveConfig) flushSave();
        if(wp==ExpireAgy && !deferredAgy.fresh()) deferredAgy.clear();
        if(wp==ReadPipe) {
            auto before=worker.bytes.size();
            readWorker();
            if(worker.process) {
                // Drain bursts promptly without fast polling during network waits.
                bool receiving=worker.bytes.size()>before;
                SetTimer(win,ReadPipe,receiving?10:100,nullptr);
                if(!receiving) spinRefresh();
            }
        }
        if(wp==Cooldown) {
            syncRefresh();
            if(!schedule.paused() && canRefresh()) invalidate();
        }
        if(wp==Motion && moving) animate();
        if(wp==CheckWatches && watchTimerArmed && !schedule.paused() && updateWatches()) armPoll();
        if(wp==Poll) {invalidate();armPoll();}
        if(wp==Clock) {
            KillTimer(win,Clock);
            if(schedule.paused()) return 0;
            if(compactMini) {invalidate();return 0;}
            auto now=time(nullptr);
            if(!buffer.dc || GetUpdateRect(win,nullptr,FALSE)) {invalidate();return 0;}
            if(view!=Mini) for(auto& l:lines) {
                if(!l.idle && l.countdown!=until(l.row->reset,now)) {invalidate();return 0;}
            }
            paintTrack(now);
            present({px(trackLeft()),px(bodyHeight()-15),px(trackLeft()+track),px(bodyHeight()-12)});
            armClock();
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if(wp==WTS_SESSION_LOCK || wp==WTS_SESSION_UNLOCK) {
            schedule.locked=wp==WTS_SESSION_LOCK;pauseOrResume();
            syncResets();
            if(!schedule.locked) updateCodexAlerts(nullptr);
        }
        return 0;
    case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND || wp==PBT_APMRESUMEAUTOMATIC || wp==PBT_APMRESUMESUSPEND) {
            schedule.suspended=wp==PBT_APMSUSPEND;pauseOrResume();
            syncResets();
            if(!schedule.suspended) updateCodexAlerts(nullptr);
        }
        return TRUE;
    case WM_COMMAND:
        if(LOWORD(wp)==ReleasePage) {openRelease();return 0;}
        if(LOWORD(wp)>=sessionBase && LOWORD(wp)-sessionBase<menuSessions.size()) {
            selectSession(menuSessions[LOWORD(wp)-sessionBase]);
            return 0;
        }
        if(LOWORD(wp)==markCodexRead) {
            for(auto& item:codexStatuses) item.unread=false;
            updateCodexAlerts(nullptr);
            return 0;
        }
        if(LOWORD(wp)==toggleEventLog) {
            codexLog.enabled=!codexLog.enabled;
            save();
            return 0;
        }
        if(LOWORD(wp)>=longTaskBase && LOWORD(wp)<longTaskBase+std::size(longTaskChoices)) {
            longTaskMinutes=longTaskChoices[LOWORD(wp)-longTaskBase];
            syncTaskClock();invalidate();save();return 0;
        }
        if(LOWORD(wp)>=optionBase && LOWORD(wp)<optionBase+5) {
            codexOptions^=1<<(LOWORD(wp)-optionBase);
            refreshPulse();
            if(LOWORD(wp)==optionBase+4)
                if(auto window=settingsWindow()) PostMessageW(window,SoundChanged,0,0);
            save();
            return 0;
        }
        switch(LOWORD(wp)) {
        case Settings:openSettings();break;
        case MemoryView:openMemoryWindow();break;
        case UsageView:UsagePanel::open();break;
        case ToggleResets:
            resetsEnabled=!resetsEnabled;
            resetAlerts.upcoming.clear();resetAlerts.due.clear();
            if(resetsEnabled) for(auto& source:sources) resetAlerts.observe(source,time(nullptr));
            syncResets();save();break;
        case ConnectAi:openSettings(true);break;
        case Refresh:beginPoll();break;
        case Hide:hide();break;
        case ShowWidget:restore();break;
        case TogglePassThrough:setPassThrough(!clickThrough());break;
        case Exit:DestroyWindow(hwnd);break;
        }
        return 0;
    case WM_KEYDOWN:
        if(clickThrough()) return 0;
        if(wp==VK_ESCAPE && taskList!=TaskList::Closed) {closeTasks();layout();}
        if(wp==VK_F5 && !(lp&(1L<<30))) beginPoll();
        if(wp==VK_LEFT || wp==VK_RIGHT) {
            int step=wp==VK_LEFT?-1:1;
            if(aiArrows()) browse(step);
            else if(view==Simple) shiftRings(step);
            else if(!single) {setOpacity(transparency+step);deferSave();}
        }
        if(wp=='M') toggle();
        if(wp==VK_SPACE) setUsed(!used);
        if(wp==VK_APPS) popup();
        return 0;
    case WM_MOUSELEAVE:hover={-1,-1};updateTip(L"");return 0;
    case WM_MOUSEMOVE:mouseMove(unit(GET_X_LPARAM(lp)),unit(GET_Y_LPARAM(lp)));return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        click(unit(GET_X_LPARAM(lp)),unit(GET_Y_LPARAM(lp)),message==WM_LBUTTONDBLCLK);
        return 0;
    case WM_LBUTTONUP:
        if(sliding) {
            sliding=false;ReleaseCapture();save();invalidate();
            mouseMove(unit(GET_X_LPARAM(lp)),unit(GET_Y_LPARAM(lp)));
        }
        return 0;
    case WM_CAPTURECHANGED:if(sliding) {sliding=false;invalidate();} return 0;
    case WM_RBUTTONUP:popup();return 0;
    case WM_MOUSEHWHEEL:
    case WM_MOUSEWHEEL:
        if(clickThrough()) return 0;
        if(view==Simple) {
            wheelDelta+=(message==WM_MOUSEHWHEEL?1:-1)*GET_WHEEL_DELTA_WPARAM(wp);
            shiftRings(wheelDelta/WHEEL_DELTA);
            wheelDelta%=WHEEL_DELTA;
        } else if(message==WM_MOUSEWHEEL && maxScroll) {
            scroll=std::clamp(scroll-GET_WHEEL_DELTA_WPARAM(wp)*48/WHEEL_DELTA,0,maxScroll);
            invalidate();
        }
        return 0;
    case WM_EXITSIZEMOVE:
        taskLift=0;layout();rememberPosition();save();return 0;
    case WM_DPICHANGED:
        if(win && !placing && lp) {
            changeScale(HIWORD(wp));
            layout(false,reinterpret_cast<const RECT*>(lp));
        }
        return 0;
    case WM_DISPLAYCHANGE:
        if(win) {
            layout(true);
            // The shell can finish repositioning windows after the display broadcast.
            SetTimer(win,RestorePosition,1000,nullptr);
        }
        return 0;
    case Tray:
        if(lp==WM_LBUTTONUP) restore();
        else if(lp==WM_RBUTTONUP) popup(true);
        else if(lp==NIN_BALLOONSHOW && balloonTrace) {
            codexLog.record(balloonTrace,L"shown");
            balloonTrace=0;
        }
        else if(lp==NIN_BALLOONUSERCLICK && activeNotice!=Notice::None) {
            auto kind=activeNotice;
            activeNotice=Notice::None;
            if(kind==Notice::Release) openRelease();
            else if(kind==Notice::Helper) openSettings();
            else UsagePanel::open();
        }
        else if(lp==NIN_BALLOONUSERCLICK && !balloonSession.empty()) {
            auto session=balloonSession;
            balloonSession.clear();
            balloonTrace=0;
            selectSession(session);
        }
        else if(lp==NIN_BALLOONHIDE || lp==NIN_BALLOONTIMEOUT) {
            balloonSession.clear();balloonTrace=0;activeNotice=Notice::None;
        }
        return 0;
    case WM_ENDSESSION:
        if(wp) flushSave();
        return 0;
    case WM_DESTROY:
        if(memoryWindow) DestroyWindow(memoryWindow);
        if(UsagePanel::window) DestroyWindow(UsagePanel::window);
        watchTerminalFocus(false);
        flushSave();
        WTSUnRegisterSessionNotification(hwnd);
        Shell_NotifyIconW(NIM_DELETE,&tray);
        releaseTrayFrames();
        tray.hIcon=plainIcon;
        PlaySoundW(nullptr,nullptr,0);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
void sample() {
    // Synthetic history is limited to --preview. Never seed real measurements.
    auto tick=GetTickCount64();
    for(int i=180;i>0;--i) {
        if(tick<sampleMs*i) continue;
        MemorySample point;
        point.at=tick-sampleMs*i;
        point.bytes={24*MiB,1560*MiB,12*GiB,800*MiB,400*MiB,336*MiB,0};
        auto extra=ULONGLONG(25*(1+std::sin(i/13.0))+i%7)*MiB;
        point.bytes[CodexRam]+=extra;
        point.bytes[WidgetRam]+=i>52 && i<75?34*MiB:0;
        point.bytes[AllAI]+=extra+point.bytes[WidgetRam]-24*MiB;
        point.bytes[Physical]+=point.bytes[AllAI]-1560*MiB;
        recordMemory(point);
    }
    applyTheme(Theme::Dark);
    for(auto& s:sources) s.selected=false;
    for(auto& s:sources) {s.collapsed.clear();s.periods.clear();}
    order={0,1,2,3,4,5,6};
    single=false;browsing=noSource;
    view=Full;used=false;weight=0;transparency=0;
    lastQuery=time(nullptr);
    sources[0].queried=lastQuery;sources[1].queried=lastQuery-60;
    sources[0].selected=sources[1].selected=true;
    plans[0].finish(lastQuery-60,true);plans[1].finish(lastQuery-60,true);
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
    initScaling();
    load();
    if(testing) {sample();widgetPulse=trayPulse=untilRead;}
    if(testing && wstring(args).find(L"--preview-long")!=wstring::npos) {
        auto now=GetTickCount64();
        codexStatuses={{L"long-a",L"a",L"Demo",L"work",2,false,L"",now,now,4200000},
                       {L"Claude:long-b",L"b",L"Sample",L"work",1,false,L"",now,now,3900000}};
    }
    UsagePanel::initialize();
    for(auto& plan:plans) plan.lastActivity=time(nullptr);
    makeFonts();
    WNDCLASSEXW cls{};
    cls.cbSize=sizeof(cls);
    cls.hIcon=meterIcon(app,GetSystemMetrics(SM_CXICON));
    cls.hIconSm=meterIcon(app,GetSystemMetrics(SM_CXSMICON));
    cls.hInstance=app;cls.lpfnWndProc=proc;cls.style=CS_DBLCLKS;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.lpszClassName=L"AiMeterNative";
    if(!RegisterClassExW(&cls)) return GetLastError();
    win=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_LAYERED,cls.lpszClassName,
        testing?L"AI Meter Widget preview":L"AI Meter Widget",WS_POPUP,0,0,1,1,nullptr,nullptr,app,nullptr);
    if(!win) return GetLastError();
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&init);
    tip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,win,nullptr,app,nullptr);
    // The widget also runs with Windows common controls v5.
    tipInfo.cbSize=TTTOOLINFOW_V2_SIZE;tipInfo.hwnd=win;
    tipInfo.uFlags=TTF_SUBCLASS|TTF_IDISHWND;tipInfo.uId=UINT_PTR(win);
    tipInfo.lpszText=tipText.data();
    SendMessageW(tip,TTM_ADDTOOLW,0,LPARAM(&tipInfo));
    SendMessageW(tip,TTM_SETMAXTIPWIDTH,0,px(350));
    tray.cbSize=sizeof(tray);tray.hWnd=win;tray.uID=1;
    tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;tray.uCallbackMessage=Tray;
    plainIcon=tray.hIcon=cls.hIconSm;
    wcscpy(tray.szTip,L"AI Meter Widget");
    Shell_NotifyIconW(NIM_ADD,&tray);
    if(!testing && !configReadable) warnConfig(L"widget.txt 읽기 오류로 설정 저장을 중지했습니다. 원본 파일을 확인하세요.");
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    WTSRegisterSessionNotification(win,NOTIFY_FOR_THIS_SESSION);
    if(!testing && startPassThrough) applyPassThrough(true);
    setOpacity(transparency);layout(true);
    if(!preferredPosition) rememberPosition();
    else if(!MonitorFromPoint({px(preferredPosition->x),px(preferredPosition->y)},MONITOR_DEFAULTTONULL))
        SetTimer(win,RestorePosition,10000,nullptr);
    if(!testing) {network.start(win);checkNetwork();}
    ShowWindow(win,SW_SHOWNOACTIVATE);
    syncMemory();
    syncPointer();
    updateWatches();
    armPoll();
    checkAlertMotion();
    probeRegistration();
    MSG msg{};
    bool running=true;
    while(running) {
        HANDLE events[7];DWORD count=0;
        for(int i=0;i<4;i++) if(watches[i].io.hEvent) {
            events[count++]=watches[i].io.hEvent;
        }
        DWORD registrationIndex=MAXDWORD;
        if(registration.process) {
            registrationIndex=count;
            events[count++]=registration.process;
        }
        DWORD updateIndex=MAXDWORD;
        if(update.process) {updateIndex=count;events[count++]=update.process;}
        DWORD dialogIndex=count;
        if(dialog.process) events[count++]=dialog.process;
        auto result=MsgWaitForMultipleObjectsEx(count,events,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(result==WAIT_FAILED) break;
        if(result<count) {
            if(result==registrationIndex) {
                if(registration.collect()) acceptRegistration(registration.bytes);
                registration.close();
            } else if(result==updateIndex) {
                if(update.collect()) acceptRelease(decodeUtf8(update.bytes));
                update.close();
            }
            else if(result==dialogIndex) readSettings();
            else onActivity();
        }
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if(msg.message==WM_QUIT) {running=false;break;}
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    network.stop();
    frame.reset();
    buffer.reset();
    for(auto f:fonts) DeleteObject(f);
    CloseHandle(mutex);
    return 0;
}
