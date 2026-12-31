// Exercise the actual layout and hit regions with a memory DC and synthetic data.
#include "widget.cpp"
#include <cassert>

static void testFileNotifications(const wstring& root) {
    auto previousHome=env(L"LOCALAPPDATA");
    auto dir=root+L"\\AiMeter";
    assert(CreateDirectoryW(root.c_str(),nullptr) && CreateDirectoryW(dir.c_str(),nullptr));
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str()));
    for(size_t i:{2,5}) {
        auto file=dir+(i==2?L"\\claude.json":L"\\custom.json");
        auto write=[&](const char* bytes,const FILETIME* stamp) {
            HANDLE h=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            assert(h!=INVALID_HANDLE_VALUE);
            DWORD n=0;
            assert(WriteFile(h,bytes,3,&n,nullptr) && n==3);
            if(stamp) assert(SetFileTime(h,nullptr,nullptr,stamp));
            CloseHandle(h);
        };
        write("[1]",nullptr);
        WIN32_FILE_ATTRIBUTE_DATA attr{};
        assert(GetFileAttributesExW(file.c_str(),GetFileExInfoStandard,&attr));
        sources[i].rows={{L"",L"",L"",80}};
        assert(!unchangedFile(i));
        assert(watches[3].start(dir,FileWatch::Local));
        assert(watches[3].recover().mask==0);
        write("[2]",&attr.ftLastWriteTime);
        assert(WaitForSingleObject(watches[3].io.hEvent,2000)==WAIT_OBJECT_0);
        onActivity();
        assert((dirtyFiles&(1u<<i)) && !unchangedFile(i));
        assert(watches[3].recover().mask==0);
        auto second=dir+L"\\copilot.activity";
        assert(CopyFileW(file.c_str(),second.c_str(),TRUE));
        assert(watches[3].recover().mask==(1u<<6));
        assert(DeleteFileW(second.c_str()) && !watches[3].recover().mask);
        watches[3].stop();
        sources[i].rows.clear();
        assert(DeleteFileW(file.c_str()));
    }
    auto originalOrder=order;
    auto originalPlans=plans;
    bool codex=sources[0].selected,claude=sources[2].selected;
    sources[0].selected=sources[2].selected=true;
    auto session=root+L"\\rollout-check.jsonl",local=dir+L"\\claude.json";
    auto touch=[](const wstring& path) {
        HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        assert(f!=INVALID_HANDLE_VALUE);
        CloseHandle(f);
    };
    for(bool codexLast:{true,false}) {
        assert(watches[0].start(root,FileWatch::Sessions));
        assert(watches[3].start(dir,FileWatch::Local));
        touch(codexLast?local:session);
        Sleep(40);
        touch(codexLast?session:local);
        for(int i:{0,3}) assert(WaitForSingleObject(watches[i].io.hEvent,2000)==WAIT_OBJECT_0);
        onActivity();
        assert(order[0]==(codexLast?0u:2u) && order[1]==(codexLast?2u:0u));
        for(int i:{0,3}) watches[i].stop();
        assert(DeleteFileW(session.c_str()) && DeleteFileW(local.c_str()));
    }
    auto previousCodex=env(L"CODEX_HOME");
    assert(SetEnvironmentVariableW(L"CODEX_HOME",root.c_str()));
    auto selected=sources;
    for(auto& s:sources) s.selected=false;
    sources[0].selected=true;
    plans[0].lastActivity=time(nullptr)-idleSeconds-1;
    testing=false;
    updateWatches();
    assert(missingWatches==1 && watchTimerArmed);
    schedule.hidden=true;
    updateWatches();
    assert(!watchTimerArmed);
    schedule.hidden=false;
    updateWatches();
    assert(watchTimerArmed);
    auto sessions=root+L"\\sessions";
    assert(CreateDirectoryW(sessions.c_str(),nullptr));
    auto savedOrder=order;
    plans[0].waking=false;
    auto lastActivity=plans[0].lastActivity;
    proc(win,WM_TIMER,CheckWatches,0);
    assert(!missingWatches && watchTimerArmed && plans[0].watching);
    assert(!plans[0].waking && plans[0].lastActivity==lastActivity);
    auto noise=sessions+L"\\unrelated.txt";
    touch(noise);
    assert(!watches[0].recover().mask);
    assert(DeleteFileW(noise.c_str()));
    auto old=root+L"\\previous";
    assert(MoveFileW(sessions.c_str(),old.c_str()));
    assert(CreateDirectoryW(sessions.c_str(),nullptr));
    auto first=sessions+L"\\rollout-first.jsonl";
    touch(first);
    proc(win,WM_TIMER,CheckWatches,0);
    assert(watches[0].sameDirectory() && plans[0].waking);
    assert(plans[0].next==plans[0].lastActivity+12 && order==savedOrder && !worker.process);
    auto ignored=old+L"\\rollout-ignored.jsonl";
    touch(ignored);
    assert(WaitForSingleObject(watches[0].io.hEvent,100)==WAIT_TIMEOUT);
    Sleep(40);
    auto second=sessions+L"\\rollout-second.jsonl";
    touch(second);
    assert(WaitForSingleObject(watches[0].io.hEvent,2000)==WAIT_OBJECT_0);
    auto recovered=watches[0].recover();
    assert(recovered.mask==1 && recovered.unconfirmed);
    assert(watches[0].consume().mask==1);
    KillTimer(win,Poll);
    sources[0].selected=false;
    updateWatches();
    assert(!watchTimerArmed && !watches[0].io.hEvent);
    auto previousProfile=env(L"USERPROFILE");
    assert(SetEnvironmentVariableW(L"USERPROFILE",root.c_str()));
    auto gemini=root+L"\\.gemini",home=gemini+L"\\antigravity-cli";
    auto conversations=home+L"\\conversations",wal=conversations+L"\\activity.db-wal";
    assert(CreateDirectoryW(gemini.c_str(),nullptr) && CreateDirectoryW(home.c_str(),nullptr));
    sources[1].selected=true;
    auto& ag=plans[1];
    ag={};ag.lastActivity=time(nullptr)-idleSeconds-1;
    updateWatches();
    assert(missingWatches==4);
    assert(CreateDirectoryW(conversations.c_str(),nullptr));
    ag.lastAttempt=time(nullptr);
    touch(wal);
    proc(win,WM_TIMER,CheckWatches,0);
    assert(!missingWatches && ag.idle(time(nullptr)) && !ag.waking);
    current=1;
    assert(activityNotBefore(2)==LLONG_MAX && !activityNotBefore(1));
    current=-1;
    ag.lastAttempt=time(nullptr)-11;
    Sleep(40);
    auto db=conversations+L"\\new.db";
    touch(db);
    assert(watches[2].recover(activityNotBefore(2)).mask==2);
    sources[1].selected=false;
    updateWatches();
    assert(DeleteFileW(wal.c_str()) && DeleteFileW(db.c_str()));
    assert(RemoveDirectoryW(conversations.c_str()) && RemoveDirectoryW(home.c_str()) && RemoveDirectoryW(gemini.c_str()));
    assert(SetEnvironmentVariableW(L"USERPROFILE",previousProfile.empty()?nullptr:previousProfile.c_str()));
    testing=true;
    sources=selected;
    assert(DeleteFileW(ignored.c_str()) && RemoveDirectoryW(old.c_str()));
    assert(DeleteFileW(first.c_str()) && DeleteFileW(second.c_str()) && RemoveDirectoryW(sessions.c_str()));
    assert(SetEnvironmentVariableW(L"CODEX_HOME",previousCodex.empty()?nullptr:previousCodex.c_str()));
    sources[0].selected=codex;sources[2].selected=claude;
    order=originalOrder;plans=originalPlans;
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA",previousHome.empty()?nullptr:previousHome.c_str()));
    assert(RemoveDirectoryW(dir.c_str()) && RemoveDirectoryW(root.c_str()));
}

static void testAlertsDuringQuery() {
    assert(testing && current<0 && !pending && !worker.process && codexStatuses.empty());
    auto previous=sources[3];
    auto plan=plans[3];
    auto last=lastQuery;
    auto ready=refreshReady;
    current=3;
    worker.process=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(worker.process);
    worker.started=GetTickCount64();
    auto handle=worker.process;
    auto send=[&](wstring line) {
        COPYDATASTRUCT data{codexStatusMessage,DWORD(line.size()*sizeof(wchar_t)),line.data()};
        assert(proc(win,WM_COPYDATA,0,LPARAM(&data)));
        assert(current==3 && worker.process==handle && !pending && lastQuery==last);
    };
    readWorker();
    send(L"submit\tbusy\ta\tDemo\t1");
    send(L"approval\tbusy\ta\tDemo\t2");
    assert(unreadCount()==1 && featuredTask()->waiting());
    readWorker();
    send(L"work\tbusy\ta\tDemo\t3");
    assert(!unreadCount() && featuredTask()->running());
    send(L"done\tbusy\ta\tDemo\t4");
    assert(unreadCount()==1 && featuredTask()->event==L"done");
    worker.bytes="time\t123\nrow\t\tmock\t63\t0\t0\t\n";
    assert(SetEvent(handle));
    readWorker();
    assert(current<0 && !worker.process && !pending);
    assert(sources[3].rows.size()==1 && sources[3].rows.front().left==63);
    assert(unreadCount()==1 && featuredTask()->event==L"done");
    codexStatuses.clear();
    syncTaskClock();
    sources[3]=previous;
    plans[3]=plan;
    lastQuery=last;
    refreshReady=ready;
    puts("Approval, resumed work and completion during pending usage read passed");
}

static void testConnectivity() {
    assert(!internetAccess(NLM_CONNECTIVITY_DISCONNECTED));
    assert(!internetAccess(NLM_CONNECTIVITY_IPV4_LOCALNETWORK));
    assert(internetAccess(NLM_CONNECTIVITY_IPV4_INTERNET) && internetAccess(NLM_CONNECTIVITY_IPV6_INTERNET));
    assert(testing && online && current<0 && !pending);
    auto originalSources=sources;
    auto originalPlans=plans;
    auto originalHelper=helper;
    auto originalQuery=lastQuery;
    auto originalDeadline=refreshReady;
    auto now=time(nullptr);
    helper=modulePath(); // This test executable returns fixtures for --read.
    for(size_t i=0;i<sources.size();++i) {
        sources[i].selected=true;
        plans[i]={};plans[i].lastActivity=now;
    }
    auto& remote=sources[3];
    remote.rows={{L"",L"balance",L"$5"}};
    remote.error.clear();remote.queried=now-100;
    current=3;localRead=discard=false;
    worker.process=CreateEventW(nullptr,TRUE,TRUE,nullptr);
    assert(worker.process);
    worker.bytes="error\tmock failure";
    pending=0x7f;
    manualUntil=GetTickCount64()+60000;
    assert(setOnline(false,now) && discard && pending==fileProviders);
    assert(!setOnline(false,now) && reconnectMask==(0x7f^fileProviders));
    assert(!requested(3,now) && !requested(1,now) && !requested(0,now));
    assert(wstring(queryState(3,now))==L"오프라인" && refreshHint(now).find(L"오프라인")!=wstring::npos);
    readWorker();
    assert(current==2 && remote.rows[0].amount==L"$5" && remote.error.empty() && remote.queried==now-100);
    auto finish=[]() {
        assert(worker.process && WaitForSingleObject(worker.process,5000)==WAIT_OBJECT_0);
        readWorker();
    };
    finish();
    assert(current==5 && sources[2].rows[0].left==71);
    finish();
    assert(current<0 && !pending && sources[5].rows[0].left==82);
    refreshReady=0;
    assert(canRefresh() && refreshStatus().find(L"로컬")!=wstring::npos);
    sources[2].selected=sources[5].selected=false;
    assert(!canRefresh() && upcoming(now)<0);
    // A rejected local Codex snapshot must not fall through to an external CLI.
    plans[0].lastDirect=now;
    sources[0].error.clear();
    sources[0].rows={{L"",L"주간",L"",47}};
    pending=1;
    nextSource();
    assert(current==0 && localRead);
    finish();
    assert(current<0 && !pending && !plans[0].lastDirect && sources[0].rows[0].left==47);
    settingsChanged(L"-Antigravity");
    assert(!(reconnectMask&2));
    for(auto& plan:plans) plan.finish(now,true);
    schedule.locked=true;
    assert(setOnline(true,now) && pending==(1u|8u|16u|64u));
    nextSource();
    assert(current<0 && !worker.process && pending==reconnectMask);
    schedule.locked=false;
    nextSource();
    for(int i:{0,3,4,6}) {
        assert(current==i && !localRead && !setOnline(true,now));
        finish();
        assert(sources[i].error.empty() && sources[i].rows[0].left==63);
    }
    assert(!pending && !reconnectMask && current<0 && !worker.process);
    for(auto& plan:plans) plan.lastActivity=now-idleSeconds;
    assert(setOnline(false,now) && setOnline(true,now) && !pending);
    sources=originalSources;plans=originalPlans;helper=originalHelper;
    lastQuery=originalQuery;refreshReady=originalDeadline;
    puts("Offline local reads, in-flight discard, snapshot fallback, locked and duplicate reconnect passed");
}

