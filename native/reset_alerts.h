#pragma once
#include <climits>
#include "model.h"

// A successful response replaces the provider's future deadlines. Keep elapsed
// ones until Windows accepts the notice, even if the next cycle arrives first.
struct ResetAlerts {
    using Key=std::pair<wstring,wstring>;
    std::map<Key,time_t> upcoming,due,sent;
    void advance(time_t now) {
        for(auto it=upcoming.begin();it!=upcoming.end();) {
            if(it->second>now) {++it;continue;}
            due[it->first]=it->second;
            it=upcoming.erase(it);
        }
    }
    void remove(const wstring& provider,bool cancelDue) {
        auto erase=[&](auto& entries) {
            for(auto it=entries.begin();it!=entries.end();) {
                if(it->first.first==provider) it=entries.erase(it);else ++it;
            }
        };
        erase(upcoming);
        if(cancelDue) erase(due);
    }
    void observe(const Source& source,time_t now) {
        advance(now);
        if(!source.selected) {remove(source.name,true);return;}
        if(!source.error.empty() || source.dataTime<=0 || source.dataTime>now) return;
        remove(source.name,false);
        for(auto& row:source.rows) {
            // A full, unused quota can slide its reset forward at every poll.
            if(row.left<0 || row.left>=100 || row.reset<=now) continue;
            Key key{source.name,row.group.empty()?row.label:row.group+L" · "+row.label};
            auto last=sent.find(key);
            if(last!=sent.end() && row.reset<=last->second) continue;
            upcoming[key]=row.reset;
        }
    }
    time_t next() const {
        time_t result=LLONG_MAX;
        for(auto& entry:upcoming) result=min(result,entry.second);
        return result;
    }
    wstring message() const {
        wstring text;
        size_t count=0;
        for(auto& entry:due) {
            auto line=entry.first.first+L" · "+entry.first.second;
            if(line.size()>100) {
                line.resize(99);
                if(line.back()>=0xd800 && line.back()<=0xdbff) line.pop_back();
                line+=L"…";
            }
            if(count>=3 || text.size()+line.size()+2>220) break;
            if(count) text+=L"\r\n";
            text+=line;
            ++count;
        }
        if(count<due.size()) text+=L" 외 "+to_wstring(due.size()-count)+L"건";
        return text;
    }
    void delivered() {
        for(auto& entry:due) sent[entry.first]=entry.second;
        due.clear();
    }
    template<class Notify>
    time_t dispatch(time_t now,const PauseState& state,Notify notify) {
        if(state.locked || state.suspended) return LLONG_MAX;
        advance(now);
        if(!due.empty() && notify(message())) delivered();
        return due.empty()?next():min(next(),now+30);
    }
};
