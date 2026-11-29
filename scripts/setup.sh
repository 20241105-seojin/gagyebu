#!/bin/bash
# 가계부 초기 설정
#   ./scripts/setup.sh          빌드 + 데이터 폴더 권한 설정
#   ./scripts/setup.sh --cron   위 작업 + 매일 00:05 자동 처리 cron 등록

set -e
DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$DIR"

echo "[1/3] 빌드"
make
if pkg-config --exists gtk+-3.0 2>/dev/null; then
    make gui
else
    echo "  (GUI 버전은 건너뜀. 필요하면: sudo apt install libgtk-3-dev 후 make gui)"
fi

echo "[2/3] 데이터 폴더 권한 설정 (본인만 읽기/쓰기)"
mkdir -p data reports logs
./gagyebu auto > /dev/null            # 처음이면 기본 카테고리 생성
chmod 700 data reports logs              # 폴더: rwx------
chmod 600 data/*.txt                     # 파일: rw-------
chmod +x scripts/*.sh
ls -l data

echo "[3/3] cron 등록"
if [ "$1" = "--cron" ]; then
    LINE="5 0 * * * $DIR/scripts/auto_fixed.sh"
    # 기존 crontab 에서 이전 등록을 빼고(grep -v) 새 줄을 더해서 다시 등록 (파이프 활용)
    ( crontab -l 2>/dev/null | grep -v 'gagyebu\|auto_fixed.sh' ; echo "$LINE" ) | crontab -
    echo "  등록 완료: $LINE"
    crontab -l | grep auto_fixed
else
    echo "  건너뜀 (등록하려면 ./scripts/setup.sh --cron)"
fi

echo "완료!"
echo "  터미널 버전: ./gagyebu"
[ -x ./gagyebu-gui ] && echo "  GUI 버전:    ./gagyebu-gui"
echo "  예시 데이터로 보기: ./scripts/demo.sh   (GUI: ./scripts/demo.sh gui)"
