#!/usr/bin/env bash
# Sonatron by DarthPoti - compila el plugin para Windows x64 con MinGW-w64
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Uso: OBS_LIBOBS=/ruta/obs-studio/libobs [SMTC_DLL=...] [UI_DLL=...] scripts/build-windows.sh (con makensis hace el instalador)
# sonatron-smtc.dll (lector SMTC, C++/WinRT) se compila aparte con MSVC:
# scripts/build-smtc-windows.cmd. Sin ella el plugin funciona con el plan B.
# sonatron-ui.dll (tarjeta, guia y menu con Qt) tambien va con MSVC:
# scripts/build-ui-windows.cmd; pasala con UI_DLL=/ruta/sonatron-ui.dll
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${OBS_LIBOBS:?Indica OBS_LIBOBS (carpeta libobs del codigo de OBS)}"
: "${OBS_FRONTEND:=$OBS_LIBOBS/../UI/obs-frontend-api}"
CC=${CC:-x86_64-w64-mingw32-gcc}
DLLTOOL=${DLLTOOL:-x86_64-w64-mingw32-dlltool}
VERSION=${VERSION:-1.0.0-beta.1}
OUT="$ROOT/build/windows"
OBJ="$OUT/obj"
rm -rf "$OUT"; mkdir -p "$OBJ" "$OUT/shim"
cat > "$OUT/shim/obsconfig.h" <<'H'
#pragma once
#define OBS_RELEASE_CANDIDATE 0
#define OBS_BETA 0
H
CFLAGS="-O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-missing-braces -Wno-format-truncation -DUNICODE -D_UNICODE \
 -D_WIN32_WINNT=0x0A00 -DSONATRON_VERSION=\"$VERSION\" -I$OUT/shim -I$OBS_LIBOBS -I$OBS_FRONTEND"
for f in "$ROOT"/src/*.c "$ROOT"/src/win/*.c; do
  [ "$(basename "$f")" = "ventanas-vacio.c" ] && continue
  $CC $CFLAGS -c "$f" -o "$OBJ/$(basename "${f%.c}").o"
done
LDFLAGS="-shared -static-libgcc -Wl,--enable-stdcall-fixup"
LIBS="-Wl,-Bstatic -lwinpthread -Wl,-Bdynamic -lwinhttp -lbcrypt -lshell32 -lole32 -loleaut32 -luuid -luser32 -lkernel32 -lws2_32 -lm"
# 1) enlazar sin libobs para saber que funciones vienen de obs.dll
set +e
$CC $LDFLAGS -o "$OUT/tmp.dll" "$OBJ"/*.o $LIBS 2> "$OUT/undef.log"
set -e
grep -o "undefined reference to \`[^']*'" "$OUT/undef.log" | sed "s/undefined reference to \`//; s/'$//" | sort -u > "$OUT/undef.txt"
{ echo "LIBRARY obs.dll"; echo "EXPORTS"; grep -v '^obs_frontend_' "$OUT/undef.txt"; } > "$OUT/obs.def"
{ echo "LIBRARY obs-frontend-api.dll"; echo "EXPORTS"; grep '^obs_frontend_' "$OUT/undef.txt" || true; } > "$OUT/obs-frontend-api.def"
# Seguridad: una funcion del sistema tomada como de OBS impide cargar el plugin
if grep -E "^(__imp_|__WSA|WSA|WinHttp|__iso_volatile|_Interlocked|os_fopen$|os_stat$|os_fstat$|pthread_|clock_gettime)" "$OUT/obs.def"; then
  echo "ERROR: funciones del sistema tomadas como de obs.dll" >&2
  exit 1
fi
echo "Funciones de libobs usadas: $(($(wc -l < "$OUT/obs.def") - 2)); de la interfaz: $(($(wc -l < "$OUT/obs-frontend-api.def") - 2))"
$DLLTOOL -d "$OUT/obs.def" -l "$OUT/libobs.dll.a" -D obs.dll
$DLLTOOL -d "$OUT/obs-frontend-api.def" -l "$OUT/libobs-frontend-api.dll.a" -D obs-frontend-api.dll
$CC $LDFLAGS -o "$OUT/sonatron.dll" "$OBJ"/*.o "$OUT/libobs.dll.a" "$OUT/libobs-frontend-api.dll.a" $LIBS
rm -f "$OUT/tmp.dll"
x86_64-w64-mingw32-objdump -p "$OUT/sonatron.dll" | grep "DLL Name" || true

PKG="$OUT/Sonatron-$VERSION-windows-x64"
# paquete para el instalador (plantilla comun CodePoti): obs-plugins\64bit + data\obs-plugins\sonatron
PKGI="$OUT/paquete"
mkdir -p "$PKGI/obs-plugins/64bit" "$PKGI/data/obs-plugins/sonatron"
cp "$OUT/sonatron.dll" "$PKGI/obs-plugins/64bit/"
if [ -n "${SMTC_DLL:-}" ] && [ -f "$SMTC_DLL" ]; then
  cp "$SMTC_DLL" "$PKGI/obs-plugins/64bit/"
else
  echo "AVISO: sin sonatron-smtc.dll (solo plan B por ventanas)"
fi
cp -r "$ROOT/data/." "$PKGI/data/obs-plugins/sonatron/"
rm -f "$PKGI/data/obs-plugins/sonatron/sonatron-mr.pl"
if [ -n "${UI_DLL:-}" ] && [ -f "$UI_DLL" ]; then
  # el plugin la busca con obs_module_file: en la carpeta data
  cp "$UI_DLL" "$PKGI/data/obs-plugins/sonatron/sonatron-ui.dll"
else
  echo "AVISO: sin sonatron-ui.dll (la tarjeta no se dibuja)"
fi
cp "$ROOT/LICENSE" "$PKGI/"
mkdir -p "$PKG"
EXE="Sonatron-$VERSION-windows-x64-instalador.exe"
if command -v makensis >/dev/null; then
  makensis -V2 -DVERSION="$VERSION" -DVIVERSION="${VIVER:-1.0.0.0}" -DPKG="$PKGI" -DOUTFILE="$PKG/$EXE" "$ROOT/installer/sonatron.nsi"
else
  echo "AVISO: sin makensis no hay instalador"
fi
cat > "$PKG/LEEME-PRIMERO.txt" <<TXT
Sonatron by DarthPoti $VERSION - Windows 10/11, OBS 33 o posterior
(prueba sin publicar; hecho con ayuda de IA)

1. Cierra OBS.
2. Haz doble clic en $EXE y sigue los pasos.
   Lo deja en C:\ProgramData\obs-studio\plugins\sonatron (la carpeta de OBS 33)
   y quita cualquier copia anterior que hubieras puesto a mano.
   Si Windows avisa con "Windows protegio su PC": Mas informacion > Ejecutar de todas formas
   (sale porque el instalador aun no esta firmado).
3. Abre OBS: sale la guia. Herramientas > CodePoti > Sonatron >
   "Anadir la tarjeta a la escena".
4. Pon musica en cualquier app (Spotify, YouTube en el navegador, VLC...).
5. Diseno, colores y visualizador: doble clic en la fuente o
   Herramientas > CodePoti > Sonatron > "Cambiar diseno y colores".

Atajos: Ajustes > Atajos > "Sonatron: pausa / seguir", "siguiente", "anterior".
Desinstalar: Configuracion de Windows > Aplicaciones > "Sonatron by DarthPoti".
TXT
(cd "$OUT" && rm -f "$(basename "$PKG").zip" && zip -qr "$(basename "$PKG").zip" "$(basename "$PKG")")
echo "Listo: $PKG.zip"
