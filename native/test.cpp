#include "model.h"
#include "activity.h"
#include <cassert>
#include <cstdio>

void watchTest() {
    auto folder=L"bin\\watch-test-"+to_wstring(GetCurrentProcessId());
    assert(CreateDirectoryW(folder.c_str(),nullptr));
    FileWatch watch;
    assert(watch.start(folder,FileWatch::History));
    for(const wchar_t* name:{L"cli.log",L"history.jsonl"}) {
        auto path=folder+L"\\"+name;
        auto f=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                           CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        assert(f!=INVALID_HANDLE_VALUE);
        CloseHandle(f);
        bool matched=false;
        while(WaitForSingleObject(watch.io.hEvent,100)==WAIT_OBJECT_0)
            matched=watch.consume().mask || matched;
        assert(matched==(wstring(name)==L"history.jsonl"));
        DeleteFileW(path.c_str());
    }
    watch.stop();
    assert(RemoveDirectoryW(folder.c_str()));
}

int main() {
    watchTest();
    ActivityBatch batch;
    for(size_t i:{6,2,5,2}) batch.add(i);
    assert((batch.ids==std::vector<size_t>{6,5,2}) && batch.mask==100);
    Source s(L"Codex");
    const wchar_t* data=L"time\t123\r\nrow\t\tweekly\t0.44\t4000\t0\t\r\n";
    assert(s.accept(data,125));
    assert(s.rows.size()==1 && s.rows[0].left==0.44 && !s.rows[0].snapshot);
    assert(!s.accept(data,128));
    assert(s.accept(L"error\toffline",135) && s.error==L"offline" && s.queried==128);
    assert(s.accept(L"time\t123\nrow\t\tweekly\tnan\t0\t1\t",150) && s.rows[0].left==0.44);
    assert(s.accept(L"time\t123\nrow\t\tUSD\t-\t0\t0\t$10",200) && s.rows[0].amount==L"$10");
    assert(s.accept(L"time\t201\nrow\tGemini\t5h\t100\t4000\t0\t",201));
    assert(!s.accept(L"time\t202\nrow\tGemini\t5h\t100\t4001\t0\t",202));
    assert(s.rows.front().reset==4001);
    assert(s.accept(L"time\t203\nrow\tGemini\t5h\t99.99\t4001\t0\t",203));
    PauseState pause;
    pause.hidden=true;assert(pause.paused());
    pause.hidden=false;pause.locked=true;assert(pause.paused());
    pause.suspended=true;pause.locked=false;assert(pause.paused());
    pause.suspended=false;assert(!pause.paused());
    ProviderPlan codex,agy;
    codex.lastActivity=agy.lastActivity=100;
    for(int m:intervals) {
        codex.interval(m);
        codex.finish(100,true);
        assert(codex.next==100+60*m && codex.due(codex.next));
        assert(!codex.due(codex.next-1));
    }
    codex.interval(6);
    assert(codex.minutes==15 && agy.minutes==3);
    agy.finish(100,true);
    assert(agy.due(1899) && !agy.due(1900) && agy.idle(1900));
    assert(codex.activity(1900) && codex.next==1912 && agy.idle(1900));
    codex.interval(1);
    assert(!codex.activity(1910) && codex.next==1912);
    codex.finish(1914,false);
    assert(codex.next==1974 && codex.lastDirect==100);
    assert(!codex.activity(1920) && codex.next==1974);
    codex.finish(3710,true);
    assert(codex.deadline()==3720 && codex.idle(3720));
    agy.finish(3800,true);
    assert(agy.idle(3800));
    assert(FileWatch::localIndex(L"widget.txt")==0);
    assert(FileWatch::localIndex(L"claude.json")==2);
    assert(FileWatch::localIndex(L"openrouter.activity")==3);
    assert(FileWatch::localIndex(L"deepseek.activity")==4);
    assert(FileWatch::localIndex(L"custom.json")==5);
    Source first(L"Codex"),later(L"Codex");
    const auto a=L"time\t2000\t100\nrow\t\t5h\t51\t5000\t1\t";
    const auto b=L"time\t2000\t900\nrow\t\t5h\t49\t5000\t1\t";
    first.accept(a,2010);later.accept(b,2011);
    assert(freshSnapshot(first,later,2011) && !freshSnapshot(later,first,2011));
    first.accept(b,2011);
    assert(first.rows[0].left==49 && first.dataMillis==900 && first.error.empty());
    first.accept(a,2012);
    assert(first.rows[0].left==49 && first.queried==2011 && !first.error.empty());
    Source fallback(L"Codex");
    fallback.accept(L"time\t2000\nrow\t\t5h\t40\t5000\t0\t",2000);
    for(int stamp:{1000,2000,2100}) {
        fallback.accept(L"time\t"+to_wstring(stamp)+L"\nrow\t\t5h\t90\t5000\t1\t",2010);
        assert(!fallback.error.empty() && fallback.rows[0].left==40 && fallback.dataTime==2000 && fallback.queried==2000);
    }
    fallback.accept(L"time\t2005\nrow\t\t5h\t38\t5000\t1\t",2010);
    assert(fallback.error.empty() && fallback.rows[0].left==38 && fallback.queried==2010);
    Source snapshot(L"Codex");
    snapshot.accept(L"time\t210\nrow\tGemini\t5h\t99\t4001\t1\t",215);
    assert(freshSnapshot(s,snapshot,215));
    assert(!freshSnapshot(s,snapshot,400));
    snapshot.rows[0].reset++;
    assert(!freshSnapshot(s,snapshot,215));
    assert(FileWatch::matches(FileWatch::Sessions,L"2026\\12\\13\\rollout-a.jsonl"));
    assert(FileWatch::matches(FileWatch::History,L"history.jsonl"));
    assert(!FileWatch::matches(FileWatch::History,L"cli.log"));
    assert(!FileWatch::matches(FileWatch::History,L"conversation_summaries.db"));
    assert(FileWatch::matches(FileWatch::Conversations,L"chat.db-wal"));
    assert(!FileWatch::matches(FileWatch::Conversations,L"other.txt"));
    assert(until(3661,1)==L"1시간 1분");
    assert(FileWatch::localIndex(L"copilot.activity")==6);
    assert(FileWatch::localIndex(L"Copilot.ACTIVITY")==6);
    assert(FileWatch::localIndex(L"CLAUDE.Json")==2 && FileWatch::localIndex(L"Custom.JSON")==5);
    assert(FileWatch::localIndex(L"DeepSeek.Activity")==4 && FileWatch::localIndex(L"OpenRouter.activity")==3);
    assert(FileWatch::localIndex(L"custom.json.tmp")==0);
    assert(FileWatch::matches(FileWatch::Sessions,L"ROLLOUT-test.JSONL"));
    assert(FileWatch::matches(FileWatch::History,L"History.JSONL"));
    assert(FileWatch::matches(FileWatch::Conversations,L"History.DB-WAL"));
    ProviderPlan timer;
    timer.lastActivity=100;
    timer.finish(100,true);
    assert(timer.remaining(100,86)==86 && timer.remaining(190,86)==43);
    assert(timer.remaining(279,86)==1 && !timer.remaining(280,86));
    timer.finish(1800,true);
    assert(!timer.scheduled(1800));
    assert(timer.activity(1900) && timer.remaining(1906,86)==43);
    Source card(L"Example");
    card.rows={{L"A",L"5시간",L"",80},{L"A",L"주간",L"",90}};
    card.toggleGroup(L"A");
    assert(card.paired(0) && !card.paired(1) && card.folded(L"A"));
    card.rows[1].group=L"B";
    assert(!card.paired(0) && card.folded(L"A") && !card.folded(L"B"));
    card.toggleGroup(L"B");card.toggleGroup(L"A");
    assert(card.folded(L"B") && !card.folded(L"A"));
    // Advance a week of wall time, including a daily two-hour sleep.
    for(int m:intervals) {
        ProviderPlan live;
        live.interval(m);
        live.lastActivity=1;
        int polls=0,wakes=0;
        for(time_t t=1;t<=7*86400;t++) {
            if((t-1)%86400>=22*3600) continue;
            if(t%60==1 && live.activity(t)) ++wakes;
            if(live.due(t)) {
                assert(!live.lastAttempt || t-live.lastAttempt>=m*60);
                live.finish(t,true);
                ++polls;
            }
            assert(live.remaining(t,86)>0);
        }
        assert(wakes==6 && polls==7*22*60/m);
    }
    puts("Native tests passed");
}
