# 서비스별 연결 방법

[AI 터미널 작업 알림과 IDE 지원 범위](codex-status.md)

[AI Meter 사용 안내](../README.md)

- **Codex**는 로그인한 codex.exe 또는 npm 설치본의 [App Server](https://developers.openai.com/codex/app-server/)에서 account/rateLimits/read를 요청한다. 응답이 없으면 최대 25초 후 CODEX_HOME(기본 %USERPROFILE%\.codex)의 sessions 아래 최근 8일간 날짜별 최신 파일 4개씩에서 끝 512 KiB의 token_count 한도 정보를 찾는다. 변경되지 않은 기록을 다시 탐색하는 비용을 줄이기 위해 %LOCALAPPDATA%\AiMeter\session-index-v1.txt에 파일 경로·크기·생성 시각·수정 시각·메타데이터 변경 시각을 조합한 해시와 한도 기록 시각, 무결성 검사용 SHA-256을 저장한다. 검증에 실패하면 세션 파일을 다시 읽어 인덱스를 재구축한다. 이 파일을 지우면 다음 조회 시 다시 만든다. 미완성 행과 미래 시각 기록은 건너뛰고 파일별 마지막 유효 기록 중 시각이 가장 최근인 값을 사용한다. 위젯은 같은 초의 기록도 밀리초 단위로 비교한다. 세션 기록 표시는 로컬 과거 값으로 계정 전환 후 이전 계정 자료일 수 있다. 대화 내용을 별도로 저장하거나 외부 전송하지 않는다.
- **Antigravity**는 로그인한 agy.exe의 usage --json 결과에서 각 모델 그룹의 남은 비율과 초기화 시각을 읽는다. 그룹별로 공유하는 한도다.
- **Claude Code**는 [statusLine](https://code.claude.com/docs/en/statusline) 연동이 필요하다. 기존 설정을 보존하고 필요한 경우 아래 예시를 Claude Code 설정에 병합한다. ZIP에 포함된 claude-status.ps1의 실제 위치로 아래 경로를 바꾼다. 공백이 있는 경로도 사용할 수 있도록 따옴표를 유지한다. 이미 statusLine이 있으면 기존 스크립트에서 같은 입력을 claude-status.ps1에 전달한다. rate_limits가 제공되는 계정에서만 동작하며 파일 시각은 마지막 상태 표시줄 갱신 시각이다.

~~~json
{
  "statusLine": {
    "type": "command",
    "command": "powershell.exe -NoProfile -File \"C:/Tools/AI Meter Widget/claude-status.ps1\""
  }
}
~~~

- **[OpenRouter](https://openrouter.ai/docs/api/api-reference/credits/get-remaining-credits)** 는 OPENROUTER_API_KEY로 총 크레딧에서 사용액을 뺀 잔액을 조회한다. **[DeepSeek](https://api-docs.deepseek.com/api/get-user-balance/)** 는 DEEPSEEK_API_KEY로 통화별 잔액을 조회한다. 환경 변수를 설정한 뒤 위젯을 다시 시작하고 원하는 연결을 켠다. 키는 해당 서비스의 조회 요청에 사용하며 설정 파일에 기록하지 않는다.
- **[GitHub Copilot](https://docs.github.com/en/rest/billing/usage#get-billing-ai-credit-usage-report-for-a-user)** 은 개인이 직접 결제하는 계정의 이번 달 AI 크레딧 사용량을 표시한다. 환경 변수 `AIMETER_GITHUB_USER`에 GitHub 사용자 이름을, `AIMETER_GITHUB_TOKEN`에 개인 계정의 Plan 읽기 권한이 있는 세분화된 토큰을 설정하고 위젯을 다시 시작한 뒤 설정에서 켠다. GitHub가 반환한 Copilot 항목 중 단위가 ai-credits인 항목의 grossQuantity만 합산한다. Copilot 항목이 다른 단위로만 제공되면 크레딧 자료가 없다고 표시한다. 조직 결제 사용량은 제외된다. 이 값은 사용률·잔여율 전환과 관계없이 사용한 크레딧으로 표시된다.
- **Custom**은 다른 도구가 %LOCALAPPDATA%\AiMeter\custom.json에 아래 형식으로 저장한 잔여율을 읽는다. reset은 선택 사항이며 ISO 8601 문자열 또는 Unix 초를 사용한다. 여러 서비스의 행을 함께 넣을 수 있다. 외부 도구의 데이터 수집은 별도로 구성한다.

~~~json
{"meters":[{"service":"Example AI","label":"주간","remaining":62.5,"reset":"2027-01-01T00:00:00Z"}]}
~~~

빌드 시 Check.cs의 예제 응답 테스트가 실행된다. 실제 CLI 조회 검증은 .\bin\build\Check.exe Codex Antigravity 명령을 사용한다. 결과에 (session)이 붙으면 로컬 기록을 사용했다.
