# 빌드와 테스트

[AI Meter 사용 안내](../README.md)

## Microsoft Store MSIX 준비

Windows SDK Build Tools 10.0.28000.3231의 MakeAppx를 `bin/msix-tools`에 준비하려면 `.\setup-msix-tools.ps1`을 실행한다. 스크립트는 공식 NuGet 패키지의 고정 SHA256과 Microsoft 서명된 MakeAppx의 해시·서명을 확인한다. `bin`은 Git에서 제외된다. Store 제출에 사용할 MSIX는 빌드·테스트가 끝난 `bin`의 네 파일과 기존 아이콘에서 만든 `assets/msix` 이미지를 넣어 아래처럼 만든다. `IdentityName`과 `Publisher`는 앱 이름을 예약한 뒤 Partner Center에 표시된 정확한 값을 사용한다. 이 스크립트는 **서명되지 않은 제출용 패키지**를 만들며, Store 심사 후 Microsoft가 서명한다. 현재의 예시 값으로 만든 MSIX를 공개 설치 파일로 배포하지 않는다.

~~~powershell
.\setup-msix-tools.ps1
.\build.ps1
.\build-msix.ps1 -IdentityName '<Partner Center Name>' -Publisher '<Partner Center Publisher>' -PublisherDisplayName '<publisher display name>' -Version '1.5.1.0'
~~~

MSIX에는 Win32 위젯과 Forms 도우미를 `runFullTrust` 앱으로 등록하고, 도우미에는 `AiMeterWidgetHook.exe` 실행 별칭을 선언한다. 패키지 업데이트 때 설치 폴더가 바뀌어도 AI 작업 알림 설정이 버전별 경로에 묶이지 않도록 Forms 도우미는 패키지 상태에서 `%LOCALAPPDATA%\Microsoft\WindowsApps`의 별칭을 사용한다. 실제 Store 서명본에서 별칭 활성화, Codex 등 외부 CLI의 호출, 알림, 업데이트, 기존 ZIP 설치와의 공존을 검증해야 한다. MSIX는 Windows용이며 macOS 실행 파일은 별도 구현이 필요하다.

배포용 ZIP은 빌드·테스트 후 `bin`의 두 실행 파일과 두 PowerShell 스크립트를 승인된 방식으로 서명하고 타임스탬프를 받은 뒤 프로젝트 루트에서 `.\package-release.ps1`로 생성한다. 이 스크립트는 네 파일의 Authenticode 서명 상태, 타임스탬프, 동일한 서명 인증서를 확인한다. 검증에 실패하면 기존 ZIP을 교체하지 않는다. 통과하면 `bin\AiMeterWidget-win-x64.zip`에 담고 압축된 각 파일의 SHA-256을 서명된 빌드 결과와 비교한다. 검증이 끝나면 기존 ZIP을 `bin\build\previous.zip`에 한 개만 백업하고 새 ZIP으로 교체한다. 테스트 실행 파일과 리소스 중간 파일은 `bin\build`에 분리한다. `.\build.ps1 -Package`는 무서명 패키지 생성을 막기 위해 오류를 낸다. 서명 수단과 배포 채널이 정해지기 전에는 정식 ZIP을 만들 수 없다.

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

## 상태별 CPU 비교

실행 중인 위젯을 유지하려면 별도 폴더의 빌드를 사용한다. 같은 폴더의 도우미와 다른 미리 보기 창이 없는 상태에서 Windows PowerShell로 실행한다.

~~~powershell
powershell.exe -NoProfile -File .\test-cpu.ps1 -OutDir bin\profile -IdleSeconds 120 -Seconds 32
.\bin\profile\build\WidgetTest.exe --rows
~~~

`test-cpu.ps1`은 임시 설정과 모의 이벤트를 사용한다. 대기, 작업 중, 미확인 1건, 탭 감시 도우미가 있는 미확인 2건, 모두 해제한 뒤의 다섯 구간을 측정한다. 알림은 첫 6초를 제외하고 비교한다. CpuOneCorePct는 위젯 본체에서 한 코어 기준으로 사용한 CPU 비율이다. TabWatcherMs는 같은 구간 도우미의 CPU 시간이며 본체에 합산하지 않는다. 미리 보기에는 주기적인 실계정 조회와 실제 메모리 수집이 없다. 비교하는 동안 포커스와 Windows 애니메이션 설정을 동일하게 유지한다.