static void testPendingQueries() {
    auto& plan=plans[1];
    auto& source=sources[1];
    auto now=time(nullptr);
    current=0;pending=2;
    plan.lastActivity=now;
    plan.finish(now-181,true);
    plan.interval(3);
    assert(queryState(1,now));
    plan.interval(15);
    assert(!queryState(1,now) && plan.scheduled(now));
    single=true;browsing=1;
    assert(refreshHint(now).find(localTime(plan.next))!=wstring::npos);
    manualUntil=GetTickCount64()+60000;
    assert(queryState(1,now) && requested(1,now));
    manualUntil=0;
    pending=0;current=1;
    single=false;browsing=noSource;

    // Simulate a completed CLI while hidden and run the actual bundled parser.
    auto exe=modulePath();
    helper=exe.substr(0,exe.find_last_of(L'\\'))+L"\\..\\AiMeterWidget.Forms.exe";
    worker.process=CreateEventW(nullptr,TRUE,TRUE,nullptr);
    assert(worker.process);
    worker.bytes=R"({"command":{"data":{"groups":[{"name":"Test","buckets":[{"window":"weekly","remaining_fraction":0.42}]}]}}})";
    schedule.hidden=true;readingAgy=true;
    readWorker();
    assert(deferredAgy.fresh() && pending==2 && current==-1 && !worker.process);
    deferredAgy.received-=5;
    auto received=deferredAgy.received;
    schedule.hidden=false;
    nextSource();
    assert(current==1 && !readingAgy && worker.process && !deferredAgy.fresh());
    assert(WaitForSingleObject(worker.process,10000)==WAIT_OBJECT_0);
    readWorker();
    assert(current==-1 && !pending && source.error.empty() && source.rows.size()==1);
    assert(source.rows[0].group==L"Test" && source.rows[0].left==42 && source.queried==received);
    deferredAgy.keep("expired");
    deferredAgy.expires=GetTickCount64();
    proc(win,WM_TIMER,ExpireAgy,0);
    assert(deferredAgy.raw.empty() && !deferredAgy.fresh());
    deferredAgy.keep("disconnect");
    settingsChanged(L"-Antigravity");
    assert(deferredAgy.raw.empty() && !source.selected);
}

static void testTaskTiming() {
    auto send=[](wstring line,ULONGLONG now) {
        COPYDATASTRUCT packet{codexStatusMessage,DWORD(line.size()*sizeof(wchar_t)),line.data()};
        const CodexStatus* alert=nullptr;
        assert(receiveCodexStatus(packet,alert,now));
    };
    assert(longTaskMinutes==10);
    send(L"submit\tclock\ta\tDemo\t1",1000);
    send(L"work\tclock\ta\tDemo\t2",61000);
    send(L"work\tclock\ta\tDemo\t3",120000);
    assert(codexStatuses.front().liveTime(121000)==L"02:00");
    send(L"approval\tclock\ta\tDemo\t4",301000);
    send(L"approval\tclock\ta\tDemo\t5",601000);
    assert(!codexStatuses.front().longRunning(901000));
    assert(codexStatuses.front().liveTime(901000)==L"10:00");
    send(L"input\tclock\ta\tDemo\t6",901000);
    assert(codexStatuses.front().details(961000)==L" · 대기 01:00 · 실행 05:00 · 전체 16:00");
    send(L"work\tclock\ta\tDemo\t7",961000);
    send(L"work\tclock\ta\tDemo\t8",1001000);
    assert(!codexStatuses.front().longRunning(1260999));
    assert(codexStatuses.front().longRunning(1261000));
    assert(codexStatuses.front().liveTime(1261000)==L"10:00");
    send(L"work\tnew\tb\tOther\t9",1261000);
    assert(featuredTask(1261000)->session==L"clock");
    send(L"input\tnew\tb\tOther\t10",1262000);
    assert(featuredTask(1262000)->event==L"input");
    send(L"done\tclock\ta\tDemo\t11",1263000);
    assert(!codexStatuses.front().longRunning(9000000));
    assert(codexStatuses.front().details(9000000)==L" · 실행 10:02 · 전체 21:02");
    send(L"submit\tclock\tc\tDemo\t12",1300000);
    assert(codexStatuses.front().liveTime(1301000)==L"00:01");
    send(L"approval\tunknown\tz\tDemo\t13",1302000);
    assert(codexStatuses.front().details(1304000)==L" · 대기 00:02");
    codexStatuses.clear();
    puts("Active time, wait transitions, long task priority and completion passed");
}

static void testCodexResume() {
    wchar_t dir[MAX_PATH],path[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,dir) && GetTempFileNameW(dir,L"amt",0,path));
    codexLog={};
    codexLog.path=path;
    const CodexStatus* alert=nullptr;
    auto send=[&](wstring line,ULONGLONG now) {
        COPYDATASTRUCT data{codexStatusMessage,DWORD(line.size()*sizeof(wchar_t)),line.data()};
        return receiveCodexStatus(data,alert,now);
    };
    assert(send(L"submit\tprivate-id\tprivate-turn\tPrivate\t1\t123456789abc",1000));
    assert(send(L"done\tprivate-id\tprivate-turn\tPrivate\t3",3000) && alert && alert->unread);
    assert(!send(L"work\tprivate-id\tprivate-turn\tPrivate\t2",4000));
    assert(!send(L"work\tprivate-id\tprivate-turn\tPrivate\t3",4000));
    assert(!send(L"work\tprivate-id\tother\tPrivate\t4",4000));
    assert(!send(L"work\tprivate-id\t\tPrivate\t4",4000));
    assert(!send(L"done\tprivate-id\tprivate-turn\tPrivate\t4",4000));
    assert(send(L"work\tprivate-id\tprivate-turn\tPrivate\t5",7000) && !alert);
    assert(!unreadCount() && featuredTask(8000)->tab==L"123456789abc");
    assert(featuredTask(8000)->runTime(8000)==3000 && featuredTask(8000)->started==1000);
    assert(send(L"work\tprivate-id\tprivate-turn\tPrivate\t6",8000) && !alert);
    assert(send(L"done\tprivate-id\tprivate-turn\tPrivate\t7",9000) && alert);
    assert(alert->priorRun==4000 && alert->unread && alert->traceNumber==1);
    assert(send(L"submit\tother\tt\tB\t8",10000) && !alert);
    for(int i=0;i<3;++i) {
        assert(send(L"approval\tother\tt\tB\t"+to_wstring(9+2*i),11000+i*2000) && alert);
        assert(send(L"work\tother\tt\tB\t"+to_wstring(10+2*i),12000+i*2000) && !alert);
        TaskSummary summary(12000+i*2000);
        assert(summary.rightPanel()==TaskFilter::Running && summary.regularCount==1);
        assert(taskAt(0)->stamp==7 && taskAt(0)->traceNumber==1 && summary.regular->traceNumber==2);
    }
    auto running=taskMenu(TaskFilter::Running);
    assert(GetMenuItemCount(running)==1 && menuSessions[0]==L"other");
    DestroyMenu(running);
    assert(readFocusedTab(L"Codex-123456789abc") && TaskSummary(17000).rightPanel()==TaskFilter::All);
    assert(send(L"interrupt\tother\tt\tB\t15",17000));
    assert(!send(L"work\tother\tt\tB\t16",18000));
    assert(send(L"end\tother\tt\tB\t17",19000));
    assert(!send(L"work\tother\tt\tB\t18",20000));
    assert(send(L"done\tClaude:child\tt\tPrivate\t19",21000));
    assert(!send(L"work\tClaude:child\tt\tPrivate\t20",22000));
    balloonTrace=1;
    proc(nullptr,Tray,1,NIN_BALLOONSHOW);
    proc(nullptr,Tray,1,NIN_BALLOONSHOW);
    std::optional<std::string> bytes;
    assert(readBytes(path,bytes) && bytes && bytes->find("# start\r\n")==0);
    assert(bytes->find("\t1\tresume\r\n")!=std::string::npos && bytes->find("\t2\twork\r\n")!=std::string::npos);
    assert(bytes->find("private")==std::string::npos && bytes->find("Private")==std::string::npos &&
           bytes->find("123456789abc")==std::string::npos && bytes->find("child")==std::string::npos);
    assert(bytes->find("\t1\tshown\r\n")!=std::string::npos);
    assert(std::count(bytes->begin(),bytes->end(),'\n')==15);
    auto saved=bytes;
    codexLog.enabled=false;
    assert(send(L"submit\tother\tnew\tPrivate\t21",23000));
    assert(readBytes(path,bytes) && saved==bytes);
    codexLog.enabled=true;
    auto file=_wfopen(path,L"wb");
    assert(file && !fseek(file,CodexEventLog::limit-1,SEEK_SET) && fputc('x',file)=='x' && !fclose(file));
    assert(send(L"work\tother\tnew\tPrivate\t22",24000));
    auto backup=codexLog.path+L".1";
    assert(readBytes(backup,bytes) && bytes && bytes->size()==CodexEventLog::limit);
    assert(readBytes(path,bytes) && bytes && bytes->find("\t3\twork\r\n")!=std::string::npos);
    assert(DeleteFileW(path) && DeleteFileW(backup.c_str()));
    codexLog.path=dir; // An unavailable log must not block the actual alert.
    assert(send(L"done\tother\tnew\tPrivate\t23",25000) && alert);
    codexLog={};
    assert(send(L"submit\tmissing\tturn\tDemo\t24",26000));
    assert(send(L"done\tmissing\t\tDemo\t25",27000));
    assert(!send(L"work\tmissing\tturn\tDemo\t26",28000));
    assert(!send(L"submit\tmissing\tturn\tDemo\t26",28000));
    codexStatuses.clear();
    puts("Codex resume, simultaneous work and unread answers, private bounded log passed");
}

