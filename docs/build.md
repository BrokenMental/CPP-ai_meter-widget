# 빌드와 테스트

[AI Meter 사용 안내](../README.md)

배포용 ZIP은 프로젝트 루트에서 `.\build.ps1 -Package`로 생성한다. 빌드와 테스트가 끝나면 두 실행 파일, Claude Code 연동 스크립트 `claude-status.ps1`과 PowerShell용 `codex-terminal.ps1`을 `bin\AiMeterWidget-win-x64.zip`에 담고 압축된 각 파일의 SHA-256을 빌드 결과와 비교한다. 검증이 끝나면 기존 ZIP을 `bin\build\previous.zip`에 한 개만 백업하고 새 ZIP으로 교체한다. 테스트 실행 파일과 리소스 중간 파일은 `bin\build`에 분리한다.

기본 위젯은 C++ Win32로 구현했다. 트레이와 실행 파일용 아이콘은 `assets/AiMeterWidget.ico`에서 두 실행 파일에 포함한다. 아이콘 디자인을 수정할 때만 Windows PowerShell에서 `powershell.exe -STA -File .\assets\make-icon.ps1`을 실행한 뒤 다시 빌드한다. 실행에는 컴파일러가 필요 없다. 소스 빌드는 프로젝트 루트 PowerShell에서 진행한다. 최초 한 번 setup-compiler.ps1을 실행하면 [LLVM-MinGW 공식 배포본](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261202)을 bin 아래에 내려받아 SHA-256 검증 후 압축을 푼다. 시스템 PATH는 변경하지 않는다. 다시 빌드하기 전 실행 중인 위젯을 종료한다. 기존 버전만 빌드하려면 build.ps1에 -FormsOnly를 지정한다.

~~~powershell
.\setup-compiler.ps1
.\build.ps1
.\bin\AiMeterWidget.exe
~~~

알림 도우미를 변경할 때 `AlertHelper.cs`의 `AssemblyVersion`을 올린다. 정식 릴리스 사이에는 마지막 자리만 올린다. 배포할 때 `Usage.cs`의 릴리스 비교용 버전도 따로 확인한다. 동일하거나 오래된 버전은 설치된 실행 파일을 교체하지 않는다.

빌드 시 파서, 네이티브 조회 일정, 데이터 처리, 레이아웃과 툴팁 테스트를 실행한다. 아래 세 번째 명령은 `bin\build` 아래 임시 개인 설정에서 도우미 설치, 경로 이전, 충돌 복구와 해제를 검사한다. Codex CLI가 설치된 경우 `-CodexCli`를 추가하면 임시 `CODEX_HOME`에서 명령 신뢰 등록도 검사한다. 빌드 후 별도 테스트 창에서 표시 전환, 트레이 복원과 설정 전달을 점검하려면 Windows PowerShell에서 다음 명령을 실행한다. 첫 명령은 네이티브, 둘째는 기존 버전 테스트다. 예제 수치를 사용하며 두 화면의 PNG를 bin\build\previews에 덮어써서 보관한다.

~~~powershell
powershell.exe -NoProfile -STA -File .\test-native.ps1
powershell.exe -NoProfile -STA -File .\test-widget.ps1
powershell.exe -NoProfile -STA -File .\test-alerts.ps1
~~~

실제 Windows Terminal 탭과 위젯 사이의 연결을 확인하려면 `powershell.exe -NoProfile -STA -File .\test-native.ps1 -TerminalTabs`를 실행한다. 별도 창에 테스트 탭 3개가 열려 자동으로 전환되는 동안 다른 창에 포커스를 주지 않는다. 모의 CLI가 얻은 탭 ID로 제출한 뒤 Codex·Claude Code·Antigravity·GitHub Copilot 형식의 모의 완료 응답을 `Worker.cs`의 파서에 전달한다. 완료 응답에 탭 ID가 없어도 제출 탭을 찾아 미확인이 2건에서 1건, 0건으로 줄어야 한다. 실서비스에 질문을 보내지 않는다.

`powershell.exe -NoProfile -File .\test-soak.ps1 -Seconds 120 -Rounds 1200`은 별도 모의 위젯을 띄워 대기 구간과 두 번의 보기 전환 구간을 측정한다. 3회마다 절전과 복귀 메시지를 보내며 PC의 실제 전원 상태는 바꾸지 않는다. 두 테스트는 미리 보기 창을 공유하므로 한 번에 하나씩 실행한다.