`-Cycles 3`을 추가하면 처음 대기 구간 이후부터 작업과 알림, 해제를 같은 프로세스에서 세 번 반복한다. 각 회차에서 탭 감시 도우미 한 개가 실행되고 해제 후 종료되는지 확인한다. `-RecoverySeconds 45`를 함께 쓰면 매회 해제 구간 뒤에 15초씩 세 번 더 관찰한다. 핸들·스레드·GDI·USER 수와 전용 메모리는 각 구간의 끝에서 읽은 값이다.

`--rows`는 별도로 작업 알림과 메모리 행을 갱신해 전체 그리기 결과와 대조한다. 96·120·144·192 DPI에서 기본 보기와 클릭 투과 보기, 미확인 1~3건, 일반 작업이 함께 있는 경우와 없는 경우를 조합해 48개 조건을 검사한다.

## 실행 중인 위젯의 리소스 측정

프로젝트 루트에서 다음 명령을 실행한다. 기본 대상은 `bin\AiMeterWidget.exe`다. 다른 위치에서 실행 중인 설치본은 `-WidgetPath "C:\Apps\AI Meter\AiMeterWidget.exe"`처럼 실제 실행 파일 경로를 지정한다. 현재 Windows 세션에서 해당 경로로 실행 중인 위젯이 하나여야 한다. 기본값은 4시간 동안 30초 간격이다. 짧게 점검하려면 `-Seconds 5 -Interval 2`를 덧붙인다.

```powershell
powershell.exe -NoProfile -File .\measure-widget.ps1
```

위젯과 측정 프로세스를 계속 실행해 둔다. 절전을 유도하거나 막지 않는다. 절전 시간을 제외한 `AwakeSeconds`가 목표에 도달하면 `Completed`, 원래 위젯이 종료되면 `WidgetExited`로 끝난다. 시계상 경과 시간은 `WallSeconds`에 기록한다. 측정 중 오류가 나면 마지막으로 저장한 표본까지 `Interrupted`로 요약한다. 강제 종료 시에는 `Running`이 남을 수 있으므로 `Latest` 시각도 확인한다.

출력 위치는 `bin\measurements\<시작시각>-<측정 프로세스 ID>`다. `samples.csv`에는 각 표본을 추가하고 `summary.json`에는 평균 CPU, 최대 표본 간격, 응답 없음 횟수와 자원별 시작·최소·최대·최근 값을 갱신한다. CPU는 한 코어를 100%로 두고 위젯의 누적 CPU 시간 차이를 깨어 있던 시간으로 나눈 값이다. 첫 표본은 계산에서 기준점으로 쓰인다. 전용 메모리(`PrivateKiB`)와 물리 메모리에 올라온 작업 집합(`WorkingKiB`)은 구분한다. 같은 세션의 `AiMeterWidget.Forms` 개수와 전용 메모리는 따로 기록한다. 표본 사이에 짧게 실행된 도우미나 순간적인 응답 지연은 놓칠 수 있다.

완료 후 프로젝트 루트에서 `powershell.exe -NoProfile -File .\compare-measurements.ps1 -RunDir "bin\measurements\<측정 폴더명>"`을 실행한다. CSV와 요약의 PID, 표본 수, 시작·종료 시각, CPU와 자원별 범위를 대조해 JSON을 출력한다. 처음과 마지막 표본 사이에 깨어 있던 시간이 한 시간 이상이고 각 구간에 두 표본 이상 있으면 처음과 마지막 30분을 각각 집계한다. 자원별 평균은 표본의 산술평균이다. 최대 표본 간격이 길면 구간 평균 해석에 주의한다. 같은 세션에서 실행한 테스트 도우미도 합계에 들어갈 수 있다.