static void testCodexStatuses() {
    testTaskTiming();
    testCodexResume();
    auto send=[](wstring line) {
        COPYDATASTRUCT data{codexStatusMessage,DWORD(line.size()*sizeof(wchar_t)),line.data()};
        return proc(nullptr,WM_COPYDATA,0,LPARAM(&data))!=0;
    };
    assert(!featuredTask());
    auto empty=taskMenu();
    assert(empty && GetSubMenu(empty,4) && menuSessions.empty());
    DestroyMenu(empty);
    assert(!send(L"approval\tbroken"));
    assert(!send(L"approval\tbad/session\tturn-a\tAlpha\t1"));
    assert(send(L"submit\tclock\ta\tDemo\t1"));
    auto began=codexStatuses.front().started;
    assert(began && codexStatuses.front().duration(began+204000)==L"03:24");
    assert(send(L"work\tclock\ta\tDemo\t2"));
    assert(codexStatuses.front().started==began && codexStatuses.front().duration(began+3601000)==L"1:00:01");
    assert(send(L"done\tclock\ta\tDemo\t3"));
    assert(codexStatuses.front().duration(began+7200000)==codexStatuses.front().duration());
    codexStatuses.front().started=1;
    assert(send(L"submit\tclock\tb\tDemo\t4") && codexStatuses.front().started>1);
    codexStatuses.clear();
    assert(send(L"submit\tsession-a\tturn-a\tAlpha & Beta\t10"));
    assert(send(L"approval\tsession-a\tturn-a\tAlpha & Beta\t20"));
    assert(!send(L"submit\tsession-a\tturn-a\tAlpha & Beta\t21"));
    assert(unreadCount()==1 && currentSignal()==Signal::Waiting);
    auto alert=featuredTask();
    assert(!audible(alert));
    codexOptions|=AlertSound;
    assert(audible(alert));
    schedule.locked=true;
    assert(!audible(alert));
    schedule.locked=false;
    schedule.suspended=true;
    assert(!audible(alert));
    schedule.suspended=false;
    codexOptions&=~ApprovalAlerts;
    assert(!audible(alert));
    codexOptions|=ApprovalAlerts;
    proc(nullptr,WM_COMMAND,markCodexRead,0);
    assert(!audible(alert));
    codexOptions&=~AlertSound;
    assert(send(L"approval\tsession-a\tturn-a\tAlpha & Beta\t22"));
    assert(unreadCount()==0);
    assert(send(L"submit\tsession-b\tturn-b\tOther\t30"));
    assert(!send(L"work\tsession-a\tturn-a\tAlpha & Beta\t15"));
    assert(featuredTask() && featuredTask()->session==L"session-b");
    assert(codexStatuses[0].session==L"session-b" && codexStatuses[1].event==L"approval");
    assert(send(L"error\tsession-a\tturn-a\tAlpha & Beta\t40"));
    assert(currentSignal()==Signal::Error);
    assert(send(L"work\tsession-a\tturn-a\tAlpha & Beta\t50"));
    assert(send(L"input\tsession-a\tturn-a\tAlpha & Beta\t51"));
    assert(unreadCount()==1 && codexStatuses.front().event==L"input");
    assert(send(L"work\tsession-a\tturn-a\tAlpha & Beta\t52"));
    assert(unreadCount()==0);
    assert(send(L"done\tsession-a\tturn-a\tAlpha & Beta\t60"));
    assert(featuredTask()->event==L"done");
    proc(nullptr,WM_COMMAND,markCodexRead,0);
    assert(featuredTask() && featuredTask()->session==L"session-b");
    codexStatuses.front().unread=true;
    assert(!send(L"approval\tsession-a\tturn-a\tAlpha & Beta\t70"));
    assert(currentSignal()==Signal::Done);
    assert(send(L"end\tsession-b\t\tOther\t80"));
    assert(taskHint().find(L"Alpha & Beta · ession-a · 답변 완료")!=wstring::npos);
    auto menu=CreatePopupMenu();
    appendCodexStatuses(menu);
    auto submenu=GetSubMenu(menu,0);
    assert(submenu && GetMenuItemCount(submenu)==6 && unreadCount()==1);
    assert(GetMenuState(submenu,toggleEventLog,MF_BYCOMMAND)&MF_CHECKED);
    auto durations=GetSubMenu(submenu,4);
    assert(durations && GetMenuItemCount(durations)==4);
    assert(GetMenuState(durations,longTaskBase+1,MF_BYCOMMAND)&MF_CHECKED);
    wchar_t row[128]{};
    assert(GetMenuStringW(submenu,0,row,128,MF_BYPOSITION));
    assert(wstring(row).find(L"Codex · ● Alpha && Beta · ession-a · 답변 완료 · --:-- · ")==0);
    assert(wstring(row).find(L"기록 #")!=wstring::npos);
    proc(nullptr,WM_COMMAND,markCodexRead,0);
    assert(!unreadCount() && !featuredTask());
    DestroyMenu(menu);
    assert(send(L"submit\tsession-a\tturn-new\tAlpha & Beta\t90"));
    assert(!send(L"done\tsession-a\tturn-a\tAlpha & Beta\t95"));
    assert(send(L"interrupt\tsession-a\tturn-new\tAlpha & Beta\t100"));
    assert(send(L"done\tsession-c\tturn-c\tAlpha\t101\t123456789abc"));
    assert(send(L"approval\tsession-d\tturn-d\tAlpha\t102\t123456789def"));
    assert(featuredTask()->session==L"session-d");
    assert(!readFocusedTab(L"") && !readFocusedTab(L"000000000000") && unreadCount()==2);
    assert(readFocusedTab(L"Codex-123456789abc") && unreadCount()==1);
    assert(!readFocusedTab(L"Codex-123456789abc") && codexStatuses.front().unread);
    assert(readFocusedTab(L"Codex-123456789def") && codexStatuses.front().event==L"approval");
    assert(!featuredTask());
    assert(send(L"input\tsession-e\tturn-e\tBeta\t103\t123456789def"));
    assert(readFocusedTab(L"Codex-123456789def") && unreadCount()==0);
    assert(send(L"work\tsession-g\tturn-g\tGamma\t105"));
    assert(featuredTask()->session==L"session-g");
    assert(!send(L"input\tsession-f\tturn-f\tBeta\t104\tbad id"));
    codexStatuses.clear();
    // The stack counts sessions, even when several states arrive for one turn.
    assert(send(L"input\tfirst\tt1\tProject\t10"));
    assert(send(L"approval\tsecond\tt2\tProject\t20"));
    assert(send(L"done\tfirst\tt1\tProject\t30"));
    assert(!send(L"input\tfirst\tt1\tProject\t15"));
    assert(unreadCount()==2 && codexStatuses.size()==2 && !taskAt(2));
    assert(taskAt(0)==featuredTask() && taskAt(0)->session==L"first" &&
           taskAt(0)->event==L"done" && taskAt(0)->stamp==30);
    assert(taskAt(1)->session==L"second");
    assert(send(L"submit\tfirst\tt3\tProject\t40"));
    assert(unreadCount()==1 && taskAt(0)->session==L"second");
    assert(send(L"done\tfirst\tt3\tProject\t50"));
    assert(unreadCount()==2 && taskAt(0)->turn==L"t3" && !taskAt(2));
    codexStatuses.clear();
    for(wstring provider:{L"Claude",L"Antigravity",L"Copilot"}) {
        assert(send(L"submit\t"+provider+L":same\t\tProject\t1\t123456789abc"));
        assert(send(L"done\t"+provider+L":same\t\tProject\t2\t123456789abc"));
    }
    assert(unreadCount()==3 && !readFocusedTab(L"Codex-123456789abc"));
    assert(readFocusedTab(L"Claude-123456789abc") && unreadCount()==2);
    assert(readFocusedTab(L"Antigravity-123456789abc") && unreadCount()==1);
    assert(readFocusedTab(L"Copilot-123456789abc") && unreadCount()==0);
    assert(send(L"submit\tClaude:same\t\tProject\t3\t123456789abc"));
    assert(send(L"done\tClaude:same\t\tProject\t4\t123456789abc"));
    assert(unreadCount()==1);
    codexStatuses.clear();
    wstring console=L"c00001234000056780123456789abcdef";
    assert(!send(L"done\tbad\t\tProject\t1\t"+console.substr(0,32)));
    assert(!send(L"done\tbad\t\tProject\t1\tw"+console.substr(1)));
    assert(send(L"done\tconsole-a\t\tProject\t1\t"+console));
    assert(!readFocusedTab(console.substr(0,32)+L"0") && unreadCount()==1);
    assert(readFocusedTab(console) && unreadCount()==0);
    assert(send(L"done\tconsole-b\t\tProject\t2\t"+console));
    assert(readFocusedTab(console) && unreadCount()==0);
    codexStatuses.clear();
    auto directId=console.substr(1);
    assert(!send(L"done\tbad\t\tProject\t1\tu"+directId+L"x"));
    assert(send(L"done\tdirect\t\tProject\t1\tu"+directId));
    assert(codexStatuses.front().direct() && !codexStatuses.front().console());
    assert(!readFocusedTab(console) && readFocusedTab(L"u"+directId));
    assert(send(L"done\tactive\t\tProject\t2\tf"+directId));
    assert(codexStatuses.front().direct() && unreadCount()==0);
    codexStatuses.clear();
    // Simultaneous sessions in the same folder must retain independent tab bindings.
    auto firstTab=L"u"+directId;
    wstring secondTab=L"u123456789abcdef0123456789abcdef0";
    assert(send(L"submit\tfirst\tt1\tDemo\t1\t"+firstTab));
    assert(send(L"submit\tsecond\tt2\tDemo\t2\t"+secondTab));
    assert(send(L"work\tfirst\tt1\tDemo\t3"));
    assert(send(L"input\tfirst\tt1\tDemo\t4"));
    assert(readFocusedTab(firstTab));
    assert(send(L"work\tfirst\tt1\tDemo\t5"));
    assert(send(L"done\tsecond\tt2\tDemo\t6"));
    assert(send(L"done\tfirst\tt1\tDemo\t7"));
    assert(unreadCount()==2 && readFocusedTab(secondTab));
    assert(unreadCount()==1 && featuredTask()->session==L"first" && readFocusedTab(firstTab));
    assert(send(L"submit\tfirst\tt3\tDemo\t8"));
    assert(send(L"done\tfirst\tt3\tDemo\t9"));
    assert(!readFocusedTab(firstTab) && unreadCount()==1);
    assert(send(L"submit\tfirst\tt4\tDemo\t10\t"+firstTab));
    assert(send(L"done\tfirst\tt4\tDemo\t11\t"+secondTab));
    assert(!readFocusedTab(firstTab) && readFocusedTab(secondTab));
    codexStatuses.clear();
    for(int i=0;i<1000;i++)
        assert(send(L"submit\tbulk-"+to_wstring(i)+L"\tturn\tBulk\t"+to_wstring(101+i)));
    assert(codexStatuses.size()==64 && codexStatuses.front().session==L"bulk-999" &&
        codexStatuses.back().session==L"bulk-936");
    codexStatuses.clear();
}

static void testMonitorRestore() {
    wchar_t dir[MAX_PATH],path[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,dir) && GetTempFileNameW(dir,L"amp",0,path));
    config=path;
    loadConfig();
    // Simulate a saved monitor beyond the current desktop during sign-in.
    int missing=GetSystemMetrics(SM_XVIRTUALSCREEN)+GetSystemMetrics(SM_CXVIRTUALSCREEN)+100;
    preferredPosition=POINT{missing,32};
    layout(true);
    RECT r;
    assert(GetWindowRect(win,&r) && r.left!=missing);
    assert(resetsEnabled);
    resetsEnabled=false;
    codexLog.enabled=false;
    longTaskMinutes=30;
    assert(writeConfig());
    resetsEnabled=true;
    codexLog.enabled=true;
    longTaskMinutes=10;
    loadConfig();
    assert(longTaskMinutes==30);
    longTaskMinutes=10;
    assert(!resetsEnabled && !codexLog.enabled);
    codexLog.enabled=true;
    resetsEnabled=true;
    assert(preferredPosition && preferredPosition->x==missing && preferredPosition->y==32);

    // A manual move supersedes the disconnected monitor, even with a pending retry.
    RECT area;
    assert(SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0));
    auto moveTo=[](int x,int y) {
        assert(SetWindowPos(win,nullptr,x,y,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE));
    };
    auto right=MonitorFromPoint({GetSystemMetrics(SM_CXSCREEN),32},MONITOR_DEFAULTTONULL);
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    if(right && GetMonitorInfoW(right,&info) && info.rcWork.right-info.rcWork.left>width+24) {
        preferredPosition=POINT{info.rcWork.right-width-24,info.rcWork.top+32};
        assert(writeConfig());
        loadConfig();
        moveTo(area.left,area.top);
        proc(win,WM_DISPLAYCHANGE,0,0);
        assert(GetWindowRect(win,&r) && r.right==info.rcWork.right-24 && r.top==info.rcWork.top+32);
        puts("Secondary monitor restore passed");
    }
    int x=area.left+48,y=area.top+32;
    moveTo(x,y);
    proc(win,WM_EXITSIZEMOVE,0,0);
    loadConfig();
    assert(preferredPosition && preferredPosition->x==x && preferredPosition->y==y);
    assert(!preferredDisplay.empty() && displayOffset.x==48 && displayOffset.y==32);
    auto savedDisplay=preferredDisplay;
    preferredDisplay=L"missing";
    layout(true);
    assert(GetWindowRect(win,&r) && r.left==x && r.top==y && preferredDisplay==L"missing");
    preferredDisplay=savedDisplay;
    auto restored=restoreOffset({-1920,40,0,1080},displayOffset,144);
    assert(restored.x==-1848 && restored.y==88);
    // Shift the work area origin for left and top taskbars on a reattached display.
    for(int scale:{96,120,144,192}) {
        auto left=restoreOffset({-1872,0,0,1080},displayOffset,scale);
        auto top=restoreOffset({-1920,48,0,1080},displayOffset,scale);
        assert(left.x-top.x==48 && top.y-left.y==48);
        assert(left.x==-1872+scale/2 && top.y==48+scale/3);
    }
    for(int scale:{144,192,120,96}) {
        proc(win,WM_DPICHANGED,MAKELONG(scale,scale),LPARAM(&r));
        assert(dpi==scale && GetWindowRect(win,&r) && r.right-r.left==px(width));
    }
    proc(win,WM_SETTINGCHANGE,SPI_SETWORKAREA,0);
    moveTo(x+50,y);
    proc(win,WM_DISPLAYCHANGE,0,0);
    assert(GetWindowRect(win,&r) && r.left==x && r.top==y);
    moveTo(x+50,y);
    proc(win,WM_TIMER,RestorePosition,0);
    assert(GetWindowRect(win,&r) && r.left==x && r.top==y);
    assert(DeleteFileW(path));
    config.clear();
    savedConfig.reset();
    preferredPosition.reset();
    preferredDisplay.clear();
}

