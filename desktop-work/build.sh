#!/bin/sh
set -e
cc -O2 -Wall -Wextra -o ipad1-buttond ipad1-buttond.c -lX11 -lXtst
cc -O2 -Wall -Wextra -o ipad1-desktopd ipad1-desktopd.c $(pkg-config --cflags --libs pangocairo cairo x11) -lm
arm-linux-musleabihf-strip ipad1-buttond ipad1-desktopd 2>/dev/null || strip ipad1-buttond ipad1-desktopd
ls -la ipad1-buttond ipad1-desktopd
file ipad1-buttond ipad1-desktopd 2>/dev/null || true
