#include "model.h"
#include <cassert>
#include <cstdio>

int main() {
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
    p.hidden=true;assert(p.paused());
    p.hidden=false;p.locked=true;assert(p.paused());
    p.suspended=true;p.locked=false;assert(p.paused());
    p.suspended=false;assert(!p.paused());
    assert(until(3661,1)==L"1시간 1분");
    puts("Native tests passed");
}
