# 2026-12-30 학습 기록

## 릴리스 해시가 일치해도 실행이 막히는 이유는?

| 문제 | 선택 이유 | 확인된 결과 |
| --- | --- | --- |
| 공식 ZIP의 SHA256은 맞지만 Windows가 EXE 실행을 차단했다. | 무결성 확인과 코드 서명 정책을 별도로 검사했다. | EXE는 서명되지 않았고 Code Integrity 이벤트 3033·3077이 Enterprise 서명 수준 미달을 기록했다. |

해시는 내려받은 파일이 게시된 파일과 같은지를 확인한다. 실행 정책은 파일의 서명과 신뢰 수준을 별도로 판단한다. 같은 오류가 다른 PC에서 나타나면 정책을 우회하기 전에 Code Integrity 이벤트와 서명 상태를 확인한다. [상세 기록](../todo_logs/todo_log_2026-12-30.md#ai-meter-widget-v151-설치와-실행-차단) · [원리](../docs/knowledge/windows-code-integrity.md)
