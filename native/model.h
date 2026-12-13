#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

using std::wstring;
using std::vector;
using std::to_wstring;
using std::min;
using std::max;

inline vector<wstring> split(const wstring& s,wchar_t delimiter) {
    vector<wstring> result;
    size_t start=0;
    for(;;) {
        auto end=s.find(delimiter,start);
        result.push_back(s.substr(start,end-start));
        if(end==wstring::npos) return result;
        start=end+1;
    }
}

struct Row {
    wstring group, label, amount;
    double left=-1;
    time_t reset=0;
    bool snapshot=false;
    // A full bucket may have a sliding reset time even when nothing was used.
    bool sameUsage(const Row& r) const {
        return group==r.group && label==r.label && amount==r.amount &&
               left==r.left;
    }
};
struct Source {
    wstring name;
    bool selected=false;
    vector<Row> rows;
    wstring error;
    time_t dataTime=0,queried=0;
    explicit Source(const wchar_t* n):name(n) {}

    // Retain the last successful reading on failure.
    bool accept(const wstring& message,time_t now) {
        vector<Row> next;
        time_t stamp=0;
        error=L"조회 실패 · 연결 확인";
        for(auto& line:split(message,L'\n')) {
            if(!line.empty() && line.back()==L'\r') line.pop_back();
            if(line.empty()) continue;
            auto f=split(line,L'\t');
            if(f[0]==L"error" && f.size()==2) {error=f[1];return true;}
            if(f[0]==L"time" && f.size()==2) {
                stamp=wcstoll(f[1].c_str(),nullptr,10);
                continue;
            }
            if(f[0]!=L"row" || f.size()!=7) return true;
            Row r{f[1],f[2],f[6]};
            if(f[3]!=L"-") {
                wchar_t* end=nullptr;
                r.left=wcstod(f[3].c_str(),&end);
                if(f[3].empty() || *end || !std::isfinite(r.left) || r.left<0 || r.left>100) return true;
            }
            r.reset=wcstoll(f[4].c_str(),nullptr,10);
            r.snapshot=f[5]==L"1";
            next.push_back(std::move(r));
        }
        if(!stamp || next.empty()) return true;
        bool changed=next.size()!=rows.size() || !std::equal(next.begin(),next.end(),rows.begin(),
            [](const Row& a,const Row& b){return a.sameUsage(b);});
        rows.swap(next);
        queried=now;dataTime=stamp;error.clear();
        return changed;
    }
};

inline bool freshSnapshot(const Source& prior,const Source& sample,time_t now) {
    if(!sample.error.empty() || sample.rows.empty() || sample.rows.size()!=prior.rows.size() ||
       sample.dataTime<=prior.dataTime || sample.dataTime>now || now-sample.dataTime>180) return false;
    for(size_t j=0;j<sample.rows.size();j++) {
        const auto& a=prior.rows[j];
        const auto& b=sample.rows[j];
        if(!b.snapshot || a.label!=b.label || a.group!=b.group ||
           b.reset<=now || a.reset!=b.reset) return false;
    }
    return true;
}
struct PauseState {
    bool hidden=false,locked=false,suspended=false;
    bool paused() const {return hidden || locked || suspended;}
};
constexpr int intervals[]={1,3,5,10,15};
struct ProviderPlan {
    int minutes=3;
    time_t lastActivity=0,lastAttempt=0,lastDirect=0,next=0;
    bool watching=false,waking=false;
    bool idle(time_t now) const {return now>=lastActivity+1800;}
    bool due(time_t now) const {return !idle(now) && next<=now;}
    time_t deadline() const {return min(next,lastActivity+1800);}
    void interval(int value) {
        for(int m:intervals) if(m==value) {
            minutes=m;
            if(lastAttempt && !waking) next=lastAttempt+60*m;
        }
    }
    // Only waking from idle advances a poll. Bursts never postpone it.
    bool activity(time_t now) {
        bool resume=idle(now);
        lastActivity=now;
        if(resume) {next=now+12;waking=true;}
        return resume;
    }
    void finish(time_t now,bool direct) {
        lastAttempt=now;
        if(direct) lastDirect=now;
        next=now+60*minutes;
        waking=false;
    }
};
inline wstring until(time_t reset,time_t now) {
    if(!reset) return L"—";
    auto seconds=reset-now;
    if(seconds<=0) return L"갱신 대기";
    if(seconds>=86400) return to_wstring(seconds/86400)+L"일 "+to_wstring(seconds/3600%24)+L"시간";
    if(seconds>=3600) return to_wstring(seconds/3600)+L"시간 "+to_wstring(seconds/60%60)+L"분";
    return seconds<60?L"1분 미만":to_wstring(seconds/60)+L"분";
}
inline wstring localTime(time_t seconds,bool full=false) {
    tm t{};
    if(!seconds || localtime_s(&t,&seconds)!=0) return {};
    wchar_t buf[32];
    wcsftime(buf,32,full?L"%Y-%m-%d %H:%M":L"%H:%M",&t);
    return buf;
}
