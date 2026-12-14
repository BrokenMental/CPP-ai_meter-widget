# AI 작업 알림

**AI별로 한 번 연결하면 평소처럼 터미널에서 AI를 직접 실행할 수 있다.** 위젯을 실행해 두면 작업 알림을 받는다. 창이나 탭을 구분할 수 없을 때는 미확인 표시가 남는다.

기본 위젯과 트레이의 **AI 작업 상태**는 첫 이벤트가 도착하면 나타난다. AI 이름, 프로젝트 폴더명, 세션 ID 끝 8자리와 최신 상태를 표시한다. 사용량 조회 설정과 독립적으로 동작한다.

## 위젯에서 연결하기

1. 설정의 **AI 연결**에서 사용할 AI를 켠다. 사용량 조회와 작업 알림은 독립적이다. 스위치만 켜면 사용량을 조회하고, 꺼도 기존 알림 등록은 유지된다.
2. AI 이름 옆의 **작업 알림 연결**을 누른다. **알림 등록됨**을 누르면 기존 연결을 확인할 수 있다. **알림용 CLI 필요**가 보이면 해당 CLI 설치와 실행 경로를 확인한다. 위젯 또는 트레이의 **AI 작업 알림 연결**에서 AI를 직접 고를 수도 있다.
3. 개인 설정 변경 안내가 뜨면 적용 범위와 명령을 확인하고 동의할 때만 **예**를 누른다.
4. 평소 쓰는 터미널에서 AI를 새로 실행한다. 여러 세션을 구분하려면 각각 별도 탭이나 독립 창을 사용한다.

**AI 터미널 열기**는 실행 환경과 프로젝트 폴더를 골라 위젯에서 바로 시작할 때만 사용한다.

| 실행 환경 | 미확인 표시가 사라지는 조건 |
| --- | --- |
| Windows Terminal | 직접 열었거나 위젯이 연 탭을 선택하고 터미널 창을 활성화한다. |
| Windows PowerShell 또는 CMD 독립 창 | 해당 작업의 콘솔 창을 활성화한다. 창 제목은 바꿔도 된다. |
| WezTerm 전용 창(실험적) | 위젯이 연 창에서 해당 작업의 탭과 창 분할 영역을 활성화한다. |
| Tabby, IDE 내장 터미널 등 | 창 전환 감지를 지원하지 않는다. 메뉴에서 직접 표시를 지울 수 있다. |

