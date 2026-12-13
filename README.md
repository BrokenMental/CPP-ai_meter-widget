# AI Meter

Windows에서 Codex와 Antigravity의 남은 한도를 보여 주는 위젯이다. 기본 실행 파일은 C++ Win32로 만든 AiMeter.exe다. 조회를 위해 모델 프롬프트를 전송하지 않는다.

## 상시 실행과 리소스 사용

- 위젯은 시작할 때 다른 창의 입력 포커스를 가져오지 않는다. 위젯과 직접 실행한 CLI의 CPU 우선순위는 Windows가 허용하면 보통 이하로 낮춘다. 사용자가 직접 실행한 Codex와 agy에는 적용하지 않는다.
- Codex와 Antigravity는 한 번에 하나씩 조회한다. 메모리가 동시에 늘어나는 것을 줄이는 대신 두 번째 결과는 첫 번째 조회가 끝나야 받을 수 있다. 조회 중 새로 고침을 여러 번 눌러도 중복 실행하지 않는다.
- 네이티브 위젯은 AI별로 조회 시점을 계산한다. Windows의 디렉터리 변경 알림으로 Codex 세션의 rollout-*.jsonl, Antigravity CLI의 history.jsonl과 conversations 폴더의 .db 및 .db-wal 변경을 감지한다. 프로젝트 소스 폴더는 감시하지 않는다. 알림 처리에는 파일명과 변경 종류만 사용하며 Antigravity 대화 DB는 열지 않는다.
- 활동을 감지하면 해당 서비스만 약 12초 후 조회한다. 같은 AI의 연속 활동은 묶어서 직전 활동 조회 완료 후 최소 3분이 지나야 다시 조회한다. 위젯 자체 조회 중이거나 직후에 생긴 DB 변경은 무시한다. 활동 알림이 누락되거나 다른 기기에서 사용한 경우에도 최대 15분 주기로 확인한다. 초기화가 더 빠르면 조회를 앞당긴다.
- Codex 활동 조회에서는 기존 세션 기록을 먼저 확인한다. 기존 데이터보다 새롭고 3분 이내이며 한도 종류와 초기화 시각이 일치한 경우에만 ‘세션 기록’으로 표시한다. 조건을 충족하지 않으면 직접 조회한다. 첫 조회와 ↻ 또는 F5 수동 갱신은 연결한 모든 서비스에 직접 요청한다. 직접 조회 실패 시에는 기존 세션 기록 대체 동작이 적용된다.
- 활동 알림을 쓸 수 없는 서비스는 잔여율과 잔액 변화에 따라 3·6·12·15분 간격으로 조회한다. 하단은 대표 조회 간격이며 서비스 이름에 마우스를 올리면 개별 데이터 시각과 다음 조회 예정 시각이 나온다.
- 트레이 숨김, 세션 잠금, 절전 중에는 자동 조회와 남은 시간 갱신을 중지한다. 이미 시작된 조회는 마무리하며 대기 중인 조회는 복원 후 재개한다. 다시 열 때 조회 기한이 지났으면 갱신한다.
- 상주 창은 GDI로 카드를 표시한다. 기본 보기에서는 남은 시간 문구가 바뀔 때만 시간 표시를 갱신한다. 애니메이션은 기존 비트맵과 글꼴을 재사용하며 막대와 숫자 영역만 그린다.
- **AiMeter.exe와 AiMeter.Forms.exe를 같은 폴더에 둔다.** 후자는 조회 시 한 서비스씩 실행해 표시용 데이터만 전달하고 종료한다. agy.exe를 찾으면 먼저 실행하고 종료 후 JSON을 메모리에서 파이프로 도우미에 전달해 두 프로세스가 동시에 메모리를 쓰지 않게 한다. 설정 창을 열면 같은 도우미가 WPF 화면을 표시하고 닫을 때 종료한다. AiMeter.Forms.exe를 직접 실행하면 기존 Windows Forms 버전으로 동작한다. 두 버전은 설정과 단일 실행 잠금을 공유한다.

## 실행

Windows x64, .NET Framework 4.8 기준이다. 실행에는 컴파일러가 필요 없다. 소스 빌드는 프로젝트 루트 PowerShell에서 진행한다. 최초 한 번 setup-compiler.ps1을 실행하면 [LLVM-MinGW 공식 배포본](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261202)을 bin 아래에 내려받아 SHA-256 검증 후 압축을 푼다. 시스템 PATH는 변경하지 않는다. 다시 빌드하기 전 실행 중인 위젯을 종료한다. 기존 버전만 빌드하려면 build.ps1에 -FormsOnly를 지정한다.

~~~powershell
.\setup-compiler.ps1
.\build.ps1
.\bin\AiMeter.exe
~~~

빌드 시 파서와 네이티브 조회 간격·데이터 처리 테스트를 실행한다. 빌드 후 별도 테스트 창에서 표시 전환, 트레이 복원과 설정 전달을 점검하려면 Windows PowerShell에서 다음 명령을 실행한다. 첫 명령은 네이티브, 둘째는 기존 버전 테스트다. 예제 수치를 사용하며 두 화면의 PNG를 bin에 저장한다.

~~~powershell
powershell.exe -NoProfile -STA -File .\test-native.ps1
powershell.exe -NoProfile -STA -File .\test-widget.ps1
~~~