static void testRoundedWindow() {
    auto screen=GetDC(nullptr);
    Buffer source;
    RoundedWindow surface;
    int original=dpi;
    for(int scale:{96,120,144,192}) for(int span:{240,260,316}) {
        dpi=scale;
        source.init(screen,span,95);
        int w=source.w,h=source.h,r=px(16);
        RECT full{0,0,w,h};
        assert(surface.prepare(source.dc,w,h,r));
        PatBlt(source.dc,0,0,w,h,WHITENESS);
        assert(surface.copy(source.dc,full));
        auto at=[&](int x,int y){return surface.pixels[y*w+x];};
        assert(!at(0,0) && at(r,0)==0xffffffff && at(0,h-px(19))==0xffffffff);
        int partial=0;
        for(int y=0;y<r;++y) for(int x=0;x<r;++x) {
            DWORD p=at(x,y);
            assert(p==at(w-1-x,y) && p==at(x,h-1-y) && p==at(w-1-x,h-1-y));
            assert(p==at(y,x) && (!x || p>=at(x-1,y)));
            assert(p==(p>>24)*0x01010101u);
            if(p && p!=0xffffffff) ++partial;
        }
        assert(partial>=r);
        assert(surface.copy(source.dc,{0,0,r,r}));
        for(int y=0;y<r;++y) for(int x=0;x<r;++x) assert(at(x,y)==at(w-1-x,y));
        PatBlt(source.dc,0,0,w,h,BLACKNESS);
        assert(surface.copy(source.dc,{r,r,w-r,h-r}));
        assert(at(r,r)==0xff000000 && at(r-1,r)==0xffffffff);
        printf("Rounded frame %dx%d at %d DPI: %d partial pixels per corner\n",w,h,scale,partial);
    }
    assert(RoundedWindow::premultiply(0x00fe8000,128)==0x807f4000);
    source.reset();surface.reset();ReleaseDC(nullptr,screen);
    dpi=original;
}
static void testMemoryCache() {
    HelperCache cache;
    cache.started=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    assert(!cache.current() && cache.started);
    cache.refreshAt=GetTickCount64()+60000;
    assert(cache.current());
    assert(SetEvent(cache.started) && !cache.current());
    cache.refreshAt=GetTickCount64();
    assert(!cache.current());

    HANDLE self=nullptr;
    assert(DuplicateHandle(GetCurrentProcess(),GetCurrentProcess(),GetCurrentProcess(),
                           &self,0,FALSE,DUPLICATE_SAME_ACCESS));
    auto finished=CreateEventW(nullptr,TRUE,TRUE,nullptr);
    assert(finished);
    cache.processes={finished,self};
    MemoryReading reading;
    cache.sample(reading);
    assert(reading.bytes && cache.processes.size()==1 && cache.processes.front()==self);
    cache.reset();
    assert(!cache.started && cache.processes.empty() && !cache.refreshAt);
}

static void testMemoryLevels() {
    MemoryHold hold;
    hold.update(1,10,1000);
    hold.update(3,10,6000);
    assert(!hold.level);
    hold.update(3,10,11000);
    assert(hold.level==1);
    hold.update(3,10,16000);
    assert(hold.level==3);
    hold.update(2,10,21000);
    assert(hold.level==2);
    hold.update(2,10,41000);
    assert(!hold.level);
    assert(!readMemoryOption(L"memoryDelay=42"));
    for(int i=0;i<17280;i++) {
        MemorySample sample;
        sample.at=i*sampleMs;
        recordMemory(sample);
        recordMemory(sample);
    }
    assert(history.size()==721 && history.back().at-history.front().at==historyMs);
    history.clear();
    assert(formatLevels(defaultLevels)==L"50,100,200,2,4,8,60,80,90");
    for(int scope=1;scope<=3;++scope) {
        memoryScope=MemoryScope(scope);
        auto step=scope==1?MiB:scope==2?GiB:100*MiB;
        for(int i=0;i<3;++i) {
            memory={defaultLevels[scope-1][i]*step-1,10000*MiB};
            assert(memoryLevel()==i);
            memory.bytes++;
            assert(memoryLevel()==i+1);
            memoryPercent=true;
            assert(memoryLevel()==i+1);
            memoryPercent=false;
        }
    }
    for(auto bad:{L"1,2,3",L"0,2,3,2,4,8,60,80,90",L"1,2,3,1,1,2,60,80,90",
                  L"1,2,3,1,2,3,60,80,101",L"10,20,30,2,4,8,60,x,90"})
        assert(!readMemoryLevels(wstring(L"memoryLevels=")+bad) && memoryLevels==defaultLevels);
    memoryScope=MemoryScope::Widget;
    memory={};
    assert(memoryLevel()==0);
}

static void testResetAlerts() {
    ResetAlerts alerts;
    Source a(L"Codex"),b(L"Claude Code");
    a.selected=b.selected=true;
    a.accept(L"time\t100\nrow\t\t5시간\t0\t120\t0\t\nrow\t\t주간\t50\t200\t0\t\n",100);
    b.accept(L"time\t100\nrow\tDemo\t5시간\t40\t120\t0\t\n",100);
    alerts.observe(a,100);
    alerts.observe(a,101);
    alerts.observe(b,102);
    a.accept(L"error\t조회 실패",103);
    alerts.observe(a,103);
    assert(alerts.upcoming.size()==3 && alerts.next()==120);
    vector<wstring> notices;
    auto notify=[&](const wstring& text){notices.push_back(text);return true;};
    assert(alerts.dispatch(119,{},notify)==120 && notices.empty());
    assert(alerts.dispatch(120,{false,true,false},notify)==LLONG_MAX);
    assert(alerts.dispatch(121,{false,false,true},notify)==LLONG_MAX && notices.empty());
    // Windows is busy. A new cycle must not replace the delayed alert.
    assert(alerts.dispatch(122,{},[](const wstring&){return false;})==152);
    b.accept(L"time\t123\nrow\tDemo\t5시간\t20\t300\t0\t\n",123);
    alerts.observe(b,123);
    assert(alerts.dispatch(152,{true,false,false},notify)==200 && notices.size()==1);
    assert(notices.front().find(L"Codex · 5시간")!=wstring::npos);
    assert(notices.front().find(L"Claude Code · Demo · 5시간")!=wstring::npos);
    alerts.dispatch(152,{},notify);
    assert(notices.size()==1);
    a.error.clear();
    alerts.observe(a,110); // Clock rollback cannot re-arm a delivered cycle.
    assert(alerts.next()==200);
    a.rows[1].reset=210;
    alerts.observe(a,160);
    assert(alerts.dispatch(200,{},notify)==210 && notices.size()==1);
    assert(alerts.dispatch(210,{},notify)==300 && notices.size()==2);
    assert(alerts.dispatch(300,{},notify)==LLONG_MAX && notices.size()==3);
    a.rows={{L"",L"미사용",L"",100,400},{L"",L"잔액",L"$1",-1,400},
            {L"",L"과거",L"",0,299},{L"",L"시각 없음",L"",25,0}};
    alerts.observe(a,301);
    assert(alerts.upcoming.empty());
    a.rows={{wstring(300,L'가'),L"테스트",L"",10,400}};
    alerts.observe(a,302);
    alerts.advance(400);
    assert(!alerts.message().empty() && alerts.message().size()<256);
    a.selected=false;
    alerts.observe(a,401);
    assert(alerts.due.empty());
    puts("Quota reset deadlines, suppression, grouping and retry passed");
}
static void testUsageHistory(const wstring& file) {
    using namespace UsagePanel;
    History data;
    time_t now=1781500000;
    int hour=hourAt(now);
    Source s(L"Codex");
    s.accept(L"time\t1781500000\nrow\t\t주간\t75\t0\t0\t\n",now);
    assert(data.collect(s,now) && !data.collect(s,now));
    s.accept(L"error\t연결 확인",now);
    assert(!data.collect(s,now));
    Source money(L"Demo");
    money.dataTime=now;
    money.rows={{L"",L"월 사용",L"1,234.5 credits"},{L"",L"잔액",L"$-2.5"},
                {L"",L"잔액",L"20 CNY"},{L"",L"기타",L"NaN USD"}};
    assert(data.collect(money,now) && data.units.size()==4);
    assert(data.saveTo(file));
    History loaded;
    assert(loaded.loadFrom(file,now));
    assert(loaded.units.at(L"credits").begin()->second.at(hour).value==1234.5);
    assert(loaded.units.at(L"USD").begin()->second.at(hour).value==-2.5);
    auto& points=loaded.units.at(L"%").at(L"Codex · 주간");
    assert(points.at(hour).value==25);
    points[hour-24]={now-86400,75};
    points[hour-168]={now-604800,40};
    assert(!summarize(points,0,hour)[22].count && summarize(points,0,hour)[23].value==25);
    assert(summarize(points,1,hour)[5].value==75 && summarize(points,2,hour)[2].value==40);
    assert(std::abs(summarize(points,3,hour)[hour%24].value-140./3)<1e-8);
    assert(loaded.prune(hour/24+28) && loaded.units.empty());
    assert(DeleteFileW(file.c_str()));
    puts("Usage history, persistence, units and four time ranges passed");
}
static void testNodeEntries() {
    assert(nodeEntryGroup(LR"("C:\Program Files\nodejs\node.exe" "C:\AI Apps\node_modules\@anthropic-ai\claude-code\cli.js" --help)")==ClaudeRam);
    assert(nodeEntryGroup(L"NODE.EXE\t-- C:/npm/node_modules/@OpenAI/Codex/bin/codex.js")==CodexRam);
    assert(nodeEntryGroup(L"node node_modules/@github/copilot/npm-loader.js")==CopilotRam);
    assert(nodeEntryGroup(L"node ./node_modules/@github/copilot/index.js")==CopilotRam);
    for(auto line:{L"",L"node",L"node cli.js",L"node app.js node_modules/@anthropic-ai/claude-code/cli.js",
                   L"node -e node_modules/@openai/codex/bin/codex.js",L"node --require node_modules/@github/copilot/index.js",
                   L"node other_node_modules/@github/copilot/index.js",L"node node_modules/@github/copilot/sdk/index.js",
                   L"node node_modules/@anthropic-ai/claude-code/cli.js.bak",L"node \"node_modules/@github/copilot/index.js",
                   L"node \"node_modules/@github/copilot/index.js\".tmp",L"other.exe node_modules/@github/copilot/index.js"})
        assert(nodeEntryGroup(line)==SeriesCount);
    NodeCache cache;
    cache.items[12]={{3,4},ClaudeRam};
    assert(cache.lookup(12,{3,4})==ClaudeRam && !cache.lookup(12,{4,4}) && !cache.lookup(13,{3,4}));
    assert(!queryNodeEntry(nullptr));
    puts("Node entry paths, argument exclusions and PID reuse passed");
}

