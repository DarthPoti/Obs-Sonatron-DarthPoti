#!/usr/bin/env bash
# Sonatron by DarthPoti - todas las pruebas de Linux
# Requiere: gcc, libglib2.0-dev, xvfb, dbus, vlc (cvlc) y ffmpeg.
# Uso: tests/linux.sh carpeta_salida
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUTD="$(mkdir -p "$1" && cd "$1" && pwd)"
W="$(mktemp -d)"
G="$(pkg-config --cflags --libs gio-2.0)"
fallos=0
paso() { echo; echo "=== $*"; }
mal() { echo "FALLO: $*"; fallos=$((fallos+1)); }

paso "Nucleo (ASan)"
gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -o "$W/test_nucleo" "$ROOT/tests/test_nucleo.c" "$ROOT/src/nucleo.c" -lpthread \
  && "$W/test_nucleo" | tail -1 || mal nucleo
paso "Archivo de texto (ASan)"
gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -o "$W/test_archivo" "$ROOT/tests/test_archivo.c" "$ROOT/src/nucleo.c" "$ROOT/src/lector-archivo.c" -lpthread \
  && "$W/test_archivo" 2>/dev/null | tail -1 || mal archivo
paso "Cliente del ayudante de Mac con ayudante falso"
gcc -O2 -std=gnu11 -o "$W/test_mac" "$ROOT/tests/test_lector.c" "$ROOT/src/nucleo.c" "$ROOT/src/mac/lector-mac.c" "$ROOT/src/ventanas-vacio.c" -lpthread \
  && SN_MR_CMD="$ROOT/tests/ayudante_falso.sh" "$W/test_mac" 6 "Despechá|Bohemian Rhapsody" "4:pausa" > "$OUTD/mac-falso.txt" 2>&1 \
  && tail -2 "$OUTD/mac-falso.txt" || { cat "$OUTD/mac-falso.txt"; mal "mac falso"; }

gcc -O2 -std=gnu11 -o "$W/mpris_falso" "$ROOT/tests/mpris_falso.c" $G
gcc -O2 -std=gnu11 -o "$W/test_lector" "$ROOT/tests/test_lector.c" "$ROOT/src/nucleo.c" "$ROOT/src/linux/lector-mpris.c" "$ROOT/src/ventanas-vacio.c" $G -lpthread

paso "MPRIS con reproductor falso (botones incluidos)"
cat > "$W/mpris.sh" <<SH
"$W/mpris_falso" sonatronprueba 3 40 > "$W/falso.log" &
sleep 0.5
"$W/test_lector" 20 "Despechá|Bohemian Rhapsody|Tití Me Preguntó|Como Camarón" "7:siguiente,10:pausa,12:pausa,14:anterior,16:ir"
r=\$?; kill %1 2>/dev/null; echo "--- el reproductor recibio:"; grep ORDEN "$W/falso.log"; exit \$r
SH
dbus-run-session -- bash "$W/mpris.sh" > "$OUTD/mpris-falso.txt" 2>&1 || mal "mpris falso"
grep -E "RESULTADO|CPU|ORDEN" "$OUTD/mpris-falso.txt"
n=$(grep -c "^ORDEN" "$OUTD/mpris-falso.txt"); [ "$n" -ge 5 ] || mal "botones: solo $n de 5"

paso "MPRIS con VLC de verdad (portada del archivo y botones)"
mkdir -p "$W/med"
ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=440:duration=30" -c:a libmp3lame -b:a 64k -metadata title="Canción de prueba Sonatron" -metadata artist="DarthPoti" -metadata album="Gama Tron" "$W/med/a.mp3"
ffmpeg -loglevel error -y -f lavfi -i "color=c=0x3e8fd6:s=300x300" -frames:v 1 "$W/med/portada.jpg"
ffmpeg -loglevel error -y -i "$W/med/a.mp3" -i "$W/med/portada.jpg" -map 0 -map 1 -c copy -id3v2_version 3 -disposition:v attached_pic "$W/med/prueba.mp3"
ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=660:duration=30" -c:a libmp3lame -b:a 64k -metadata title="Segunda canción" -metadata artist="Equipo CodePoti" "$W/med/b.mp3"
cat > "$W/vlc.sh" <<SH
export HOME="$W/vlchome"; mkdir -p "\$HOME"
cvlc --no-video -A dummy --control dbus "$W/med/prueba.mp3" "$W/med/b.mp3" > "$W/vlc.log" 2>&1 &
sleep 3
"$W/test_lector" 14 "Canción de prueba Sonatron|Segunda canción" "5:siguiente,8:pausa,10:pausa"
r=\$?; kill %1 2>/dev/null; exit \$r
SH
dbus-run-session -- bash "$W/vlc.sh" > "$OUTD/mpris-vlc.txt" 2>&1 || mal "vlc"
grep -E "CANCION|RESULTADO|CPU|vistos" "$OUTD/mpris-vlc.txt" | head -8

# la prueba con OBS de verdad (ventana, audio, menu, propiedades) esta en tests/obs-gui.sh
rm -rf "$W"
echo; echo "pruebas fallidas: $fallos"
exit $fallos