독립 창은 Windows 기본 콘솔 호스트를 사용한다. 직접 실행한 콘솔은 훅 실행 시 [표시 중인 콘솔 창](https://learn.microsoft.com/windows/console/getconsolewindow)을 확인할 수 있는 경우에만 연결된다. 같은 창에 여러 세션이 연결되면 표시를 유지한다.

WezTerm은 설치된 경우에만 선택할 수 있다. 별도 프로세스에 위젯 전용 설정을 적용하므로 개인 설정 파일은 변경되지 않으며 해당 창에서 개인 설정을 불러오지 않는다. [활성 영역의 사용자 변수](https://wezterm.org/config/lua/PaneInformation.html)를 [창 제목](https://wezterm.org/config/lua/window-events/format-window-title.html)에 반영한다. 세션을 클릭해 WezTerm 창을 열려면 해당 작업이 그 창의 활성 영역이어야 한다.

| CLI | 완료 신호 | 적용 범위 |
| --- | --- | --- |
| [Codex](https://learn.chatgpt.com/docs/hooks) | 답변이 있는 Stop | 개인 hooks.json에 추가하고 해당 명령을 신뢰하도록 등록 |
| [Claude Code](https://code.claude.com/docs/en/hooks) | Stop | 연결 동의 시 사용자 settings.json에 추가한다. 개인 연결 없이 위젯으로 실행하면 해당 세션에만 [--settings](https://code.claude.com/docs/en/cli-reference)를 전달한다. |
| [Antigravity](https://antigravity.google/docs/hooks/?tab=ide) | 주 대화의 Stop | 개인 ~/.gemini/config/hooks.json을 앱과 IDE도 공유 |
| [GitHub Copilot CLI](https://docs.github.com/en/copilot/reference/hooks-configuration) | agentStop | COPILOT_HOME 또는 ~/.copilot 아래 hooks/ai-meter-widget.json |

도우미가 받은 이벤트에는 질문과 답변이 포함될 수 있다. 위젯에는 AI 이름과 상태, 세션·턴 ID, 프로젝트 폴더명, 시각과 탭 식별자만 전달한다. 대화를 저장하거나 외부로 보내지 않는다. 최근 64개 세션의 상태는 위젯 메모리에 유지된다.

## 해당 창이나 탭으로 돌아오면 미확인 표시 해제

해당 탭에 포커스가 있으면 완료 알림을 생략한다. 다른 탭이나 다른 모니터의 브라우저를 사용하면 미확인 점이 남는다. 해당 탭으로 돌아오면 그 세션의 점만 사라진다. 실제로 내용을 읽었는지는 판정하지 않는다. 승인·입력 요청은 직접 응답해야 한다.

**AI 작업 상태**에서 연결된 세션을 누르면 해당 탭을 선택한다. Windows 알림은 동시에 하나의 클릭 대상만 유지한다.

직접 실행한 Windows Terminal에서는 알림 시 탭 제목을 잠깐 바꿔 해당 탭의 접근성 식별자를 찾고 제목을 복원한다. 같은 제목을 쓰는 탭도 구분할 수 있다. 터미널이 제목 변경을 차단하거나 CLI가 별도 서비스에서 훅을 실행해 원래 콘솔에 연결할 수 없으면 탭을 식별하지 못할 수 있다. 한 탭 안의 분할 창은 구분하지 않는다. 위젯에서 연 Windows Terminal은 [탭 제목](https://learn.microsoft.com/windows/terminal/command-line-arguments#new-tab-command)을 창 제목에 반영해야 한다.

Antigravity IDE도 공유 설정을 통해 이벤트를 보낼 수 있으나 실제 수신은 미검증이다. Cursor 전용 연동은 없다. IDE 대화처럼 창이나 탭 식별자가 없는 세션은 창을 활성화해도 표시가 남는다. **미확인 표시 모두 지우기**는 모든 세션의 점을 한 번에 지운다.

창 제목 옆 주황색 점과 트레이 아이콘의 툴팁은 미확인 상태를 알려 준다. **AI 작업 상태**에서 ●가 붙은 세션을 확인하고 **미확인 표시 모두 지우기**를 누르면 표시가 사라진다. 세션마다 최신 상태 한 건을 표시하며, 작업이 재개되면 이전 대기 표시를 지운다.

**AI 작업 상태 → Windows 알림**에서 승인 대기, 입력 대기, 답변 완료, 모델 요청 오류, 소리를 각각 선택할 수 있다. 기본값은 네 종류 모두 켜짐과 소리 꺼짐이다. 잠금·절전 중이거나 Windows가 전체 화면 등으로 알림을 제한하면 팝업은 생략한다.

## Codex 세부 상태

| Codex 이벤트 | 위젯 표시 |
| --- | --- |
| 프롬프트 제출 또는 모델 요청 시작 | 작업 중 |
| 권한 승인 요청 | 승인 대기 |
| 계획 모드에서 `request_user_input` 호출 | 입력 대기 |
| 선택형 질문에 대한 응답 전달 | 작업 중 |
| 답변이 포함된 `Stop` | 답변 완료 |
| 모델 요청 시도 실패 | 모델 요청 오류 |
| 사용자 중단 | 중단됨 |
| 세션 종료 | 목록에서 제거 |

승인 대기는 다음 모델 요청이나 답변으로 전환될 때까지 표시한다. 계획 모드의 선택형 질문은 `request_user_input` 도구의 호출 전후 훅으로 구분한다. 일반 답변에 포함된 질문은 답변 완료로 표시된다. 모델이 재시도하면 작업 중으로 돌아간다. 세션을 바로 종료하는 `codex exec`에서는 백그라운드 훅이 취소돼 마지막 상태가 누락될 수 있다. [Codex 훅](https://learn.chatgpt.com/docs/hooks) · [App Server 응답 요청](https://learn.chatgpt.com/docs/app-server#toolrequestuserinput)
