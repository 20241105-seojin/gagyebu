#!/bin/bash
# 한글 입력(ibus)을 켠 뒤 가계부 GUI 실행
cd "$(dirname "$0")/.." || exit 1
if [ -z "$DBUS_SESSION_BUS_ADDRESS" ]; then
    eval "$(dbus-launch --sh-syntax)"
fi
export GTK_IM_MODULE=ibus XMODIFIERS=@im=ibus QT_IM_MODULE=ibus
ibus-daemon -drx 2>/dev/null
for i in 1 2 3 4 5; do
    sleep 1
    ibus engine hangul 2>/dev/null && break
done
gsettings set org.freedesktop.ibus.engine.hangul initial-input-mode 'hangul' 2>/dev/null
./gagyebu-gui
