#!/bin/bash
# cron 이 매일 실행하는 자동 처리 스크립트
#  - 결제일이 된 고정지출(통신비, 구독료 등)을 거래 내역에 자동 등록
#  - 달이 바뀌면 지난달 예비비를 정산(reserve.txt)
#  - 매달 1일에는 지난달 리포트를 reports/ 에 저장
#
# crontab 예시 (매일 00:05):  5 0 * * * /경로/gagyebu/scripts/auto_fixed.sh

DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$DIR" || exit 1
mkdir -p logs

# 표준출력과 표준에러를 모두 로그 파일에 이어 쓰기 (리다이렉션)
./gagyebu auto >> logs/auto.log 2>&1

if [ "$(date +%d)" = "01" ]; then
    # 지난달 마지막 날 (리눅스 date -d, 안 되면 맥 date -v)
    LAST_DAY=$(date -d "$(date +%Y-%m-01) -1 day" +%F 2>/dev/null || date -v1d -v-1d +%F)
    CM_TODAY="$LAST_DAY" ./gagyebu save-report >> logs/auto.log 2>&1
fi
