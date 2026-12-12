#!/usr/bin/env bash
# Sonatron by DarthPoti - prueba con OBS de verdad (ventana, Xvfb): tarjetas
# de los 7 diseños con el visualizador moviendose con audio real, menu
# CodePoti › Sonatron, propiedades (cambio de diseño en vivo), guia, consumo
# y cierre limpio (Ctrl+Q, 0 fugas).
# Uso: tests/obs-gui.sh carpeta_salida
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUTD="$(mkdir -p "$1" && cd "$1" && pwd)"
export DISP=${DISP:-:97} DISPLAY=${DISP:-:97}
fallos=0
mal() { echo "FALLO: $*"; fallos=$((fallos+1)); }
foto() { import -window root "$OUTD/$1.png"; }
log_de() { cat "$(cat "$1/home.txt")"/.config/obs-studio/logs/*.txt 2>/dev/null; }
pid_obs() { pgrep -n -x obs; }
cpu_obs() { # segundos -> % de un nucleo
  local p t0 t1; p=$(pid_obs); [ -z "$p" ] && { echo 0; return; }
  t0=$(awk '{print $14+$15}' /proc/$p/stat); sleep "$1"; t1=$(awk '{print $14+$15}' /proc/$p/stat)
  echo "scale=1; ($t1-$t0)*100/$(getconf CLK_TCK)/$1" | bc
}
cerrar() { xdotool mousemove 600 200 click 1; sleep 0.5; xdotool key ctrl+q; sleep 8; }

echo "=== 1. Los 7 diseños con audio de verdad (2 tandas)"
"$ROOT/tests/obs-demo.sh" es-ES "$OUTD/a" 45 '{"diseno":1}' '{"diseno":2,"vis":4,"vis_color":1}' '{"diseno":0,"tema":1}' '{"diseno":5,"vis":2,"movimiento":2}'
sleep 16; foto disenos-1; sleep 0.3; foto disenos-1b
cmp -s "$OUTD/disenos-1.png" "$OUTD/disenos-1b.png" && mal "el visualizador no se mueve (dos capturas iguales)"
xdotool mousemove 493 12 click 1; sleep 1; xdotool mousemove 520 41; sleep 1; xdotool mousemove 745 41; sleep 1.5; foto menu
xdotool key Escape Escape Escape; sleep 1
cerrar
L=$(log_de "$OUTD/a")
echo "$L" | grep -q "visualizador escuchando" || mal "el visualizador no escucha el audio"
echo "$L" | grep -q "\[Sonatron\] descargado" || mal "cierre sin descargar"
echo "$L" | grep -q "Number of memory leaks: 0" || mal "fugas de memoria al cerrar"
echo "$L" | grep -E "Sonatron\]|memory leaks" | tail -4

"$ROOT/tests/obs-demo.sh" en-US "$OUTD/b" 40 '{"diseno":3,"vis":3,"vis_color":2}' '{"diseno":4,"tema":2}' '{"diseno":6,"vis":1}' '{"diseno":1,"tema":5,"c_fondo":4281075736,"c_acento":4278239231}'
sleep 16; foto disenos-2-en
cerrar

echo "=== 2. Propiedades: cambio de diseño en vivo"
"$ROOT/tests/obs-demo.sh" es-ES "$OUTD/c" 45 '{"diseno":1}'
sleep 16; xdotool mousemove 287 522 click --repeat 2 --delay 100 1; sleep 3; foto propiedades
xdotool mousemove 600 468 click 1; sleep 1; xdotool key Down Down Return; sleep 3; foto propiedades-vinilo
xdotool mousemove 870 450; for i in 1 2 3 4 5 6 7 8; do xdotool click 5; done; sleep 1; foto propiedades-abajo
xdotool mousemove 715 585 click 1; sleep 2
cerrar
L=$(log_de "$OUTD/c")
echo "$L" | grep -q "Number of memory leaks: 0" || mal "fugas tras cambiar el diseño"

echo "=== 3. Guia (primera vez)"
GUIA=1 "$ROOT/tests/obs-demo.sh" es-ES "$OUTD/d" 30 '{"diseno":2}'
sleep 15; foto guia-1; xdotool mousemove 756 585 click 1; sleep 1; xdotool click 1; sleep 1; foto guia-3
sleep 20

echo "=== 4. Consumo de OBS: sin Sonatron frente a tarjeta con visualizador (20 s)"
"$ROOT/tests/obs-demo.sh" es-ES "$OUTD/e" 40
sleep 15; SIN=$(cpu_obs 20); sleep 8
"$ROOT/tests/obs-demo.sh" es-ES "$OUTD/f" 40 '{"diseno":1,"vis":1}'
sleep 15; CON=$(cpu_obs 20); sleep 8
echo "CPU OBS sin Sonatron: $SIN % · con tarjeta y visualizador: $CON %" | tee "$OUTD/consumo.txt"

echo; echo "pruebas fallidas: $fallos"
exit $fallos
