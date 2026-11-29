#!/bin/bash
# 파이프(|)와 리다이렉션(>)만으로 거래 내역을 분석하는 스크립트
#   ./scripts/report.sh            이번 달
#   ./scripts/report.sh 2026-11    특정 달
# 결과는 화면에 출력하면서 reports/pipe_report_YYYY-MM.txt 에도 저장 (tee)

DIR="$(cd "$(dirname "$0")/.." && pwd)"
DATA="${CM_DATA:-$DIR/data}"
TX="$DATA/transactions.txt"
MONTH="${1:-$(date +%Y-%m)}"
OUT="$DIR/reports/pipe_report_$MONTH.txt"
mkdir -p "$DIR/reports"

if [ ! -f "$TX" ]; then
    echo "거래 파일이 없어요: $TX" >&2
    exit 1
fi

{
    echo "===== $MONTH 셸 스크립트 분석 ====="

    echo
    echo "[카테고리별 지출 합계] (큰 순서)"
    # 주석 제외 -> 해당 월 지출만 -> 카테고리별 합계 -> 금액 순 정렬
    grep -v '^#' "$TX" | grep "^$MONTH" | grep '|지출|' \
        | awk -F'|' '{ sum[$3] += $4 } END { for (c in sum) printf "%10d원  %s\n", sum[c], c }' \
        | sort -nr

    echo
    echo "[가장 큰 지출 TOP 5]"
    grep -v '^#' "$TX" | grep "^$MONTH" | grep '|지출|' \
        | sort -t'|' -k4,4nr | head -5 \
        | awk -F'|' '{ printf "%s  %-12s %10d원  %s\n", $1, $3, $4, $5 }'

    echo
    echo "[날짜별 지출 건수]"
    grep -v '^#' "$TX" | grep "^$MONTH" | grep '|지출|' | cut -d'|' -f1 | sort | uniq -c

    echo
    echo "[수입 / 지출 합계]"
    grep -v '^#' "$TX" | grep "^$MONTH" \
        | awk -F'|' '{ t[$2] += $4 } END { printf "수입 %d원, 지출 %d원, 잔액 %d원\n", t["수입"], t["지출"], t["수입"] - t["지출"] }'
} | tee "$OUT"

chmod 600 "$OUT"
echo
echo "저장: $OUT"
