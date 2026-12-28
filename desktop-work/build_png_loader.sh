#!/bin/sh
set -e
apk add --no-cache gcc musl-dev pkgconf gdk-pixbuf-dev libpng-dev >/dev/null 2>&1
cc -O2 -Wall -Wextra -shared -fPIC -o libpixbufloader-png.so libpixbufloader-png.c $(pkg-config --cflags --libs gdk-pixbuf-2.0 libpng16)
ls -la libpixbufloader-png.so
