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
    Schedule p;
    for(int expected:{3,6,12,15,15}) {
        p.finish(100,false,0);
        assert(p.minutes()==expected && p.due==100+60*expected);
    }
    p.finish(100,false,200);
    assert(p.due==202);
    p.finish(100,true,0);
    assert(p.minutes()==3);
    PauseState pause;
    pause.hidden=true;assert(pause.paused());
    pause.hidden=false;pause.locked=true;assert(pause.paused());
    pause.suspended=true;pause.locked=false;assert(pause.paused());
    pause.suspended=false;assert(!pause.paused());
    ProviderPlan codex,agy;
    codex.watching=agy.watching=true;
    codex.finish(100,true,false,true,0);
    agy.finish(100,true,false,true,0);
    assert(codex.due()==1000 && agy.due()==1000);
    assert(codex.activity(400) && codex.due()==412 && agy.due()==1000);
    assert(!codex.activity(405) && codex.due()==412);
    codex.finish(413,false,false,false,0);
    assert(codex.activity(414) && codex.due()==593 && codex.lastDirect==100);
    codex.finish(594,false,false,false,640);
    assert(codex.due()==654);
    assert(!codex.activity(620));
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
