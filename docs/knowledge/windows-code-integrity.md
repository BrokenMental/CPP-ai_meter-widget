# Windows 코드 무결성과 릴리스 설치

SHA256 일치는 내려받은 파일의 무결성을 확인한다. Windows 코드 무결성 정책의 실행 허용 여부는 별도로 판정된다. 서명 수준을 요구하는 환경에서는 해시가 올바른 무서명 EXE도 차단될 수 있다.

설치 후 실행이 거부되면 `Get-AuthenticodeSignature`로 EXE 서명 상태를 확인하고 `Microsoft-Windows-CodeIntegrity/Operational`의 해당 시각 이벤트에서 파일 경로와 거부 사유를 확인한다. 정책 변경이나 우회 대신 환경 관리자가 승인한 서명·허용 절차를 따른다.

적용 사례: [2026-12-30 v1.5.1 설치 기록](../../todo_logs/todo_log_2026-12-30.md#ai-meter-widget-v151-설치와-실행-차단). 이 사례는 단일 PC의 Enterprise 서명 정책을 확인한 것이며 다른 PC의 실행 가능 여부까지 증명하지 않는다.
