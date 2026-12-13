# AI Meter Widget

Windows에서 다른 창 위에 띄워 두고 AI별 남은 한도와 초기화 시각, 크레딧 잔액을 확인합니다. 사용량을 조회할 때 모델에 프롬프트를 보내지 않습니다.

<p align="center">
  <a href="docs/readme/full.png"><img src="docs/readme/full.png" width="235" alt="기본 보기의 사용 한도와 초기화까지 남은 시간"></a>
  <a href="docs/readme/mini.png"><img src="docs/readme/mini.png" width="195" alt="미니 보기의 모델별 잔여율"></a>
  <a href="docs/readme/simple.png"><img src="docs/readme/simple.png" width="180" alt="심플 보기의 원형 잔여율 표시"></a>
</p>

왼쪽부터 **기본 · 미니 · 심플** 보기입니다. 화면은 예시 데이터로 촬영했습니다.

## 빠른 시작

1. Windows x64와 .NET Framework 4.8 환경에서 `AiMeterWidget-win-x64.zip`을 압축 해제합니다.
2. `AiMeterWidget.exe`와 `AiMeterWidget.Forms.exe`를 같은 폴더에 두고 **AiMeterWidget.exe**를 실행합니다.
3. **⋯ → 설정**에서 표시할 AI를 고릅니다. Codex와 Antigravity는 각 CLI에 먼저 로그인하세요.

## 화면 조작법

| 하고 싶은 일 | 조작 |
| --- | --- |
| 위젯 이동 또는 보기 전환 | 제목을 드래그하거나 더블클릭합니다. 포커스가 있으면 M으로도 전환됩니다. |
| 잔여율과 사용률 전환 | ⇄ 또는 스페이스를 누릅니다. |
| 한 AI씩 살펴보기 | 네 칸 아이콘을 누르고 좌우 화살표로 넘깁니다. |
| 자동 조회 간격 변경 | AI 이름 옆 ⚙에서 1·3·5·10·15분 중 고릅니다. 기본은 3분입니다. |
| 바로 조회 | ↻ 또는 F5를 누릅니다. 조회가 끝나면 5초 뒤 다시 요청할 수 있습니다. |
| 투명도 조절 | 하단 슬라이더로 0~80% 사이에서 조절합니다. |

하단 시각은 마지막 조회 성공 시각입니다. AI 이름에 마우스를 올리면 데이터 출처와 활동 감지 상태가 보입니다. **세션 기록**은 로컬 한도 값으로, 계정 전환 직후에는 이전 계정의 값일 수 있습니다.

## 상시 실행과 리소스 사용

30분 동안 활동이 감지되지 않으면 해당 AI의 자동 조회가 멈춥니다. 활동을 다시 감지하면 약 12초 뒤 조회합니다. 원격 사용을 감지하지 못하는 서비스는 ⚙에서 **자동 조회 재개**를 선택하세요. 트레이에 숨기거나 화면을 잠그거나 절전 상태가 되면 자동 조회가 일시 중지됩니다.

[카드 표시, 활동 감지와 절전 복귀 동작](docs/operation.md)

## 연결

Codex와 Antigravity 외에 Claude Code, GitHub Copilot, OpenRouter, DeepSeek, 사용자 지정 JSON을 지원합니다. 서비스에 따라 로그인, 환경 변수 또는 상태 파일이 필요합니다.

[계정별 연결 조건과 설정 예시](docs/connections.md)

## 빌드와 테스트

프로젝트 루트에서 최초 한 번 `.\setup-compiler.ps1`을 실행합니다. 다시 빌드하기 전 실행 중인 위젯을 종료한 뒤 `.\build.ps1`을 실행하세요. 배포 ZIP은 `.\build.ps1 -Package`로 만듭니다.

[빌드·검증 절차](docs/build.md) · [작업 목록](TODO.md) · [변경 및 측정 기록](todo_logs/) · [GitHub 저장소](https://github.com/BrokenMental/CPP-ai_meter-widget)
