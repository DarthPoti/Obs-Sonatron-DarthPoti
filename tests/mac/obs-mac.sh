#!/usr/bin/env bash
# Sonatron by DarthPoti - abre OBS 33 de verdad en macOS (nube) con tres
# tarjetas Sonatron, saca una captura de pantalla y copia el registro.
# Uso: tests/mac/obs-mac.sh ruta/sonatron.plugin carpeta_salida
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
set -uo pipefail
PLUG="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
OUTD="$(mkdir -p "$2" && cd "$2" && pwd)"
V=${OBS_WIN:-33.0.1}
URL=$(curl -fsSL "https://api.github.com/repos/obsproject/obs-studio/releases/tags/$V" | python3 -c "import json,sys;print([a['browser_download_url'] for a in json.load(sys.stdin)['assets'] if a['name'].endswith('macOS-Apple.dmg')][0])")
curl -fsSL -o /tmp/obs.dmg "$URL"
hdiutil attach -nobrowse -quiet /tmp/obs.dmg -mountpoint /tmp/obsdmg
cp -R /tmp/obsdmg/OBS.app /tmp/OBS.app
hdiutil detach -quiet /tmp/obsdmg
C="$HOME/Library/Application Support/obs-studio"
mkdir -p "$C/plugins" "$C/basic/scenes" "$C/basic/profiles/Sono" "$C/plugin_config/sonatron"
rm -rf "$C/plugins/sonatron.plugin"; cp -R "$PLUG" "$C/plugins/"
echo '{"guia_version":"1.0.0-beta.1"}' > "$C/plugin_config/sonatron/estado.json"
INI="[General]
FirstRun=true
LastVersion=553648129
Language=es-ES
EnableAutoUpdates=false
MacOSPermissionsDialogLastShown=1
[Basic]
Profile=Sono
ProfileDir=Sono
SceneCollection=Sono
SceneCollectionFile=Sono"
echo "$INI" > "$C/global.ini"; echo "$INI" > "$C/user.ini"
printf '[General]\nName=Sono\n[Video]\nBaseCX=1920\nBaseCY=1080\nOutputCX=1280\nOutputCY=720\n' > "$C/basic/profiles/Sono/basic.ini"
it() { echo "{\"name\":\"$1\",\"visible\":true,\"locked\":false,\"rot\":0.0,\"pos\":{\"x\":$2,\"y\":$3},\"scale\":{\"x\":1.0,\"y\":1.0},\"align\":5,\"bounds_type\":0,\"bounds_align\":0,\"bounds\":{\"x\":0.0,\"y\":0.0},\"crop_left\":0,\"crop_top\":0,\"crop_right\":0,\"crop_bottom\":0,\"id\":$4}"; }
cat > "$C/basic/scenes/Sono.json" <<JSON
{"current_scene":"Juego","current_program_scene":"Juego","name":"Sono","scene_order":[{"name":"Juego"}],
 "sources":[{"id":"scene","versioned_id":"scene","name":"Juego","settings":{"items":[$(it "Sonatron 0" 60 60 1),$(it "Sonatron 1" 1000 60 2),$(it "Sonatron 2" 60 600 3)],"id_counter":3}},
  {"id":"sonatron_fuente","versioned_id":"sonatron_fuente","name":"Sonatron 0","settings":{"diseno":1}},
  {"id":"sonatron_fuente","versioned_id":"sonatron_fuente","name":"Sonatron 1","settings":{"diseno":2,"vis":4,"vis_color":1}},
  {"id":"sonatron_fuente","versioned_id":"sonatron_fuente","name":"Sonatron 2","settings":{"diseno":5,"vis":2,"movimiento":2}}]}
JSON
# algo sonando en el Now Playing del Mac
[ -x ./reproductor_mac ] && [ -f tono.wav ] && { ./reproductor_mac tono.wav 20 90 > "$OUTD/reproductor.txt" 2>&1 & }
/tmp/OBS.app/Contents/MacOS/OBS --multi --disable-updater --disable-shutdown-check > "$OUTD/obs-stdout.txt" 2>&1 &
P=$!
sleep 35
screencapture -x "$OUTD/obs-1.png"
sleep 1
screencapture -x "$OUTD/obs-2.png"
osascript -e 'tell application "OBS" to quit' 2>/dev/null || kill $P
sleep 10; kill -9 $P 2>/dev/null
L=$(ls -t "$C/logs/"*.txt 2>/dev/null | head -1)
[ -n "$L" ] && { cp "$L" "$OUTD/obs.log"; grep -E "Sonatron|sonatron|memory leaks" "$L"; } || echo "sin registro de OBS"
true
