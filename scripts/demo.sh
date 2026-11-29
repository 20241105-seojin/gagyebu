#!/bin/bash
# 시연용 예시 데이터로 실행 (실제 data/ 폴더는 건드리지 않음)
#   ./scripts/demo.sh          터미널 메뉴 실행
#   ./scripts/demo.sh status   현황만 출력
#   ./scripts/demo.sh gui      GUI 창으로 실행
#
# 계획서 실행 예시와 같은 상황을 만든다:
#   2026년 11월 20일 (30일 중 20일 경과), 수입 80만 원, 예산 60만 원,
#   지난달까지 모은 예비비 12만 원, 축의금 5만 원은 예비비에서 사용

DIR="$(cd "$(dirname "$0")/.." && pwd)"
export CM_DATA="$DIR/demo_data"
export CM_TODAY="2026-11-20"

rm -rf "$CM_DATA"
mkdir -p "$CM_DATA"
cd "$DIR" || exit 1

./gagyebu auto > /dev/null   # 기본 카테고리 생성 + 결제일 지난 고정지출 자동 등록
# sed -i 는 리눅스/맥 문법이 달라서 임시 파일로 바꿔 쓴다
sed 's/^reserve_init=.*/reserve_init=120000/' "$CM_DATA/settings.txt" > "$CM_DATA/settings.tmp" \
    && mv "$CM_DATA/settings.tmp" "$CM_DATA/settings.txt"

cat >> "$CM_DATA/transactions.txt" <<'EOF'
2026-11-01|수입|용돈|500000|부모님
2026-11-05|수입|아르바이트|300000|카페 알바
2026-11-03|지출|식비|120000|학식 식권 묶음
2026-11-12|지출|식비|120000|장보기와 외식
2026-11-08|지출|카페·간식|40000|시험기간 카페
2026-11-09|지출|생활용품|20000|휴지 세제
2026-11-14|지출|예비비(옷·경조사·경험)|50000|친구 결혼식 축의금
EOF
chmod 600 "$CM_DATA"/*.txt

if [ "$1" = "gui" ]; then
    ./gagyebu-gui
elif [ -n "$1" ]; then
    ./gagyebu "$@"     # 예) ./scripts/demo.sh status
else
    ./gagyebu
fi
