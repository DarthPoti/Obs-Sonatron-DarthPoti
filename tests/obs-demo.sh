#!/usr/bin/env bash
# Sonatron by DarthPoti - abre OBS de verdad (Xvfb + PulseAudio + D-Bus) con
# el plugin, un reproductor MPRIS falso y un tono sonando por el escritorio,
# para ver la tarjeta, el visualizador, el menu y la guia.
# Uso: tests/obs-demo.sh <es-ES|en-US> <carpeta> <segundos> ['{"diseno":2,...}' ...]
# Cada JSON extra es una fuente Sonatron (en columnas). GUIA=1 deja salir la guia.
# Requiere: obs-studio, Xvfb, pulseaudio, dbus, imagemagick, build/linux hecho.
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LANG_OBS=${1:-es-ES}; OUTD=${2:-/tmp/sn-demo}; SECS=${3:-40}; shift 3 || true
H=$(mktemp -d /tmp/sn-obs-XXXX)
DISP=${DISP:-:97}
mkdir -p "$OUTD"; OUTD="$(cd "$OUTD" && pwd)"
C="$H/.config/obs-studio"
mkdir -p "$C/plugins" "$C/basic/scenes" "$C/basic/profiles/Sono" "$C/plugin_config/sonatron"
cp -r "$ROOT"/build/linux/Sonatron-*-linux-x86_64/sonatron "$C/plugins/"
VER=$(grep -o '"[0-9][^"]*"' "$ROOT/src/version.h" | head -1 | tr -d '"')
[ -z "${GUIA:-}" ] && echo "{\"guia_version\":\"$VER\"}" > "$C/plugin_config/sonatron/estado.json"
cat > "$C/global.ini" <<INI
[General]
FirstRun=true
LastVersion=503316482
Language=$LANG_OBS
EnableAutoUpdates=false
[Basic]
Profile=Sono
ProfileDir=Sono
SceneCollection=Sono
SceneCollectionFile=Sono
INI
printf '[General]\nName=Sono\n[Video]\nBaseCX=1920\nBaseCY=1080\nOutputCX=1280\nOutputCY=720\n' > "$C/basic/profiles/Sono/basic.ini"
ESC=$([ "$LANG_OBS" = es-ES ] && echo "Juego" || echo "Game")
# fuentes: una por JSON, en cuadricula
FUENTES=""; ITEMS=""; i=0
[ $# -eq 0 ] && set -- '{}'
for J in "$@"; do
  x=$(( 40 + (i % 2) * 940 )); y=$(( 40 + (i / 2) * 340 ))
  FUENTES="$FUENTES,{\"id\":\"sonatron_fuente\",\"versioned_id\":\"sonatron_fuente\",\"name\":\"Sonatron $i\",\"settings\":$J}"
  [ -n "$ITEMS" ] && ITEMS="$ITEMS,"
  ITEMS="$ITEMS{\"name\":\"Sonatron $i\",\"source_uuid\":\"\",\"visible\":true,\"locked\":false,\"rot\":0.0,\"pos\":{\"x\":$x,\"y\":$y},\"scale\":{\"x\":1.0,\"y\":1.0},\"align\":5,\"bounds_type\":0,\"bounds_align\":0,\"bounds\":{\"x\":0.0,\"y\":0.0},\"crop_left\":0,\"crop_top\":0,\"crop_right\":0,\"crop_bottom\":0,\"id\":$((i+1))}"
  i=$((i+1))
done
cat > "$C/basic/scenes/Sono.json" <<JSON
{"DesktopAudioDevice1":{"id":"pulse_output_capture","versioned_id":"pulse_output_capture","name":"Desktop Audio",
  "settings":{"device_id":"default"},"mixers":255,"muted":false,"volume":1.0,"enabled":true,"flags":0},
 "current_scene":"$ESC","current_program_scene":"$ESC","name":"Sono",
 "scene_order":[{"name":"$ESC"}],
 "sources":[{"id":"scene","versioned_id":"scene","name":"$ESC","settings":{"items":[$ITEMS],"id_counter":$i}}$FUENTES]}
JSON
pgrep -f "Xvfb $DISP" >/dev/null || { Xvfb $DISP -screen 0 1600x900x24 >/dev/null 2>&1 & sleep 2; }
pulseaudio --check 2>/dev/null || pulseaudio --start --exit-idle-time=-1 >/dev/null 2>&1 || true
PS=$(pactl info | sed -n 's/^Server String: //p')
export PULSE_SERVER="unix:$PS" PULSE_COOKIE="${PULSE_COOKIE:-$HOME/.config/pulse/cookie}"
# musica de prueba: tonos que cambian (graves, medios, agudos) por el escritorio
[ -f /tmp/sn-musica.wav ] || ffmpeg -loglevel error -y -f lavfi -i \
  "aevalsrc=0.25*sin(2*PI*(80+60*sin(2*PI*0.5*t))*t)*abs(sin(2*PI*2*t))+0.12*sin(2*PI*880*t)*abs(sin(2*PI*3*t+1))+0.06*sin(2*PI*(3000+2000*sin(t))*t):s=48000:d=120" /tmp/sn-musica.wav
gcc -O2 -std=gnu11 -o "$H/mpris_falso" "$ROOT/tests/mpris_falso.c" $(pkg-config --cflags --libs gio-2.0)
cat > "$H/run.sh" <<SH
SN_PORTADA="${SN_PORTADA:-$ROOT/tools/guia/portada.jpg}" "$H/mpris_falso" sonatronprueba 25 $((SECS+5)) > "$OUTD/mpris.log" 2>&1 &
paplay /tmp/sn-musica.wav &
cd "$H"
HOME="$H" XDG_CONFIG_HOME="$H/.config" DISPLAY=$DISP timeout $SECS obs --multi --disable-shutdown-check --disable-updater > "$OUTD/obs-stdout.log" 2>&1
kill %1 %2 2>/dev/null
cp "$C"/logs/*.txt "$OUTD/obs.log" 2>/dev/null || true
SH
dbus-run-session -- bash "$H/run.sh" &
echo "$H" > "$OUTD/home.txt"
