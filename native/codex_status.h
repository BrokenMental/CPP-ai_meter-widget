#pragma once
#include "codex_log.h"

namespace {
constexpr UINT longTaskBase=120;
constexpr int longTaskChoices[]={5,10,30,60};
int longTaskMinutes=10;
const wchar_t* statusName(const std::wstring& event);
struct CodexStatus {
    std::wstring session,turn,project,event;
    unsigned long long stamp=0;
    bool unread=false;
    std::wstring tab;
    ULONGLONG received=0;
    ULONGLONG started=0;
    ULONGLONG priorRun=0;
    unsigned traceNumber=0;
    bool resumable=false;
    bool running() const {return event==L"submit" || event==L"work";}
    bool waiting() const {return event==L"approval" || event==L"input";}
    ULONGLONG runTime(ULONGLONG now) const {
        return priorRun+(running() && started && now>received?now-received:0);
    }
    bool longRunning(ULONGLONG now=GetTickCount64()) const {
        return running() && started && runTime(now)>=longTaskMinutes*60000ULL;
    }
    const wchar_t* state(ULONGLONG now=GetTickCount64()) const {
        return longRunning(now)?L"장시간 실행":statusName(event);
    }
    static std::wstring formatTime(ULONGLONG ms) {
        auto seconds=ms/1000;
        wchar_t value[40];
        if(seconds>=3600) swprintf(value,40,L"%llu:%02llu:%02llu",seconds/3600,seconds/60%60,seconds%60);
        else swprintf(value,40,L"%02llu:%02llu",seconds/60,seconds%60);
        return value;
    }
    std::wstring duration(ULONGLONG now=GetTickCount64()) const {
        if(!started) return {};
        auto end=running() || waiting()?now:received;
        return formatTime(end>started?end-started:0);
    }
    std::wstring liveTime(ULONGLONG now) const {
        if(waiting()) return formatTime(now>received?now-received:0);
        return running() && started?formatTime(runTime(now)):L"";
    }
    std::wstring details(ULONGLONG now) const {
        std::wstring result;
        if(waiting()) result=L" · 대기 "+liveTime(now);
        if(started) {
            result+=L" · 실행 "+formatTime(runTime(now));
            if(!running() || now-started!=runTime(now)) result+=L" · 전체 "+duration(now);
        }
        return result;
    }
    std::wstring clockText() const {
        // Worker.cs sends UTC FILETIME ticks, not Unix seconds.
        constexpr auto epoch=116444736000000000ULL;
        if(stamp<=epoch) return L"--:--";
        auto text=localTime(time_t((stamp-epoch)/10000000));
        return text.empty()?L"--:--":text;
    }
    std::wstring provider() const {
        auto separator=session.find(L':');
        return separator==session.npos?L"Codex":session.substr(0,separator);
    }
    std::wstring displayName() const {
        auto name=provider();
        if(name==L"Claude") return L"Claude Code";
        if(name==L"Copilot") return L"GitHub Copilot";
        return name;
    }
    bool console() const {return tab.size()==33 && tab[0]==L'c';}
    bool direct() const {return tab.size()==33 && tab[0]==L'u';}
    std::wstring tabTitle() const {return tab.size()==12?provider()+L"-"+tab:tab;}
    std::wstring shortId() const {
        auto id=session.substr(session.find(L':')+1);
        return id.size()>8?id.substr(id.size()-8):id;
    }
};

constexpr ULONG_PTR codexStatusMessage=0x41494D31;
constexpr size_t codexStatusLimit=512;
std::vector<CodexStatus> codexStatuses;
enum CodexOption {ApprovalAlerts=1,AnswerAlerts=2,ErrorAlerts=4,InputAlerts=8,AlertSound=16};
int codexOptions=ApprovalAlerts|AnswerAlerts|ErrorAlerts|InputAlerts;
constexpr UINT markCodexRead=100,toggleEventLog=101,optionBase=110;
constexpr UINT sessionBase=200;
std::vector<std::wstring> menuSessions;

bool readFocusedTab(const std::wstring& tab) {
    if(tab.empty()) return false;
    // Focus identifies the tab or console, which can host several sessions.
    bool changed=false;
    for(auto& item:codexStatuses) {
        if(!item.unread || item.event==L"end" || item.tabTitle()!=tab) continue;
        item.unread=false;
        changed=true;
    }
    return changed;
}

int alertKind(const std::wstring& event) {
    if(event==L"approval") return ApprovalAlerts;
    if(event==L"input") return InputAlerts;
    if(event==L"done") return AnswerAlerts;
    if(event==L"error") return ErrorAlerts;
    return 0;
}
const wchar_t* statusName(const std::wstring& event) {
    if(event==L"approval") return L"승인 대기";
    if(event==L"input") return L"입력 대기";
    if(event==L"done") return L"답변 완료";
    if(event==L"error") return L"모델 요청 오류";
    if(event==L"interrupt") return L"중단됨";
    return L"작업 중";
}
int unreadCount() {
    return int(std::count_if(codexStatuses.begin(),codexStatuses.end(),
        [](const CodexStatus& item){return item.unread;}));
}

bool receiveCodexStatus(const COPYDATASTRUCT& data,const CodexStatus*& alert,ULONGLONG received=GetTickCount64()) {
    alert=nullptr;
    if(data.dwData!=codexStatusMessage || !data.lpData || !data.cbData ||
       data.cbData%sizeof(wchar_t) || data.cbData>codexStatusLimit*sizeof(wchar_t)) return false;
    std::wstring_view input(static_cast<const wchar_t*>(data.lpData),data.cbData/sizeof(wchar_t));
    std::wstring tab;
    if(std::count(input.begin(),input.end(),L'\t')==5) {
        auto end=input.rfind(L'\t');
        tab=input.substr(end+1);
        if(tab.size()!=12 && !(tab.size()==33 && (tab[0]==L'c' || tab[0]==L'u' || tab[0]==L'f'))) return false;
        if(tab.find_first_not_of(L"0123456789abcdef",tab.size()==33?1:0)!=tab.npos) return false;
        input=input.substr(0,end);
    }
    std::array<std::wstring,5> fields;
    for(size_t i=0;i<fields.size();i++) {
        auto end=input.find(L'\t');
        if((end==input.npos)!=(i==fields.size()-1)) return false;
        fields[i]=input.substr(0,end);
        if(end!=input.npos) input.remove_prefix(end+1);
    }
    auto& [event,session,turn,project,stampText]=fields;
    auto id=[](const std::wstring& value) {
        return value.size()<=128 && value.find_first_not_of(
            L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")==value.npos;
    };
    auto separator=session.find(L':');
    if(separator!=session.npos) {
        auto name=session.substr(0,separator);
        if(name!=L"Claude" && name!=L"Antigravity" && name!=L"Copilot") return false;
    }
    auto rawSession=session.substr(separator+1);
    if(rawSession.empty() || !id(rawSession) || !id(turn) || project.empty() || project.size()>80 ||
       std::any_of(project.begin(),project.end(),[](wchar_t c){return c<32 || c==127;}) ||
       stampText.empty() || stampText.size()>18 || stampText.find_first_not_of(L"0123456789")!=stampText.npos)
        return false;
    if(event!=L"submit" && event!=L"work" && event!=L"approval" && event!=L"input" && event!=L"done" &&
       event!=L"error" && event!=L"interrupt" && event!=L"end") return false;
    auto stamp=std::wcstoull(stampText.c_str(),nullptr,10);
    auto prior=std::find_if(codexStatuses.begin(),codexStatuses.end(),
        [&](const CodexStatus& status){return status.session==fields[1];});
    auto started=(event==L"submit" || event==L"work")?received:0;
    ULONGLONG priorRun=0;
    bool repeated=false,resuming=false,unread=alertKind(event)!=0;
    bool resumable=event==L"done" && separator==session.npos && !turn.empty();
    unsigned traceNumber=0;
    if(tab.size()==33 && tab[0]==L'f') {tab[0]=L'u';unread=false;}
    if(prior!=codexStatuses.end()) {
        if(stamp<=prior->stamp) return false;
        if(event==L"submit" && !turn.empty() && turn==prior->turn) return false;
        if(event!=L"submit" && event!=L"end" && !turn.empty() && !prior->turn.empty() && turn!=prior->turn)
            return false;
        // A later model request can resume a stopped Codex turn. Never infer
        // continuity from the project, tab, or an absent turn ID.
        resuming=prior->resumable && event==L"work" && turn==prior->turn;
        if(!resuming && event!=L"submit" && event!=L"end" &&
           (prior->event==L"done" || prior->event==L"interrupt" || prior->event==L"end")) return false;
        // Work hooks often have no console. A new submission may resume in another tab.
        if(tab.empty() && event!=L"submit" && event!=L"end") tab=prior->tab;
        if(turn.empty()) turn=prior->turn;
        repeated=prior->turn==turn && prior->event==event;
        if(event!=L"submit" || repeated) traceNumber=prior->traceNumber;
        if(prior->started && (event!=L"submit" || repeated)) {
            started=prior->started;
            // Duplicate hooks keep the original transition time. Count each
            // completed running interval once, excluding approval/input waits.
            priorRun=repeated?prior->priorRun:prior->runTime(received);
        }
        if(repeated) {unread=prior->unread;received=prior->received;}
        codexStatuses.erase(prior);
    }
    auto place=std::find_if(codexStatuses.begin(),codexStatuses.end(),
        [stamp](const CodexStatus& status){return stamp>status.stamp;});
    if(place==codexStatuses.end() && codexStatuses.size()>=64) return false;
    if(separator==session.npos && !traceNumber) traceNumber=++codexLog.sequence;
    auto inserted=codexStatuses.insert(place,{std::move(session),std::move(turn),std::move(project),
        std::move(event),stamp,unread,std::move(tab),received,started,priorRun,traceNumber,resumable});
    if(codexStatuses.size()>64) codexStatuses.pop_back();
    if(!repeated && traceNumber)
        codexLog.record(traceNumber,resuming?L"resume":inserted->event);
    if(!repeated && (codexOptions&alertKind(inserted->event))) alert=&*inserted;
    return true;
}

// Events are ordered by timestamp. Keep an unread task visible over newer background work.
const CodexStatus* featuredTask(ULONGLONG now=GetTickCount64()) {
    const CodexStatus* working=nullptr;
    for(const auto& status:codexStatuses) {
        if(status.unread) return &status;
        if(!status.running()) continue;
        if(!working || (status.longRunning(now) && status.runTime(now)>working->runTime(now))) working=&status;
    }
    return working;
}

enum class TaskFilter {All,Running,Long};
struct TaskSummary {
    int longCount=0,regularCount=0;
    bool unreadAnswer=false;
    const CodexStatus* regular=nullptr;
    TaskFilter rightPanel() const {
        if(longCount) return TaskFilter::Long;
        return regularCount && unreadAnswer?TaskFilter::Running:TaskFilter::All;
    }
    explicit TaskSummary(ULONGLONG now=GetTickCount64()) {
        for(auto& item:codexStatuses) {
            if(item.longRunning(now)) ++longCount;
            else if(item.running()) {
                if(!regular) regular=&item;
                ++regularCount;
            } else if(item.unread && item.event==L"done") unreadAnswer=true;
        }
    }
};

HMENU taskMenu(TaskFilter filter=TaskFilter::All) {
    menuSessions.clear();
    auto sessions=CreatePopupMenu();
    if(!sessions) return nullptr;
    auto now=GetTickCount64();
    for(const auto& status:codexStatuses) {
        if(status.event==L"end" || (filter==TaskFilter::Long && !status.longRunning(now)) ||
           (filter==TaskFilter::Running && !status.running())) continue;
        std::wstring row=status.unread?L"● ":L"";
        for(auto c:status.project) {row+=c;if(c==L'&') row+=c;}
        row=status.displayName()+L" · "+row+L" · "+status.shortId()+L" · "+status.state(now)+L" · "+status.clockText()+status.details(now);
        if(codexLog.enabled && status.traceNumber) row+=L" · 기록 #"+std::to_wstring(status.traceNumber);
        AppendMenuW(sessions,MF_STRING|(status.tab.empty()?MF_GRAYED:0),sessionBase+menuSessions.size(),row.c_str());
        menuSessions.push_back(status.session);
    }
    if(filter!=TaskFilter::All) return sessions;
    if(menuSessions.empty()) {
        AppendMenuW(sessions,MF_STRING|MF_GRAYED,0,L"아직 표시할 작업이 없습니다");
        AppendMenuW(sessions,MF_STRING|MF_GRAYED,0,L"알림 연결 후 터미널에서 AI를 새로 실행하세요");
    }
    AppendMenuW(sessions,MF_SEPARATOR,0,nullptr);
    AppendMenuW(sessions,MF_STRING|(unreadCount()?MF_ENABLED:MF_GRAYED),markCodexRead,L"미확인 표시 모두 지우기");
    auto options=CreatePopupMenu();
    if(options) {
        const wchar_t* labels[]={L"승인 대기",L"답변 완료",L"모델 요청 오류",L"입력 대기",L"알림 소리"};
        for(int i=0;i<5;i++)
            AppendMenuW(options,MF_STRING|((codexOptions&(1<<i))?MF_CHECKED:0),optionBase+i,labels[i]);
        if(!AppendMenuW(sessions,MF_POPUP,UINT_PTR(options),L"Windows 알림")) DestroyMenu(options);
    }
    auto durations=CreatePopupMenu();
    if(durations) {
        for(UINT i=0;i<std::size(longTaskChoices);++i) {
            int minutes=longTaskChoices[i];
            AppendMenuW(durations,MF_STRING|(minutes==longTaskMinutes?MF_CHECKED:0),
                longTaskBase+i,(std::to_wstring(minutes)+L"분").c_str());
        }
        auto title=L"장시간 실행 기준 · "+std::to_wstring(longTaskMinutes)+L"분";
        if(!AppendMenuW(sessions,MF_POPUP,UINT_PTR(durations),title.c_str())) DestroyMenu(durations);
    }
    AppendMenuW(sessions,MF_STRING|(codexLog.enabled?MF_CHECKED:0),toggleEventLog,L"Codex 이벤트 기록");
    return sessions;
}

void appendCodexStatuses(HMENU menu) {
    auto sessions=taskMenu();
    if(!sessions) return;
    auto title=std::wstring(L"AI 작업 상태");
    if(unreadCount()) title+=L" ("+std::to_wstring(unreadCount())+L")";
    if(!AppendMenuW(menu,MF_POPUP,UINT_PTR(sessions),title.c_str())) DestroyMenu(sessions);
}
}
