#!/usr/bin/env bash
# Sonatron by DarthPoti - compila el plugin para Linux x86_64
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Requiere: gcc, g++, libobs-dev, libcurl4-openssl-dev, libglib2.0-dev, qt6-base-dev
# Uso: [VERSION=1.0.0] scripts/build-linux.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION=${VERSION:-1.0.0}
OBS_INC=${OBS_INC:-/usr/include/obs}
OUT="$ROOT/build/linux"
NAME="Sonatron-$VERSION-linux-x86_64"
PKG="$OUT/$NAME"
rm -rf "$OUT"; mkdir -p "$PKG/sonatron/bin/64bit" "$PKG/sonatron/data" "$OUT/obj"
GIO="$(pkg-config --cflags gio-2.0)"
for f in "$ROOT"/src/*.c "$ROOT"/src/linux/*.c; do
  case "$(basename "$f")" in ventanas-vacio.c) ;; esac
  gcc -fPIC -O2 -std=gnu11 -Wall -Wno-unused-parameter -fvisibility=hidden \
    -DSONATRON_VERSION="\"$VERSION\"" -DSN_UPDATER_POSIX $GIO -I"$OBS_INC" -c "$f" -o "$OUT/obj/$(basename "${f%.c}").o"
done
QT="$(pkg-config --cflags Qt6Widgets)"
for f in "$ROOT"/src/*.cpp; do
  g++ -c -fPIC -O2 -std=c++17 -Wall -fvisibility=hidden -I"$OBS_INC" $QT "$f" -o "$OUT/obj/$(basename "$f").o"
done
g++ -shared "$OUT"/obj/*.o -o "$PKG/sonatron/bin/64bit/sonatron.so" \
  -lobs -lobs-frontend-api -lcurl -lm -lpthread -ldl $(pkg-config --libs gio-2.0) $(pkg-config --libs Qt6Widgets)
cp -r "$ROOT/data/locale" "$ROOT/data/fonts" "$PKG/sonatron/data/"
[ -d "$ROOT/data/guia" ] && cp -r "$ROOT/data/guia" "$PKG/sonatron/data/"
cp "$ROOT/LICENSE" "$ROOT/README.md" "$PKG/"
cat > "$PKG/instalar.sh" <<'SH'
#!/usr/bin/env bash
# Sonatron by DarthPoti - instala el plugin para tu usuario
set -e
DEST="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio/plugins"
if [ -d "$HOME/.var/app/com.obsproject.Studio" ]; then
  echo "OBS Flatpak detectado: copiando también a su carpeta."
  FP="$HOME/.var/app/com.obsproject.Studio/config/obs-studio/plugins"
  mkdir -p "$FP"; rm -rf "$FP/sonatron"; cp -r "$(dirname "$0")/sonatron" "$FP/"
  echo "Para que el Flatpak vea a los reproductores, ejecuta una vez:"
  echo "  flatpak override --user --talk-name=org.mpris.MediaPlayer2.* com.obsproject.Studio"
fi
mkdir -p "$DEST"
rm -rf "$DEST/sonatron"
cp -r "$(dirname "$0")/sonatron" "$DEST/"
echo "Sonatron instalado en $DEST/sonatron. Abre OBS y añade la fuente «Sonatron · Música sonando»."
SH
chmod +x "$PKG/instalar.sh"
(cd "$OUT" && tar czf "$NAME.tar.gz" "$NAME")
echo "Listo: $OUT/$NAME.tar.gz"
