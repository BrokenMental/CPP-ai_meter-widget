# Windows 코드 무결성과 릴리스 설치

SHA256 일치는 내려받은 파일의 무결성을 확인한다. Windows 코드 무결성 정책의 실행 허용 여부는 별도로 판정된다. 서명 수준을 요구하는 환경에서는 해시가 올바른 무서명 EXE도 차단될 수 있다.

설치 후 실행이 거부되면 `Get-AuthenticodeSignature`로 EXE 서명 상태를 확인하고 `Microsoft-Windows-CodeIntegrity/Operational`의 해당 시각 이벤트에서 파일 경로와 거부 사유를 확인한다. 정책 변경이나 우회 대신 환경 관리자가 승인한 서명·허용 절차를 따른다.

적용 사례: [2026-12-30 v1.5.1 설치 기록](../../todo_logs/todo_log_2026-12-30.md#ai-meter-widget-v151-설치와-실행-차단). 이벤트의 `Enterprise signing level requirements` 문구만으로 조직 관리 정책이라고 단정할 수 없다. 해당 정책 GUID와 `PolicyName=VerifiedAndReputableDesktop`은 Windows 11 스마트 앱 컨트롤의 기본 정책으로 확인했다. 이 사례는 단일 PC의 차단을 확인한 것이며 다른 PC의 실행 가능 여부까지 증명하지 않는다. [정정 기록](../../todo_logs/todo_log_2026-12-30.md#스마트-앱-컨트롤-정책-확인과-설정-안내)

공개 ZIP을 직접 배포할 때는 실행 파일과 함께 실행되는 스크립트까지 서명 범위를 확인하고, 서명·타임스탬프 검증 후 압축한다. Store MSIX는 Store가 심사 뒤 패키지를 서명하는 다른 배포 경로다. 플랫폼 서명은 기존 ZIP의 파일 서명으로 옮겨 쓸 수 없다. [패키징 사례](../../todo_logs/todo_log_2026-12-30.md#공개-배포-서명-경로-검토와-무서명-zip-생성-차단) · [Microsoft 서명 권장 사항](https://learn.microsoft.com/en-us/windows/security/application-security/application-control/app-control-for-business/deployment/use-code-signing-for-better-control-and-protection) · [Microsoft 배포 경로](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options)

MSIX에서는 패키지 설치 폴더가 버전에 따라 달라진다. 외부 CLI가 도우미를 호출할 때는 패키지에 선언한 실행 별칭처럼 안정적인 경로를 사용할 수 있다. 패키지 밖으로 복사한 무서명 EXE는 패키지의 서명 신뢰가 자동으로 유지된다고 가정하지 않는다. [MSIX 준비 사례](../../todo_logs/todo_log_2026-12-30.md#store-msix-시제품과-도우미-경로-준비) · [Microsoft 패키지 실행 별칭](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/desktop-to-uwp-extensions)
