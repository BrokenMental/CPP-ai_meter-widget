# AI Meter

Windows에서 Codex와 Antigravity의 남은 한도를 보여 주는 위젯이다. 기본 조회 간격은 3분이다. 조회를 위해 모델 프롬프트를 전송하지 않는다.

## 상시 실행과 리소스 사용

- 위젯은 시작할 때 다른 창의 입력 포커스를 가져오지 않는다. 위젯과 직접 실행한 CLI의 CPU 우선순위는 Windows가 허용하면 보통 이하로 낮춘다. 사용자가 직접 실행한 Codex와 agy에는 적용하지 않는다.
- Codex와 Antigravity는 한 번에 하나씩 조회한다. 메모리가 동시에 늘어나는 것을 줄이는 대신 두 번째 결과는 첫 번째 조회가 끝나야 받을 수 있다. 조회 중 새로 고침을 여러 번 눌러도 중복 실행하지 않는다.
- 트레이로 숨기면 자동 조회와 남은 시간 갱신이 멈춘다. 이미 시작된 조회는 마무리하며 대기 중인 CLI는 숨겨진 동안 시작하지 않는다. 다시 표시하면 마지막 성공 후 3분 이상 지난 항목과 아직 조회하지 못한 항목을 갱신한다.
- 상주 창은 Windows Forms를 사용하며 하나의 그리기 영역에 카드와 수치를 표시한다. 기본 보기에서는 30초마다 남은 시간을 다시 그린다.
- 설정 창을 열 때만 같은 실행 파일을 별도 프로세스로 실행해 WPF 화면을 표시한다. 표시 기준과 서비스 선택 변경은 표준 출력으로 위젯에 전달한다. 설정 창을 닫으면 해당 프로세스도 종료된다.

## 실행

Windows 64비트, .NET Framework 4.8 기준이다. 별도 SDK나 패키지 설치 없이 PowerShell에서 실행한다. 다시 빌드하기 전 실행 중인 위젯을 종료한다.

~~~powershell
.\build.ps1
.\bin\AiMeter.exe
~~~

빌드 후 별도 테스트 창에서 표시 전환, 트레이 복원과 설정 전달을 점검하려면 Windows PowerShell에서 다음 명령을 실행한다. 예제 수치를 사용하며 테스트 설정과 두 화면의 PNG를 bin에 저장한다.

~~~powershell
powershell.exe -NoProfile -STA -File .\test-widget.ps1
~~~

제목을 드래그하면 이동한다. 오른쪽 ↙️ 버튼으로 미니 보기를 열고 ↗️ 버튼으로 기본 보기로 돌아온다. 제목 더블클릭으로도 전환할 수 있다. 하단 왼쪽에는 투명도 슬라이더가 있고 오른쪽에는 자동 조회 간격, 마지막으로 조회에 성공한 시각과 새로 고침 버튼(↻)이 있다. 두 모드 모두 투명도를 0~80%로 조절할 수 있다. 서비스 이름에 마우스를 올리면 개별 데이터 시각을 볼 수 있다. 최근 조회 시각보다 한 주기 이상 오래된 데이터는 카드에도 시각이 표시된다.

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
