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
            matched=watch.consume() || matched;
        assert(matched==(wstring(name)==L"history.jsonl"));
        DeleteFileW(path.c_str());
    }
    watch.stop();
    assert(RemoveDirectoryW(folder.c_str()));
}

int main() {
    watchTest();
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
    assert(FileWatch::localMask(L"widget.txt")==0);
    assert(FileWatch::localMask(L"claude.json")==4);
    assert(FileWatch::localMask(L"openrouter.activity")==8);
    assert(FileWatch::localMask(L"deepseek.activity")==16);
    assert(FileWatch::localMask(L"custom.json")==32);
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
    puts("Native tests passed");
}