// Optional integration test with four local Node fixtures launched by test-native.ps1.
static void testNodeProcesses(char** ids) {
    const Series expected[]={ClaudeRam,CodexRam,CopilotRam,SeriesCount};
    for(int pass=0;pass<2;++pass) {
        MemorySample point;
        auto total=measureMemory(MemoryScope::AI,&point);
        auto sum=point.bytes[WidgetRam];
        for(int i=CodexRam;i<SeriesCount;i++) sum+=point.bytes[i];
        assert(total.total && total.bytes==sum);
        for(size_t i=0;i<std::size(expected);++i) {
            DWORD pid=strtoul(ids[i],nullptr,10);
            auto it=nodeCache.items.find(pid);
            assert(it!=nodeCache.items.end() && it->second.group==expected[i]);
            if(expected[i]!=SeriesCount) assert(point.bytes[expected[i]]>=8*MiB);
        }
    }
    measureMemory(MemoryScope::Widget);
    assert(nodeCache.items.empty());
    measureMemory(MemoryScope::PC);
    assert(nodeCache.items.empty());
    puts("Node process classification and working sets passed (two scans, four fixtures)");
}
// Compare periodic updates with a freshly drawn footer at each display scale.
static void testRowRefresh() {
    testing=true;
    sample();
    auto dc=GetDC(nullptr);
    win=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,
        0,0,100,100,nullptr,nullptr,nullptr,nullptr);
    assert(win);
    makeFonts();
    memoryScope=MemoryScope::Widget;
    memoryDelay=0;
    hover={-1,-1};
    for(int scale:{96,120,144,192}) for(int count:{1,2,3}) for(bool compact:{false,true})
    for(bool mixed:{false,true}) {
        changeScale(scale);
        view=compact?Mini:Full;
        SetWindowLongPtrW(win,GWL_EXSTYLE,WS_EX_LAYERED|WS_EX_TOOLWINDOW|(compact?WS_EX_TRANSPARENT:0));
        codexStatuses.assign(count,{L"row",L"a",L"Demo",L"done",133456789000000000,true,L"",GetTickCount64()});
        if(mixed) {
            auto tick=GetTickCount64();
            codexStatuses.push_back({L"running",L"a",L"Project",L"work",1,false,L"",tick,tick});
        }
        layout();
        assert((TaskSummary().rightPanel()==TaskFilter::Running)==mixed);
        if(mixed && !compact) assert(hint(width-35,height-footer+12).find(L"작업 중 1건")!=wstring::npos);
        assert(compactMini==compact && dpi==scale);
        buffer.init(dc);
        widgetLevel=0;
        memory={90*MiB,32*GiB};
        paintAll();
        RECT full{0,0,buffer.w,buffer.h};
        present(full);
        assert(!useRegion && frame.pixels);
        ValidateRect(win,nullptr);
        assert(canRefreshRow());
        auto snapshot=[](int y,int bottom) {
            return vector<DWORD>(frame.pixels+px(y)*buffer.w,frame.pixels+px(bottom)*buffer.w);
        };
        auto top=height-footer;
        auto before=snapshot(0,top);
        auto initialTask=snapshot(top,top+taskHeight);
        auto initialMemory=snapshot(memoryTop(),height);
        if(compact) {
            setPointerDistance(distanceToCard(unit(-px(24)),height/2));
            assert(frame.lastAlpha==135);
            setPointerDistance(distanceToCard(width/2,height/2));
            assert(frame.lastAlpha==15 && clickThrough());
        }
        codexStatuses.front().received=GetTickCount64();
        refreshPulse();
        assert(widgetLevel==fullIntensity);
        auto updated=snapshot(top,top+taskHeight);
        assert(updated!=initialTask && initialMemory==snapshot(memoryTop(),height));
        proc(win,WM_TIMER,MemoryTimer,0);
        auto next=snapshot(memoryTop(),height);
        assert(next!=initialMemory && before==snapshot(0,top));
        if(compact) {
            assert(frame.lastAlpha==15);
            setPointerDistance(distanceToCard(width+48,height));
            assert(frame.lastAlpha==255);
        }
        paintAll();
        assert(frame.copy(buffer.dc,full));
        assert(updated==snapshot(top,top+taskHeight) && next==snapshot(memoryTop(),height));
    }
    frame.reset();buffer.reset();ReleaseDC(nullptr,dc);
    for(auto& f:fonts) {DeleteObject(f);f=nullptr;}
    DestroyWindow(win);win=nullptr;
    puts("Task and memory row pixels match full rendering at four DPI scales");
}
int main(int argc,char** argv) {
    if(argc==2 && !strcmp(argv[1],"--rows")) {testRowRefresh();return 0;}
    if(argc==3 && !strcmp(argv[1],"--read")) {
        if(!strcmp(argv[2],"snapshot")) {puts("error\tno new snapshot");return 0;}
        int left=!strcmp(argv[2],"Claude Code")?71:!strcmp(argv[2],"Custom")?82:63;
        printf("time\t%lld\nrow\t\tmock\t%d\t0\t0\t\n",(long long)time(nullptr),left);
        return 0;
    }
    if(argc==6 && !strcmp(argv[1],"--node-fixtures")) {testNodeProcesses(argv+2);return 0;}
    network.start(nullptr);
    auto connected=network.read();
    printf("Windows connectivity read available=%d subscribed=%d\n",int(connected.has_value()),int(network.subscribed()));
    network.stop();
    testNodeEntries();
    testRoundedWindow();
    testResetAlerts();
    testMemoryLevels();
    testMemoryCache();
    assert(memoryScope==MemoryScope::Widget && !memoryPercent);
    assert(memoryGroup(L"Codex.exe",true)==CodexRam && memoryGroup(L"codex.exe",false)==SeriesCount);
    assert(memoryGroup(L"AGY.exe",true)==AgyRam && memoryGroup(L"Antigravity.exe",true)==AgyRam);
    assert(memoryGroup(L"Claude Desktop.exe",true)==ClaudeRam && memoryGroup(L"copilot.exe",true)==CopilotRam);
    assert(memoryGroup(L"AiMeterWidget.Forms.exe",false)==WidgetRam && memoryGroup(L"node.exe",true)==SeriesCount);
    for(auto name:{L"Claude.exe",L"agy.exe",L"Copilot.exe",L"Antigravity.exe",
                   L"codex-code-mode-host.exe",L"codex-voice-host.exe",L"codex-command-runner.exe"})
        assert(memoryGroup(name,true)!=SeriesCount && memoryGroup(name,false)==SeriesCount);
    for(auto name:{L"chrome.exe",L"rg.exe",L"powershell.exe",L"python.exe"})
        assert(memoryGroup(name,true)==SeriesCount);
    memory={24*MiB,32*GiB};
    assert(memoryAxis()==100*MiB && memoryValue(false)==L"24.0 / 100 MB");
    memory.bytes=101*MiB;
    assert(memoryAxis()==200*MiB);
    memoryScope=MemoryScope::AI;
    assert(memoryAxis()==4*GiB && memoryValue(false)==L"101.0 MB / 4 GB");
    memory.bytes=5*GiB;
    assert(memoryAxis()==8*GiB && memoryValue(false)==L"5.0 / 8 GB");
    memoryPercent=true;
    assert(memoryAxis()==32*GiB && memoryValue(false)==L"15.63%");
    memoryPercent=false;
    memoryScope=MemoryScope::PC;
    assert(memoryAxis()==memory.total);
    memoryScope=MemoryScope::Widget;
    for(auto scope:{MemoryScope::Widget,MemoryScope::AI,MemoryScope::PC}) {
        MemorySample point;
        auto actual=measureMemory(scope,&point);
        assert(actual.total && actual.bytes && actual.bytes<=actual.total);
        if(scope==MemoryScope::AI) {
            auto sum=point.bytes[WidgetRam];
            for(int i=CodexRam;i<SeriesCount;i++) sum+=point.bytes[i];
            assert(sum==actual.bytes);
        }
        printf("Memory scope %d valid (approximate=%d)\n",int(scope),int(actual.approximate));
    }
    memoryScope=MemoryScope::Off;
    assert(!helpers.started && helpers.processes.empty() && !measureMemory(memoryScope).bytes);
    testCodexStatuses();
    win=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,
        0,0,100,100,nullptr,nullptr,nullptr,nullptr);
    assert(win && !clickThrough());
    testMonitorRestore();
    acceptRelease(L"v3.0.0&url");
    assert(availableRelease.empty());
    acceptRelease(L"v3.0.0");
    auto releaseMenu=widgetMenu();
    assert(GetMenuState(releaseMenu,ReleasePage,MF_BYCOMMAND)!=UINT(-1) && activeNotice==Notice::None);
    DestroyMenu(releaseMenu);
    acceptRegistration(std::string("\1\2",2));
    assert(alertsConnected && helperError==2);
    auto failedMenu=widgetMenu();
    wchar_t label[80]{};
    GetMenuStringW(failedMenu,Settings,label,80,MF_BYCOMMAND);
    assert(wstring(label).find(L"업데이트 실패")!=wstring::npos);
    DestroyMenu(failedMenu);
    acceptRegistration(std::string("\0\2",2));
    assert(!alertsConnected && helperError==2);
    acceptRegistration(std::string("\0",1));
    assert(!alertsConnected && !helperError);
    printf("Relay update failure, registration independence and recovery passed\n");
    availableRelease.clear();
    for(int i=0;i<6;++i) {
        CodexStatus item;
        item.session=to_wstring(i);
        item.event=L"done";
        item.unread=true;
        item.stamp=116444736000000000ULL+1700000000ULL*10000000;
        codexStatuses.push_back(item);
    }
    assert(taskAt(0)->clockText()==localTime(1700000000));
    syncTaskList(true);
    assert(taskList==TaskList::Preview && taskExtraHeight()==4*entryHeight);
    clickTasks(width-58,height-footer+16);
    assert(taskPage==1 && taskList==TaskList::Open);
    proc(win,WM_TIMER,FoldTasks,0);
    assert(taskList==TaskList::Open && entryAt(height-footer+43)->session==L"4");
    assert(!entryAt(height-footer+43+2*entryHeight));
    syncTaskList(true);
    assert(!taskPage && taskList==TaskList::Open);
    clickTasks(width-25,height-footer+43);
    assert(unreadCount()==5 && featuredTask()->session==L"1");
    proc(win,WM_KEYDOWN,VK_ESCAPE,0);
    assert(taskList==TaskList::Closed && taskExtraHeight()==6);
    codexStatuses.resize(2);
    for(auto& item:codexStatuses) item.unread=true;
    assert(taskExtraHeight()==3);
    codexStatuses.front().unread=false;
    syncTaskList(false);
    assert(footer==controlHeight+taskHeight && onTaskRow(height-footer+12));
    assert(hint(width-54,height-footer+12)==taskHint());
    codexStatuses.back().unread=false;
    syncTaskList(false);
    assert(!featuredTask() && footer==controlHeight && !onTaskRow(height-footer+12));
    codexStatuses.clear();
    syncTaskList(false);
    assert(currentSignal()==Signal::None);
    reportRegistration(true,false);
    assert(currentSignal()==Signal::Connected);
    assert(widgetPulse==untilRead && trayPulse==untilRead);
    assert(!pulseFrame(0,0).next);
    for(int seconds:{5,10,30}) {
        auto end=ULONGLONG(seconds)*1000;
        assert(pulseFrame(seconds,end-1).next==1);
        assert(!pulseFrame(seconds,end).next && !pulseFrame(seconds,end+1).level);
    }
    assert(pulseFrame(untilRead,0).level==fullIntensity && !pulseFrame(untilRead,500).level);
    assert(pulseFrame(untilRead,6000).level==8 && pulseFrame(untilRead,7000).level==0);
    assert(pulseFrame(untilRead,86400000).next);
    reportRegistration(true,true);
    assert(pulseTimerArmed);
    connectedAt=GetTickCount64()-5100;
    refreshPulse();
    assert(!pulseTimerArmed && currentSignal()==Signal::Connected);
    codexStatuses.push_back({L"example",L"turn",L"Demo",L"done",1,true,L"123456789abc",GetTickCount64()-9000});
    widgetPulse=5;trayPulse=untilRead;
    refreshPulse();
    assert(!widgetLevel && trayLevel && pulseTimerArmed);
    widgetPulse=untilRead;trayPulse=0;
    refreshPulse();
    assert(widgetLevel && !trayLevel && pulseTimerArmed);
    schedule.hidden=true;refreshPulse();
    assert(!pulseTimerArmed);
    schedule.hidden=false;schedule.locked=true;refreshPulse();
    assert(!pulseTimerArmed);
    schedule.locked=false;refreshPulse();
    assert(pulseTimerArmed);
    assert(readFocusedTab(L"Codex-123456789abc"));
    refreshPulse();
    assert(!pulseTimerArmed && !trayLevel && !widgetLevel);
    codexStatuses.clear();
    trayPulse=untilRead;
    reportRegistration(false,false);
    assert(alertWave().size()==17684 && !memcmp(alertWave().data(),"RIFF",4));
    auto original=GetWindowLongPtrW(win,GWL_EXSTYLE);
    for(bool enabled:{false,true}) {
        auto menu=widgetMenu();
        assert(GetMenuItemID(menu,0)==Settings);
        assert(GetMenuItemID(menu,1)==TogglePassThrough);
        auto state=GetMenuState(menu,TogglePassThrough,MF_BYCOMMAND);
        assert(state!=UINT(-1) && bool(state&MF_CHECKED)==enabled);
        assert(GetMenuItemCount(menu)==11);
        assert(GetMenuState(menu,2,MF_BYPOSITION)&MF_SEPARATOR);
        assert(GetMenuItemID(menu,3)==Refresh);
        assert(GetMenuItemID(menu,4)==ConnectAi);
        assert(GetSubMenu(menu,5));
        assert(GetMenuItemID(menu,6)==MemoryView);
        assert(GetMenuItemID(menu,7)==UsageView);
        assert(GetMenuItemID(menu,8)==ToggleResets);
        assert(bool(GetMenuState(menu,ToggleResets,MF_BYCOMMAND)&MF_CHECKED)==resetsEnabled);
        assert(GetMenuItemID(menu,9)==(schedule.hidden?ShowWidget:Hide));
        assert(GetMenuItemID(menu,10)==Exit);
        DestroyMenu(menu);
        proc(win,WM_COMMAND,TogglePassThrough,0);
        assert(clickThrough()!=enabled);
        assert(compactMini==!enabled && view==(enabled?Full:Mini));
        schedule.hidden=!schedule.hidden;
    }
    assert(GetWindowLongPtrW(win,GWL_EXSTYLE)==original);
    DestroyWindow(win);
    for(int size:{16,20,24,28,32,40,48,64,96,128,256}) {
        ICONINFO info{};
        assert(GetIconInfo(meterIcon(GetModuleHandleW(nullptr),size),&info));
        BITMAP bitmap{};
        assert(GetObjectW(info.hbmColor,sizeof(bitmap),&bitmap));
        assert(bitmap.bmWidth==size && bitmap.bmHeight==size);
        DeleteObject(info.hbmColor);
        DeleteObject(info.hbmMask);
        HICON marked=markedIcon(meterIcon(GetModuleHandleW(nullptr),size),signalColor(Signal::Connected));
        assert(marked && GetIconInfo(marked,&info));
        auto memory=CreateCompatibleDC(nullptr);
        auto old=SelectObject(memory,info.hbmColor);
        int center=size-size/5-max(1,size/16);
        assert(GetPixel(memory,center,center)==signalColor(Signal::Connected));
        SelectObject(memory,old);DeleteDC(memory);
        DeleteObject(info.hbmColor);DeleteObject(info.hbmMask);
        DestroyIcon(marked);
    }
    win=CreateWindowW(L"STATIC",L"",0,0,0,2,2,HWND_MESSAGE,nullptr,nullptr,nullptr);
    assert(win);
    wchar_t dir[MAX_PATH],path[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,dir) && GetTempFileNameW(dir,L"amw",0,path));
    testUsageHistory(wstring(path)+L".tsv");
    config=path;
    loadConfig();
    assert(!startPassThrough);
    for(int i=1;i<=80;i++) dialog.bytes+="transparency="+std::to_string(i)+"\r\n";
    dialog.bytes+="transparen";
    applySettingsBatch();
    assert(transparency==80 && dialog.bytes=="transparen");
    dialog.bytes+="cy=79\ntransparency=80\n";
    applySettingsBatch();
    assert(transparency==80 && dialog.bytes.empty());
    sources[5].periods[L"한도:1"]=L"일간";
    sources[5].periods[L"한도:2"]=L"09:00";
    dialog.process=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(dialog.process && !settingsQueued);
    dialog.bytes="transparency=45\n";
    proc(win,SettingsReady,0,0);
    proc(win,SettingsReady,0,0);
    assert(settingsQueued && transparency==80);
    proc(win,WM_TIMER,ReadSettings,0);
    assert(!settingsQueued && transparency==45 && dialog.process);
    dialog.close();
    settingsChanged(L"widgetPulse=10");
    settingsChanged(L"memory=ai");
    settingsChanged(L"memoryLevels=10,20,30,1,3,5,50,75,100");
    settingsChanged(L"memoryDelay=30");
    settingsChanged(L"memoryUnit=percent");
    assert(memoryHeight()==20 && onMemoryRow(memoryTop()+10) && !onTaskRow(memoryTop()+10));
    {
        int original=width;
        for(int w:{316,260,240}) {
            width=w;
            auto region=widgetRegion();
            for(int y:{memoryTop()-1,memoryTop()+1,memoryTop()+3}) {
                assert(PtInRegion(region,0,px(y)));
                assert(PtInRegion(region,px(w)-1,px(y)));
            }
            DeleteObject(region);
            assert(onMemoryIcon(memoryChipCenter(),memoryTop()+10));
            assert(!onMemoryIcon(memoryInset()+23,memoryTop()+10));
        }
        width=original;
    }
    memory={8*GiB,32*GiB};
    assert(memoryValue(false)==L"25%" && hint(memoryChipCenter(),memoryTop()+10).find(L"8.0 GB / 32.0 GB")!=wstring::npos);
    assert(hint(width/2,memoryTop()+10).empty());
    assert(hint(memoryChipCenter(),memoryTop()+10).find(L"AI 프로그램 전체")!=wstring::npos);
    assert(onSlider(21,bodyHeight()-21) && !onSlider(21,height-10));
    applyRegion(); // Legacy fallback for systems where per-pixel composition fails.
    auto shape=CreateRectRgn(0,0,0,0);
    assert(GetWindowRgn(win,shape)!=ERROR);
    assert(PtInRegion(shape,px(width/2),px(height-2)));
    assert(PtInRegion(shape,0,px(memoryTop()+1)));
    assert(PtInRegion(shape,px(width)-1,px(memoryTop()+1)));
    assert(!PtInRegion(shape,0,px(height-1)));
    DeleteObject(shape);
    settingsChanged(L"trayPulse=30");
    assert(!readPulseOption(L"trayPulse=15") && !readPulseOption(L"widgetPulse=5x"));
    settingsChanged(L"sound=on");
    assert(proc(win,SoundChanged,0,0));
    settingsChanged(L"transparency=80");
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    assert(pendingSave);
    assert(GetFileAttributesExW(path,GetFileExInfoStandard,&attr));
    assert(!attr.nFileSizeLow);
    for(int i=0;i<400;i++) sources[1].collapsed.insert(wstring(75,L'한')+to_wstring(i));
    auto expected=sources[1].collapsed;
    single=true;view=Simple; used=true;
    dialog.bytes="theme=light\ntheme=dark\n";
    applySettingsBatch();
    proc(win,WM_SETTINGCHANGE,0,0);
    assert(!light && theme==Theme::Dark);
    settingsChanged(L"theme=light");
    assert(light);
    settingsChanged(L"pass=on");
    settingsChanged(L"pass=on");
    assert(view==Mini && compactMini);
    assert(!pendingSave);
    // Simulate a fresh window before restoring the saved view and mode.
    assert(applyPassThrough(false));
    view=beforePass=Full;
    layout();
    loadConfig();
    assert(startPassThrough && view==Simple);
    assert(applyPassThrough(startPassThrough));
    layout(true);
    assert(clickThrough() && compactMini && view==Mini);
    proc(win,WM_TIMER,SaveConfig,0);
    settingsChanged(L"pass=off");
    settingsChanged(L"pass=off");
    assert(view==Simple && !compactMini);
    applyTheme(Theme::Dark);
    assert(!pendingSave && GetFileAttributesExW(path,GetFileExInfoStandard,&attr) && attr.nFileSizeLow>65536);
    sources[5].periods.clear();
    sources[1].collapsed.clear();single=false;view=Full;used=false;transparency=0;
    codexOptions&=~AlertSound;
    widgetPulse=trayPulse=untilRead;
    memoryScope=MemoryScope::Off;memoryPercent=false;
    memoryLevels=defaultLevels;
    memoryDelay=0;
    loadConfig();
    assert(memoryDelay==30);
    settingsChanged(L"memoryDelay=0");
    assert(memoryScope==MemoryScope::AI && memoryPercent);
    assert(formatLevels(memoryLevels)==L"10,20,30,1,3,5,50,75,100");
    memoryLevels=defaultLevels;
    settingsChanged(L"memory=off");
    settingsChanged(L"memoryUnit=size");
    assert(!startPassThrough);
    assert(widgetPulse==10 && trayPulse==30);
    assert(codexOptions&AlertSound);
    settingsChanged(L"sound=off");
    assert(!proc(win,SoundChanged,0,0));
    assert(sources[5].periods.at(L"한도:1")==L"일간" && sources[5].periods.at(L"한도:2")==L"09:00");
    assert(light && single && sources[1].collapsed==expected && view==Simple && used && transparency==80);
    proc(win,WM_THEMECHANGED,0,0);
    assert(theme==Theme::Light && light);
    settingsChanged(L"theme=system");
    flushSave();
    applyTheme(Theme::Dark);
    loadConfig();
    assert(theme==Theme::System && light==systemLight());
    light=!systemLight();
    proc(win,WM_SETTINGCHANGE,0,0);
    assert(light==systemLight());
    applyTheme(Theme::Dark);
    sources[1].collapsed.clear();
    assert(writeConfig() && writeConfig());
    auto external=_wfopen(path,L"ab");
    assert(external && fputc(0xff,external)!=EOF && !fclose(external));
    assert(!writeConfig() && !configReadable);
    std::optional<std::string> check;
    assert(readBytes(config,check) && check && check->back()==char(0xff));
    auto corrupt=_wfopen(path,L"wb");
    assert(corrupt);
    const char bad[]="10\r\n30\r\nCodex\r\nsingle\r\ntransparency=26\r\n\xff";
    assert(fwrite(bad,1,sizeof(bad)-1,corrupt)==sizeof(bad)-1 && !fclose(corrupt));
    single=false;
    loadConfig();
    assert(!configReadable && single && sources[0].selected && transparency==26 && !writeConfig());
    assert(GetFileAttributesExW(path,GetFileExInfoStandard,&attr) && attr.nFileSizeLow==sizeof(bad)-1);
    assert(DeleteFileW(path));
    config.clear();
    configReadable=false;
    assert(!writeConfig());
    configReadable=true;
    testing=true;
    testFileNotifications(path);
    sample();
    auto now=time(nullptr);
    plans[0].lastActivity=plans[1].lastActivity=now;
    plans[0].interval(3);plans[1].interval(5);
    assert(upcoming(now)==0);
    width=260;viewHeight=188;height=header+viewHeight+footer;view=Mini;
    for(auto mode:{Full,Mini,Simple}) {
        view=mode; width=mode==Full?316:mode==Mini?260:240;
        for(int level:{0,26,80}) {
            transparency=level;
            assert(hint(21+sliderLength()*level/80,height-21)==L"위젯 투명도 "+to_wstring(level)+L"%");
        }
        assert(hint(sliderLength()+30,height-21).empty());
    }
    view=Mini;width=260;transparency=0;
    auto info=hint(170,height-20);
    assert(info.find(L"3분마다 갱신")!=wstring::npos && info.find(L"5분마다 갱신")!=wstring::npos);
    assert(info==hint(170,height-15));
    sources[0].rows[0].snapshot=true;
    makeFonts();
    auto dc=GetDC(nullptr);
    buffer.init(dc);
    for(int scale:{96,120,144,192}) for(int span:{20,26}) {
        dpi=scale;
        paintCountBadge(0,0,span,RGB(255,255,255),RGB(0,0,0));
        int w=px(span),h=px(20);
        assert(GetPixel(buffer.dc,0,0)==RGB(0,0,0));
        assert(GetPixel(buffer.dc,w/2,h/2)==RGB(255,255,255));
        bool blended=false;
        for(int i=0;i<w;i++) {
            auto value=GetPixel(buffer.dc,i,0);
            assert(value==GetPixel(buffer.dc,w-1-i,h-1));
            if(GetRValue(value)>0 && GetRValue(value)<255) blended=true;
        }
        assert(blended);
    }
    dpi=96;
    for(bool isLight:{false,true}) {
        bool previous=light;
        light=isLight;
        auto accent=signalColor(Signal::Waiting);
        paintStack(0,3,colors().card,accent);
        int center=width/2;
        auto middle=GetPixel(buffer.dc,center,29);
        auto rear=GetPixel(buffer.dc,center,32);
        assert(middle!=rear && middle!=colors().background);
        assert(GetPixel(buffer.dc,width-9,17)==middle);
        assert(GetPixel(buffer.dc,width-6,17)==rear);
        assert(GetPixel(buffer.dc,12,29)==colors().background);
        assert(GetPixel(buffer.dc,10,0)==colors().background);
        paintStack(0,3,accent,accent);
        assert(GetPixel(buffer.dc,center,14)==accent);
        assert(GetPixel(buffer.dc,center,29)==middle && GetPixel(buffer.dc,center,32)==rear);
        light=previous;
    }
    paintAll();
    assert(hint(35,header+20).find(L"세션 기록")!=wstring::npos);
    assert(hint(42,header+121)!=hint(170,header+121));
    assert(lines.size()==5 && lines[1].y==lines[2].y);
    assert(hint(224,header+100)==L"Gemini Models 접기");
    auto owner=win;
    win=CreateWindowExW(WS_EX_LAYERED,L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,nullptr,nullptr);
    assert(win);
    single=true;browsing=1;
    setPassThrough(true);
    paintAll();
    assert(compactMini && !aiArrows() && header==0 && height==cardSize(sources[0])+14);
    assert(!memoryHeight() && pointerInterval);
    assert(distanceToCard(-18,-24)==30 && distanceToCard(width+18,height+24)==30);
    assert(distanceToCard(width/2,-48)==48 && distanceToCard(width,height)==0);
    setOpacity(40);
    setPointerDistance(24);
    assert(widgetOpacity()==84 && transparency==40);
    setPointerDistance(0);
    setOpacity(80);
    assert(widgetOpacity()==15 && transparency==80);
    setPointerDistance(500);
    assert(widgetOpacity()==51);
    setPointerDistance(0);
    schedule.locked=true;
    syncPointer();
    assert(!pointerInterval && widgetOpacity()==51);
    schedule.locked=false;
    syncPointer();
    assert(pointerInterval);
    setOpacity(0);
    {
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_WIN95_CLASSES};
        assert(InitCommonControlsEx(&init));
        memoryScope=MemoryScope::Widget;
        memory={24*MiB,32*GiB};
        layout();
        auto priorLight=light;
        for(bool bright:{false,true}) {
            light=bright;
            int level=0;
            for(int amount:{24,50,101,200}) {
                memory.bytes=amount*MiB;
                paintAll();
                assert(GetPixel(buffer.dc,px(memoryInset()+28),px(memoryTop()+10))==memoryTone(level++));
            }
        }
        light=priorLight;
        memory.bytes=24*MiB;
        trackChipAt(memoryChipCenter(),memoryTop()+10,100);
        assert(!chipTip && chipEntered==100);
        trackChipAt(memoryChipCenter(),memoryTop()+10,399);
        assert(!chipTip);
        trackChipAt(memoryChipCenter(),memoryTop()+10,400);
        assert(chipTip && IsWindowVisible(chipTip) && clickThrough());
        wchar_t title[180]{};
        GetWindowTextW(chipTip,title,180);
        assert(wstring(title).find(L"AI Meter Widget")!=wstring::npos && wstring(title).find(L"24.0 MB")!=wstring::npos);
        assert(wstring(title).find(L"100.0 MB")!=wstring::npos);
        trackChipAt(width/2,memoryTop()+10,700);
        assert(!chipTip && !chipEntered);
        memoryScope=MemoryScope::Off;
        layout();
        paintAll();
    }
    {
        const int idleHeight=height;
        wstring tab=L"u0123456789abcdef0123456789abcdef";
        codexStatuses={{L"a",L"",L"Demo",L"done",3,true,tab,0},
                       {L"b",L"",L"Demo",L"input",2,true,tab,0},
                       {L"c",L"",L"Demo",L"done",1,true,L"abc123def456",0}};
        syncTaskList(true);
        proc(win,WM_TIMER,PulseTimer,0);
        assert(unreadCount()==3 && height==idleHeight+taskHeight+6);
        tray.hWnd=win;
        COPYDATASTRUCT focus{0x41494D32,DWORD(tab.size()*sizeof(wchar_t)),tab.data()};
        schedule.locked=true;
        proc(win,WM_COPYDATA,0,LPARAM(&focus));
        assert(unreadCount()==3);
        schedule.locked=false;
        proc(win,WM_COPYDATA,0,LPARAM(&focus));
        assert(unreadCount()==1 && featuredTask()->session==L"c" && height==idleHeight+taskHeight);
        assert(readFocusedTab(L"Codex-abc123def456"));
        updateCodexAlerts(nullptr);
        assert(!unreadCount() && compactMini && height==idleHeight);
        tray.hWnd=nullptr;
        codexStatuses.clear();
        paintAll();
    }
    assert(GetPixel(buffer.dc,px(3),px(20))==colors().card);
    assert(GetPixel(buffer.dc,px(width/2),px(2))==colors().card);
    // A completed query must leave the compact header between the name and percentage blank.
    assert(sources[0].queried && !queryState(0,now) && !plans[0].idle(now));
    for(int y=px(13);y<px(32);++y)
        for(int x=px(133);x<px(179);++x) assert(GetPixel(buffer.dc,x,y)==colors().card);
    assert(lines.size()==1 && lines[0].row==&sources[0].rows[0] && hits.empty());
    assert(lines[0].countdown.find(L"6일")!=wstring::npos);
    auto barPixel=[](int x){return GetPixel(buffer.dc,px(x),px(lines[0].y+20));};
    assert(barPixel(215)==colors().accent && barPixel(228)==colors().rail);
    weight=1;
    paintValue(lines[0]);
    assert(barPixel(35)==colors().accent && barPixel(45)==colors().rail && barPixel(215)==colors().rail);
    weight=0;
    single=false;
    assert(followActivity(1));
    updateContent();
    paintAll();
    assert(shown(1) && !shown(0) && lines.size()==4 && hits.empty());
    assert(lines[0].y+27==lines[1].y && lines[0].countdown.find(L"시간")!=wstring::npos);
    assert(lines[1].countdown.find(L"5시간")!=wstring::npos && lines[2].countdown==L"—");
    assert(lines.back().y+24<=viewHeight);
    assert(followActivity(0));
    setPointerDistance(0);
    setPassThrough(false);
    assert(!pointerInterval && widgetOpacity()==255);
    assert(!compactMini && header==24 && footer==controlHeight && shown(0) && shown(1));
    DestroyWindow(win);
    win=owner;
    viewHeight=188;height=header+viewHeight+footer;
    int all=cardSize(sources[1]);
    sources[1].toggleGroup(L"Gemini Models");
    paintAll();
    assert(lines.size()==3 && hint(224,header+100)==L"Gemini Models 펼치기");
    assert(GetPixel(buffer.dc,px(3),px(header+20))==colors().background);
    assert(lines.back().row->group==L"Claude and GPT models");
    assert(cardSize(sources[1])==all-19);
    sources[1].toggleGroup(L"Claude and GPT models");
    paintAll();
    assert(lines.size()==1 && cardSize(sources[1])==all-38);
    sources[1].toggleGroup(L"Gemini Models");
    view=Full;width=316;paintAll();
    assert(lines.size()==3 && lines.back().row->group==L"Gemini Models");
    view=Simple;width=240;paintAll();
    assert(hits[1].bounds.right-hits[1].bounds.left==80);
    assert(ringLimit==1 && hits.size()==4 && rings()[0].provider==0);
    assert(hint(73,header+47).find(L"3분마다 조회")!=wstring::npos);
    sources[0].dataTime=now-86400;
    paintAll();
    auto origin=hint(73,header+47);
    assert(origin.find(L"세션 기록")!=wstring::npos && origin.find(localTime(now-86400,true))!=wstring::npos);
    assert(hint(73,header+64).find(L"한 종류")!=wstring::npos);
    sources[0].rows.push_back({L"",L"일간",L"",95});
    paintAll();
    auto mixed=hint(73,header+64);
    assert(mixed.find(L"한 종류")==wstring::npos && mixed.find(L"일간")!=wstring::npos && mixed.find(L"주간")!=wstring::npos);
    sources[0].rows.push_back({L"",L"5시간",L"",99});
    sources[0].rows.push_back({L"",L"일간",L"",25});
    sources[0].rows[1].left=25;
    paintAll();
    mouseMove(73,header+64);
    for(auto target:{L"5시간",L"주간",L"일간"}) {
        assert(tipText.find(wstring(target)+L" 기준으로 전환")!=wstring::npos);
        click(73,header+64,false);
        paintAll();
        assert(sources[0].periods.at(L"")==target);
    }
    sources[0].rows.resize(1);
    sources[0].periods.clear();
    paintAll();
    mouseMove(73,header+47);
    assert(tipText.find(L"Codex")!=wstring::npos);
    shiftRings(1);paintAll();
    assert(tipText.find(L"Antigravity")!=wstring::npos);
    shiftRings(-1);paintAll();
    proc(win,WM_MOUSELEAVE,0,0);
    assert(tipText.empty());
    assert(hint(167,header+47).find(L"5분마다 조회")!=wstring::npos);
    assert(hint(167,header+64).find(L"5분마다 조회")!=wstring::npos);
    assert(hint(167,header+47).find(L"주간 잔여율 0.44%")!=wstring::npos);
    testing=true;
    assert(hint(119,20)==L"사용률로 전환");
    click(119,20,false);paintAll();
    assert(used && hint(167,header+47).find(L"주간 사용률 99.56%")!=wstring::npos);
    assert(hint(119,20)==L"잔여율로 전환");
    click(73,header+64,false);
    assert(sources[0].periods.empty());
    assert(hint(167,header+64).find(L"5시간 기준으로 전환")!=wstring::npos);
    click(167,header+64,false);paintAll();
    assert(sources[1].periods.at(L"Gemini Models")==L"5시간");
    assert(hint(167,header+64).find(L"주간 기준으로 전환")!=wstring::npos);
    click(167,header+64,false);paintAll();
    assert(sources[1].periods.at(L"Gemini Models")==L"주간");
    shiftRings(1);paintAll();
    assert(firstRing==1 && hint(167,header+47).find(L"Claude and GPT")!=wstring::npos);
    scroll=53;wheelDelta=30;
    assert(!followActivities({1,0}) && firstRing==1 && scroll==53 && wheelDelta==30);
    assert(followActivity(1) && !followActivity(1) && firstRing==0 && !scroll && !wheelDelta);
    assert(rings()[0].provider==1 && rings()[2].provider==0);
    view=Mini;width=260;paintAll();
    assert(hint(119,20)==L"잔여율로 전환");
    assert(hint(35,header+20).find(L"agy CLI")!=wstring::npos);
    promote(0);paintAll();
    assert(hint(35,header+20).find(L"세션 기록")!=wstring::npos);
    assert(upcoming(now)==0);
    single=true;browsing=1;current=0;
    assert(!trackBusy() && upcoming(now)==1 && displayedQuery()==sources[1].queried);
    current=1;
    assert(trackBusy());
    single=false;browsing=noSource;current=-1;
    assert(displayedQuery()==lastQuery);
    plans[0].lastActivity=now-1800;
    assert(upcoming(now)==1);
    plans[1].lastActivity=now-1800;
    assert(upcoming(now)==-1);
    // Browsing must never change activity order, even on wrap-around.
    for(auto mode:{Full,Mini,Simple}) {
        view=mode;layout();
        assert(hint(width-66,20)==L"AI 한 개씩 보기");
        click(width-66,20,false);
        assert(single && shown(0) && !shown(1) && rings().size()==1);
        int firstHeight=height;
        assert(displayedQuery()==sources[0].queried && refreshHint(now).find(L"Antigravity")==wstring::npos);
        assert(aiArrows() && !arrow(25) && !arrow(width-25));
        assert(hint(12,12).empty());
        assert(hint(metricStart+12,12)==L"잔여율로 전환");
        assert(hint(width-66,header-1)==L"전체 AI 보기");
        assert(hint(width-18,4)==L"메뉴");
        assert(hint(width-9,header+viewHeight/2)==L"다음 AI · Antigravity");
        assert(!onTaskRow(height-footer+12) && !onTaskRow(height-21));
        assert(hint(width-54,height-21)==refreshHint(time(nullptr)));
        click(width-54,height-21,false);
        assert(shown(0));
        click(width-9,header+viewHeight/2,false);
        assert(shown(1) && order[0]==0 && rings().size()==2);
        if(mode!=Simple) assert(height>firstHeight);
        assert(hint(9,header+viewHeight/2)==L"이전 AI · Codex");
        click(9,header+viewHeight/2,false);
        assert(shown(0));
        proc(win,WM_KEYDOWN,VK_LEFT,0);
        assert(shown(1));
        assert(followActivity(0) && shown(0) && browsing==noSource);
        assert(followActivity(1) && shown(1) && order[0]==1);
        assert(followActivity(0) && shown(0));
        sources[1].selected=false;
        assert(adjacent(1)==noSource && !aiArrows());
        sources[0].selected=false;
        assert(visibleSource()==noSource && rings().empty());
        sources[0].selected=sources[1].selected=true;
        click(width-66,20,false);
        assert(!single && shown(0) && shown(1));
    }
    view=Mini;layout();
    // A second click on the old arrow must not start a slider drag.
    sample();single=true;view=Full;layout();
    browse(1);
    int oldY=header+(viewHeight+7)/2;
    assert(oldY<header+viewHeight);
    click(16,oldY,false);
    assert(shown(0) && onSlider(16,oldY));
    click(16,oldY,true);
    assert(!sliding);
    single=false;view=Mini;layout();
    // F5, button and menu must all respect one post-batch deadline.
    refreshReady=10000;
    assert(waitSeconds(5000)==5 && waitSeconds(5999)==5 && waitSeconds(6000)==4);
    assert(waitSeconds(9999)==1 && !waitSeconds(10000));
    refreshReady=0;
    current=0;
    assert(!canRefresh() && hint(width-27,height-21)==L"조회 중…");
    single=true;pending=2;
    for(int i:{0,1}) {
        plans[i].lastActivity=time(nullptr);
        plans[i].next=time(nullptr)-120;
        browsing=i;
        auto expected=i?L"조회 대기 중":L"조회 중";
        for(auto mode:{Full,Mini,Simple}) {
            view=mode;layout();buffer.init(dc);paintAll();
            auto text=mode==Simple?hint(i?73:120,header+47):hint(35,header+20);
            assert(text.find(expected)!=wstring::npos && text.find(L"다음 조회")==wstring::npos);
            assert(refreshHint(time(nullptr)).find(expected)!=wstring::npos);
        }
    }
    current=-1;pending=0;single=false;browsing=noSource;
    testPendingQueries();
    testAlertsDuringQuery();
    testConnectivity();
    testing=false;
    for(auto& source:sources) source.selected=false;
    assert(!canRefresh() && refreshStatus().empty());
    auto emptyMenu=widgetMenu();
    assert(GetMenuState(emptyMenu,Refresh,MF_BYCOMMAND)&MF_GRAYED);
    DestroyMenu(emptyMenu);
    const bool savedMetric=used;
    assert(hint(metricStart+12,12).empty());
    click(metricStart+12,12,false);
    proc(win,WM_KEYDOWN,VK_SPACE,0);
    settingsChanged(used?L"remaining":L"used");
    assert(used==savedMetric);
    const auto priorManual=manualUntil;
    click(width-27,height-21,false);
    proc(win,WM_KEYDOWN,VK_F5,0);
    proc(win,WM_COMMAND,Refresh,0);
    assert(!pending && manualUntil==priorManual);
    sources[3].selected=true;
    assert(!hint(metricStart+12,12).empty() && used==savedMetric);
    plans[3].lastActivity=time(nullptr);
    plans[3].finish(time(nullptr),true);
    helper=L"";
    queryFinished();
    nextSource();
    assert(!canRefresh() && refreshStatus()==L"5초 후 새로고침 가능");
    const auto deadline=refreshReady;
    click(width-27,height-21,false);
    proc(win,WM_KEYDOWN,VK_F5,0);
    proc(win,WM_COMMAND,Refresh,0);
    assert(refreshReady==deadline && sources[3].error.empty());
    plans[3].next=0;
    beginPoll(false);
    assert(!sources[3].error.empty() && !canRefresh());
    refreshReady=0;
    assert(canRefresh() && refreshStatus()==L"새로 고침");
    for(bool hidden:{true,false}) {
        schedule.hidden=hidden;
        auto menu=widgetMenu();
        assert(bool(GetMenuState(menu,Refresh,MF_BYCOMMAND)&MF_GRAYED)==hidden);
        DestroyMenu(menu);
    }
    proc(win,WM_KEYDOWN,VK_F5,1L<<30);
    assert(canRefresh());
    proc(win,WM_KEYDOWN,VK_F5,0);
    assert(!canRefresh());
    for(bool fresh:{false,true}) {
        plans[3]={};
        plans[3].lastActivity=time(nullptr)-idleSeconds-1;
        refreshReady=GetTickCount64();
        auto priorDeadline=refreshReady;
        manualUntil=GetTickCount64()+(fresh?60000:0);
        pending=1u<<3;
        schedule.suspended=true;
        nextSource();
        assert(pending && !plans[3].lastAttempt);
        schedule.suspended=false;
        nextSource();
        assert(!pending && !manualUntil && (plans[3].lastAttempt!=0)==fresh);
        assert(fresh?refreshReady>priorDeadline:refreshReady==priorDeadline);
    }
    watches[3].stop();
    testing=true;
    for(auto& source:sources) source.selected=false;
    auto& custom=sources[5];
    custom.selected=true;
    custom.rows.clear();
    for(int j=0;j<300;j++) {
        auto group=to_wstring(j);
        custom.rows.push_back({group,L"5시간",L"",50});
        custom.rows.push_back({group,L"주간",L"",60});
    }
    single=true;browsing=noSource;view=Simple;firstRing=0;
    layout();buffer.init(dc);paintAll();
    assert(!aiArrows() && ringLimit==298);
    proc(win,WM_KEYDOWN,VK_RIGHT,0);
    assert(firstRing==1);
    proc(win,WM_KEYDOWN,VK_LEFT,0);
    assert(!firstRing);
    for(auto mode:{Full,Mini}) {
        view=mode;layout();buffer.init(dc);
        assert(maxScroll>0);
        for(int offset:{0,maxScroll/2,maxScroll}) {
            scroll=offset;paintAll();
            assert(!lines.empty() && !hits.empty());
            for(auto& h:hits) assert(h.bounds.bottom>header && h.bounds.top<header+viewHeight);
            if(scroll==maxScroll) assert(lines.back().row==&custom.rows.back());
        }
    }
    // Suspend and unlock independently. A resume while locked must stay paused.
    history.clear();
    memoryScope=MemoryScope::Widget;
    codexStatuses.clear();
    codexStatuses.push_back({L"soak",L"t",L"Demo",L"work",1,false,L"",100,100});
    auto& active=codexStatuses.front();
    active.started=active.received=GetTickCount64();
    active.priorRun=600000;
    assert(testing);
    for(UINT i=0;i<std::size(longTaskChoices);++i) {
        proc(win,WM_COMMAND,longTaskBase+i,0);
        assert(longTaskMinutes==longTaskChoices[i] && active.longRunning()==(i<2));
    }
    proc(win,WM_COMMAND,longTaskBase+1,0);
    assert(taskHint().find(L"장시간 실행")!=wstring::npos);
    auto tasks=taskMenu();
    wchar_t caption[180]{};
    assert(GetMenuStringW(tasks,0,caption,180,MF_BYPOSITION) && wstring(caption).find(L"장시간 실행")!=wstring::npos);
    DestroyMenu(tasks);
    layout();buffer.init(dc);paintAll();
    assert(taskTone(active)!=colors().text && taskTone(active)!=colors().warning);
    assert(paintedLongCount==1 && !taskTicking);
    assert(hint(24,height-footer+12).find(L"미확인 없음")!=wstring::npos);
    auto tick=GetTickCount64();
    active.priorRun=0;
    syncTaskClock();
    assert(taskTicking);
    for(int i=0;i<5;i++) codexStatuses.push_back({to_wstring(i),L"",L"Demo",L"done",4,true,L"",tick});
    layout();buffer.init(dc);paintAll();
    assert(TaskSummary().rightPanel()==TaskFilter::Running);
    assert(hint(width-35,height-footer+12).find(L"작업 중 1건")!=wstring::npos);
    clickTasks(45,height-footer+12);
    clickTasks(taskDivider()-13,height-footer+12);
    assert(taskPage==1 && taskAt(4)->session==L"4");
    clickTasks(18,height-footer+12);
    assert(!taskPage);
    clickTasks(45,height-footer+12);
    assert(taskList==TaskList::Closed);
    codexStatuses.resize(1);
    codexStatuses.push_back({L"long1",L"",L"A",L"work",2,false,L"",tick,tick,700000});
    codexStatuses.push_back({L"long2",L"",L"B",L"work",3,false,L"",tick,tick,800000});
    assert(TaskSummary().regular==&codexStatuses.front());
    assert(hint(24,height-footer+12).find(L"soak")!=wstring::npos);
    for(int i=0;i<5;i++) codexStatuses.push_back({to_wstring(i),L"",L"Demo",L"done",4,true,L"",tick});
    syncTaskClock();
    assert(taskTicking && !taskTimeVisible(TaskSummary()) && taskDelay>1000);
    codexStatuses.push_back({L"next",L"",L"B",L"work",5,false,L"",tick,tick,590000});
    syncTaskClock();
    assert(taskDelay>0 && taskDelay<=10000);
    codexStatuses.pop_back();
    syncTaskClock();
    auto filtered=taskMenu(TaskFilter::Long);
    assert(GetMenuItemCount(filtered)==2 && menuSessions[0]==L"long1" && menuSessions[1]==L"long2");
    DestroyMenu(filtered);
    for(auto mode:{Simple,Mini,Full}) {
        view=mode;layout();buffer.init(dc);paintAll();
        assert(paintedLongCount==2 && taskExtraHeight()==6);
        int y=height-footer+12;
        assert(hint(width-35,y).find(L"장기 작업 2건")!=wstring::npos);
        clickTasks(45,y);
        assert(taskList==TaskList::Open && !taskPage);
        clickTasks(taskDivider()-13,height-footer+12);
        assert(taskPage==1 && taskAt(4)->session==L"4");
        clickTasks(18,height-footer+12);
        assert(!taskPage);
        clickTasks(45,height-footer+12);
        assert(taskList==TaskList::Closed);
    }
    codexStatuses.front().priorRun=600000;
    proc(win,WM_TIMER,TaskClock,0);
    assert(!taskTicking && TaskSummary().longCount==3);
    codexStatuses.resize(1);
    codexStatuses.front().priorRun=0;
    layout();
    puts("Split task counts, long-only menu, regular task and unread paging passed");
    syncTaskClock();
    assert(taskTicking);
    for(int i=0;i<100;i++) {
        proc(win,WM_POWERBROADCAST,PBT_APMSUSPEND,0);
        assert(schedule.suspended && !taskTicking);
        proc(win,WM_WTSSESSION_CHANGE,WTS_SESSION_LOCK,0);
        proc(win,WM_POWERBROADCAST,PBT_APMRESUMEAUTOMATIC,0);
        assert(schedule.locked && !schedule.suspended && !taskTicking && history.empty());
        proc(win,WM_WTSSESSION_CHANGE,WTS_SESSION_UNLOCK,0);
        assert(!schedule.paused() && taskTicking && !history.empty());
        history.clear();
    }
    codexStatuses.clear();
    syncTaskClock();
    assert(!taskTicking);
    puts("Memory sampling and task timer resume passed");
    MemorySample graph;
    sampleUsage(MemoryScope::AI,graph);
    graph.at=GetTickCount64();
    recordMemory(graph);
    auto choose=[](int x,int y) {MemoryPanel::procedure(win,WM_LBUTTONDOWN,0,MAKELPARAM(px(x),px(y)));};
    for(int i=0;i<3;i++) {
        choose(310+51*i,110);
        assert(MemoryPanel::span==i);
        for(int j=0;j<SeriesCount;j++) {
            if(j<3) choose(50+150*j,44);
            else choose(51,365+(j-3)*30);
            assert(MemoryPanel::series==j);
            MemoryPanel::paint(buffer.dc);
            assert(GetPixel(MemoryPanel::surface.dc,px(10),px(10))==colors().background);
        }
    }
    MemoryPanel::surface.reset();
    puts("All seven memory series and three time ranges passed");
    buffer.reset();
    ReleaseDC(nullptr,dc);
    for(auto& f:fonts) {DeleteObject(f);f=nullptr;}
    DestroyWindow(win);
    puts("Widget layout and tooltip tests passed");
    testRowRefresh();
}
