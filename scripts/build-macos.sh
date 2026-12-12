#!/usr/bin/env bash
# Sonatron by DarthPoti - compila el plugin para macOS (Apple Silicon e Intel)
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Ejecutar en macOS con Xcode Command Line Tools.
# Uso: OBS_SRC=/ruta/obs-studio QT_DIR=/ruta/qt6-obs-deps [VERSION=1.0.0-beta.1] scripts/build-macos.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${OBS_SRC:?Indica OBS_SRC (codigo de OBS Studio)}"
VERSION=${VERSION:-1.0.0-beta.1}
OUT="$ROOT/build/macos"
NAME="Sonatron-$VERSION-macos"
BUNDLE="$OUT/$NAME/sonatron.plugin"
rm -rf "$OUT"; mkdir -p "$OUT/shim" "$OUT/obj" "$BUNDLE/Contents/MacOS" "$BUNDLE/Contents/Resources"
cat > "$OUT/shim/obsconfig.h" <<'H'
#pragma once
#define OBS_RELEASE_CANDIDATE 0
#define OBS_BETA 0
H
ARCH="-arch arm64 -arch x86_64 -mmacosx-version-min=11.0"
if [ -n "${QT_DIR:-}" ] && [ -d "$QT_DIR/lib/QtWidgets.framework" ]; then
  # tarjeta, guia y menu: cabeceras del Qt de obs-deps; los simbolos de Qt los
  # pone OBS al cargar el plugin (-undefined dynamic_lookup)
  QF="$QT_DIR/lib"
  for f in raster-qt guide-qt; do
    clang++ $ARCH -O2 -std=c++17 -fPIC -Wall -fvisibility=hidden -DQT_NO_DEBUG \
      -F"$QF" -I"$QF/QtCore.framework/Headers" -I"$QF/QtGui.framework/Headers" -I"$QF/QtWidgets.framework/Headers" \
      -I"$OBS_SRC/libobs" -c "$ROOT/src/$f.cpp" -o "$OUT/obj/$f.o"
  done
else
  echo "ERROR: falta QT_DIR (Qt6 de obs-deps): sin el no se puede dibujar la tarjeta" >&2
  exit 1
fi
for f in "$ROOT"/src/*.c "$ROOT"/src/mac/*.c; do
  clang $ARCH -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-missing-braces \
    -DSONATRON_VERSION="\"$VERSION\"" \
    -I"$OUT/shim" -I"$OBS_SRC/libobs" -I"$OBS_SRC/UI/obs-frontend-api" \
    -c "$f" -o "$OUT/obj/$(basename "${f%.c}").o"
done
clang++ $ARCH "$OUT"/obj/*.o -bundle -undefined dynamic_lookup -lcurl -o "$BUNDLE/Contents/MacOS/sonatron"
# ayudante de Now Playing (se carga dentro de /usr/bin/perl)
clang $ARCH -O2 -fobjc-arc -dynamiclib -framework Foundation -framework AppKit \
  "$ROOT/src/mac/sonatron-mr.m" -o "$BUNDLE/Contents/Resources/sonatron-mr.dylib"
cp -r "$ROOT/data/." "$BUNDLE/Contents/Resources/"
cat > "$BUNDLE/Contents/Info.plist" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>sonatron</string>
  <key>CFBundleIdentifier</key><string>com.darthpoti.sonatron</string>
  <key>CFBundleExecutable</key><string>sonatron</string>
  <key>CFBundlePackageType</key><string>BNDL</string>
  <key>CFBundleShortVersionString</key><string>$VERSION</string>
  <key>CFBundleVersion</key><string>$VERSION</string>
  <key>NSHumanReadableCopyright</key><string>Copyright (C) 2026 DarthPoti - GPL-3.0-or-later</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
</dict></plist>
PL
# firma local (sin cuenta de Apple Developer): necesaria para cargar en Apple Silicon
codesign --force --sign - "$BUNDLE/Contents/Resources/sonatron-mr.dylib"
codesign --force --deep --sign - "$BUNDLE"
cp "$ROOT/LICENSE" "$ROOT/README.md" "$OUT/$NAME/"
cat > "$OUT/$NAME/instalar.command" <<'SH'
#!/bin/bash
# Sonatron by DarthPoti - instala el plugin para tu usuario (doble clic)
set -e
cd "$(dirname "$0")"
DEST="$HOME/Library/Application Support/obs-studio/plugins"
mkdir -p "$DEST"
rm -rf "$DEST/sonatron.plugin"
cp -R sonatron.plugin "$DEST/"
xattr -r -d com.apple.quarantine "$DEST/sonatron.plugin" 2>/dev/null || true
echo "Sonatron instalado. Abre OBS y añade la fuente «Sonatron · Música sonando»."
SH
chmod +x "$OUT/$NAME/instalar.command"
cat > "$OUT/$NAME/LEEME-PRIMERO.txt" <<'TXT'
Sonatron by DarthPoti - instalacion en Mac (1.0.0-beta.1, prueba)

1. Cierra OBS.
2. Haz doble clic en instalar.command.

Si macOS dice que no se puede abrir y ofrece "Trasladar a la papelera":
(pasa porque el plugin aun no esta firmado con un certificado de pago de Apple)
  a. Pulsa "Hecho" (no lo mandes a la papelera).
  b. Abre Ajustes del Sistema > Privacidad y seguridad, baja hasta el final
     y pulsa "Abrir igualmente" junto al aviso de instalar.command.
  c. Vuelve a hacer doble clic en instalar.command y pulsa "Abrir".

Despues: en OBS, Herramientas > CodePoti > Sonatron > Anadir la tarjeta a la
escena, y pon musica en cualquier app (Spotify, Musica, Safari, Chrome...).
Diseno, colores y visualizador: doble clic en la fuente o
Herramientas > CodePoti > Sonatron > Cambiar diseno y colores.
TXT
(cd "$OUT" && ditto -c -k --keepParent "$NAME" "$NAME.zip")
echo "Listo: $OUT/$NAME.zip"
