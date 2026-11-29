# 가계부 빌드
#   make        터미널 버전 빌드 (gagyebu)
#   make gui    GUI 버전 빌드 (gagyebu-gui, GTK3 필요: sudo apt install libgtk-3-dev)
#   make all    둘 다 빌드
#   make clean  실행 파일 삭제

CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -std=c11

gagyebu: src/core.c src/cli.c src/core.h
	$(CC) $(CFLAGS) -o $@ src/core.c src/cli.c

gagyebu-gui: src/core.c src/gui.c src/core.h
	$(CC) $(CFLAGS) -o $@ src/core.c src/gui.c $(shell pkg-config --cflags --libs gtk+-3.0)

gui: gagyebu-gui

all: gagyebu gagyebu-gui

clean:
	rm -f gagyebu gagyebu-gui

.PHONY: gui all clean
