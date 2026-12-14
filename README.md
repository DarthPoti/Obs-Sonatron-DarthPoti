<p align="center"><img src="assets/sonatron-social-1280x640.png" alt="Sonatron by DarthPoti" width="720"></p>

# Sonatron by DarthPoti

Plugin de OBS Studio que enseña en tu directo **la música que suena en tu PC**, venga de la app que venga (Spotify, Apple Music, iTunes, YouTube o YouTube Music en el navegador, VLC, foobar2000, Winamp, AIMP, TIDAL, Deezer...), con su portada, un visualizador que se mueve con la música y controles sin salir de OBS.

Autor: **DarthPoti** · Licencia GPL-3.0-or-later · Windows 10/11, macOS 11 o posterior y Linux · OBS 30 o posterior (Windows: OBS 33 o posterior).

## Qué hace

- **Tarjeta «Música sonando»** con 7 diseños (Barra, Tarjeta, Vinilo girando, Mini, Vertical, Holo y Solo texto), 6 temas de color más uno propio, 4 tipos de letra, tamaño de 40 a 300 % y animaciones de entrada.
- **Visualizador** de barras u otras formas que se mueve con el audio de OBS (Audio del escritorio o la fuente que elijas), con sus propios colores y tres niveles de movimiento.
- **Cualquier app de música**:
  - **Windows**: controles multimedia del sistema (SMTC), iTunes (sin volver a abrirlo al cerrarlo) y, para los reproductores que no avisan a Windows, plan B por título de ventana con patrones editables.
  - **macOS**: «Now Playing» del sistema (también en macOS 15.4 o posterior).
  - **Linux**: MPRIS por D-Bus, sin instalar nada (también Apple Music en el navegador y Cider).
  - **Archivo de texto**: para programas de radio u otros que escriben la canción en un .txt.
- Historial de canciones del directo, aviso si suena música que puede tener derechos (DMCA) y atajos de teclado (pausa / siguiente / anterior).
- Todo en **Herramientas › CodePoti › Sonatron**: añadir la tarjeta a la escena, cambiar diseño y colores, guía de uso y actualizaciones.
- Guía con imágenes al instalar y al actualizar, en español e inglés.
- Ligero: dibuja en un hilo propio (0,2-2,3 ms por fotograma), solo trabaja cuando cambia algo y nunca bloquea OBS.

## Instalación

Descarga la última versión en [Releases](https://github.com/DarthPoti/Obs-Sonatron-DarthPoti/releases/latest).

- **Windows**: cierra OBS y ejecuta `Sonatron-<versión>-windows-x64-instalador.exe` (también viene dentro del zip de Windows). Se instala en `C:\ProgramData\obs-studio\plugins\sonatron\`. Si Windows avisa con «Windows protegió su PC», pulsa *Más información › Ejecutar de todas formas* (el instalador aún no está firmado). Para desinstalarlo: Configuración › Aplicaciones › «Sonatron by DarthPoti».
- **macOS**: descomprime el zip de Mac y abre `instalar.command` (si macOS lo bloquea, sigue los pasos de `LEEME-PRIMERO.txt`).
- **Linux**: descomprime el `.tar.gz` y ejecuta `instalar.sh`.

Después, en OBS: **Herramientas › CodePoti › Sonatron › Añadir la tarjeta a la escena** y pon música. Diseño, colores y visualizador: doble clic en la fuente o **Cambiar diseño y colores**.

## Actualizaciones

Al abrir OBS, Sonatron mira si hay una versión nueva (se puede desactivar en el menú). En Windows descarga el instalador, comprueba su huella SHA-256 y lo abre; en Mac y Linux abre la página de descarga.

## English

Sonatron shows **the music playing on your computer** in your OBS stream, from any app (Spotify, Apple Music, iTunes, browser players, VLC and more), with cover art, an audio visualizer and 7 card designs. Install it from [Releases](https://github.com/DarthPoti/Obs-Sonatron-DarthPoti/releases/latest) (Windows installer, macOS zip, Linux tar.gz), then use **Tools › CodePoti › Sonatron › Add the card to the scene**.

## Uso de IA

Código hecho con ayuda de IA (Claude) y revisado por DarthPoti. Lo decimos siempre, sin esconderlo.