제목을 드래그하면 이동한다. 오른쪽 ↙️ 버튼으로 미니 보기를 열고 ↗️ 버튼으로 기본 보기로 돌아온다. 제목 더블클릭으로도 전환할 수 있다. 하단 왼쪽에는 투명도 슬라이더가 있고 오른쪽에는 자동 조회 간격, 마지막으로 조회에 성공한 시각과 새로 고침 버튼(↻)이 있다. 두 모드 모두 투명도를 0~80%로 조절할 수 있다. 서비스 이름에 마우스를 올리면 개별 데이터 시각을 볼 수 있다. 최근 조회 시각보다 3분 이상 오래된 데이터는 카드에도 시각이 표시된다.

네이티브 위젯에 포커스가 있을 때 M은 보기 전환, 스페이스는 잔여율 전환, 좌우 방향키는 투명도 조절이다. 카드가 화면을 넘으면 마우스 휠로 스크롤한다.

AI Meter 제목 옆의 잔여율·사용률 문구나 ⇄ 아이콘을 누르면 모든 한도의 표시 기준이 바뀌고 저장된다. 막대와 숫자는 0.42초 동안 함께 움직인다. 전환 중 다시 누르면 현재 값에서 반대로 움직인다. Windows 애니메이션이 꺼져 있으면 즉시 전환한다.

우클릭 또는 ⋯ 메뉴에는 설정, 새로 고침, 트레이로 숨기기, 종료가 있다. 설정 창에서는 표시 기준을 선택하고 AI별 연결 방식과 선택 개수를 확인한다. 트레이로 숨긴 뒤에는 알림 영역의 정보 아이콘을 누르면 다시 나타난다. 위치·연결 목록·보기 모드·표시 기준·투명도는 %LOCALAPPDATA%\AiMeter\widget.txt에 저장한다.

설정의 **Windows 시작 시 자동 실행**은 기본적으로 꺼져 있다. 켜면 현재 사용자의 로그인 시 위젯을 열도록 HKCU\Software\Microsoft\Windows\CurrentVersion\Run의 AiMeter 값에 실행 파일 경로를 등록한다. 끄면 이 등록을 해제한다. 실행 파일을 이동할 때는 이동 전에 끄고 새 위치에서 다시 켠다. 설정 화면은 빌드할 때 Settings.xaml을 실행 파일에 포함한다.

회색 배경에 비율과 잔액, 남은 시간을 밝게 표시한다. 표시 기준과 관계없이 잔여량 10% 이하에서는 막대와 비율이 빨강, 10% 초과 30% 이하에서는 주황이다. 기본 보기의 행별 시간은 한도 초기화까지 남은 시간이다. 행에 마우스를 올리면 남은 시간과 로컬 초기화 시각이 나온다. — 표시는 제공된 시각이 없다는 뜻이다. 갱신 대기 중에는 마지막 조회 값이 남는다.

## 연결

- **Codex**는 로그인한 codex.exe 또는 npm 설치본의 [App Server](https://developers.openai.com/codex/app-server/)에서 account/rateLimits/read를 요청한다. 응답이 없으면 최대 25초 후 CODEX_HOME(기본 %USERPROFILE%\.codex)의 sessions 아래 최근 8일간 날짜별 최신 파일 4개씩에서 끝 512 KiB의 token_count 한도 정보를 찾는다. 세션 기록 표시는 로컬 과거 값으로 계정 전환 후 이전 계정 자료일 수 있다. 대화 내용을 별도로 저장하거나 외부 전송하지 않는다.
- **Antigravity**는 로그인한 agy.exe의 usage --json 결과에서 각 모델 그룹의 남은 비율과 초기화 시각을 읽는다. 그룹별로 공유하는 한도다.
- **Claude Code**는 [statusLine](https://code.claude.com/docs/en/statusline) 연동이 필요하다. 기존 설정을 보존하고 필요한 경우 아래 예시를 Claude Code 설정에 병합한다. 경로가 다르면 수정한다. 이미 statusLine이 있으면 기존 스크립트에서 같은 입력을 claude-status.ps1에 전달한다. rate_limits가 제공되는 계정에서만 동작하며 파일 시각은 마지막 상태 표시줄 갱신 시각이다.

~~~json
{
  "statusLine": {
    "type": "command",
    "command": "powershell.exe -NoProfile -File C:/dev/ai_meter/claude-status.ps1"
  }
}
~~~

- **[OpenRouter](https://openrouter.ai/docs/api/api-reference/credits/get-remaining-credits)** 는 OPENROUTER_API_KEY로 총 크레딧에서 사용액을 뺀 잔액을 조회한다. **[DeepSeek](https://api-docs.deepseek.com/api/get-user-balance/)** 는 DEEPSEEK_API_KEY로 통화별 잔액을 조회한다. 환경 변수를 설정한 뒤 위젯을 다시 시작하고 원하는 연결을 켠다. 키는 해당 서비스의 조회 요청에 사용하며 설정 파일에 기록하지 않는다.
- **Custom**은 다른 도구가 %LOCALAPPDATA%\AiMeter\custom.json에 아래 형식으로 저장한 잔여율을 읽는다. reset은 선택 사항이며 ISO 8601 문자열 또는 Unix 초를 사용한다. 여러 서비스의 행을 함께 넣을 수 있다. 외부 도구의 데이터 수집은 별도로 구성한다.

~~~json
{"meters":[{"service":"Example AI","label":"주간","remaining":62.5,"reset":"2027-01-01T00:00:00Z"}]}
~~~

빌드 시 Check.cs의 예제 응답 테스트가 실행된다. 실제 CLI 조회 검증은 .\bin\Check.exe Codex Antigravity 명령을 사용한다. 결과에 (session)이 붙으면 로컬 기록을 사용했다.

[다음 작업](TODO.md)
