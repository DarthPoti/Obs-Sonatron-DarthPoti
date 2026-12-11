# Sonatron by DarthPoti · Fase 0 (prueba técnica)

Fecha: 11 de diciembre de 2026. Versión: 0.0.0-fase0 (sin publicar).

Autor: DarthPoti. Declaración: código hecho con ayuda de IA (Claude) y revisado por DarthPoti.

Hecho desde cero. No lleva código de otros plugins (ni de Music Now Playing, ni de Tuna, ni de mediaremote-adapter): solo usa lo que ofrecen Windows, macOS, Linux y OBS.

## Qué hay

- **Núcleo común** (`src/nucleo.c`, sin OBS):
  - Lleva la lista de reproductores que se ven y elige qué mostrar. Gana el que haya empezado a sonar el último. El sistema (SMTC, Now Playing o MPRIS) va antes que el plan B por ventanas, y este antes que el archivo de texto.
  - Entre canciones, algunos reproductores pasan un momento por «parado», así que no se oculta si dura menos de 2 s. En pausa, la tarjeta se oculta a los 8 s, o se queda si eliges «mostrar en pausa».
  - Filtros «solo estas apps» e «ignorar estas apps», por ejemplo para que no salga un vídeo de YouTube que no es música.
  - **Historial del directo**: una canción cuenta si suena al menos 10 s. Si vuelve a mostrarse la misma (tras una pausa o tras otra app), no se apunta otra vez. Al acabar el directo se guarda en `plugin_config/sonatron/historial/AAAA-MM-DD_HH-MM.txt` con la hora de cada canción.
  - **Aviso DMCA**: las apps con música comercial (Spotify, Apple Music, TIDAL, Deezer, Amazon Music, YouTube Music, SoundCloud...) salen como «puede tener derechos». Hay una lista de apps seguras editable (Pretzel viene de serie). En la fase 0 el aviso va al registro. En la fase 1 irá al panel, nunca al directo.
  - **Patrones** propios para los títulos de ventana y el archivo: `{artista} - {titulo} - Winamp{*}`. Se escriben a mano, sin expresiones regulares.
  - Formato del texto: `{artista} - {titulo}`, `{titulo} · {app}`... Si falta un campo, se quita su separador.
- **Windows 10/11**:
  - `sonatron-smtc.dll` se compila con MSVC (C++/WinRT) y lee los controles multimedia de Windows (SMTC) por eventos, en un hilo propio. Trae título, artista, álbum, estado, posición, portada y botones (pausa, siguiente, anterior, ir a). El plugin se compila con MinGW y carga esta DLL. Si falta, sigue funcionando con el plan B.
  - **Plan B por título de ventana**, cada 2 s, para VLC 3, foobar2000, Winamp, MusicBee, AIMP, MPC-HC/BE, PotPlayer y Spotify. También admite patrones propios (`programa.exe;patron;Nombre`). Sus botones van por `WM_APPCOMMAND`.
- **macOS 11 o posterior, también 15.4+ y 26**: el ayudante `sonatron-mr.dylib` se carga dentro de `/usr/bin/perl`, un programa del sistema al que macOS sí deja leer «Now Playing». Manda una línea JSON por cada cambio, con la portada en base64 solo cuando cambia, y recibe las órdenes por su entrada. Si OBS se cierra, su entrada se cierra y el ayudante sale solo. Si el ayudante se cae, el plugin lo vuelve a abrir esperando un poco más cada vez.
- **Linux**: MPRIS por D-Bus directo (GDBus), sin `playerctl`. Funciona por señales (PropertiesChanged y Seeked) y corrige la posición cada 10 s mientras suena. Ignora `playerctld`, que repite al reproductor activo, y los nombres duplicados de VLC (`vlc` y `vlc.instanceNNN`).
- **Archivo de texto**, en los tres sistemas: mira la fecha del archivo cada segundo y solo lo lee si cambia. Entiende UTF-8, UTF-16 y Windows-1252, y XML con `<Title>` y `<Artist>`. Puede ocultar la canción tras N minutos sin cambios. Si una carpeta de red se cuelga, no espera más de 1,5 s.
- **Fuente de prueba «Sonatron · Música sonando»**: portada, título, artista · app, barra de progreso que avanza sola y franja roja y azul. Aparece y desaparece en 250 ms. Los diseños gama Tron llegan en la fase 1 (Patricia).
- **Atajos**: «Sonatron: pausa / seguir», «siguiente» y «anterior».
- **`cancion.txt`** en la carpeta de ajustes, para quien quiera usar una fuente de texto normal.
- Ajustes de la fase 0 en `plugin_config/sonatron/sonatron.json`. El panel llega en la fase 1.

## Pruebas (CI en los tres sistemas, todo en verde)

| Prueba | Resultado |
| --- | --- |
| Núcleo (elección, filtros, pausas, historial, DMCA, patrones, formato), con ASan | 45 de 45 |
| Archivo de texto (UTF-16, 1252, XML, patrón, archivo de verdad cambiando), con ASan | 10 de 10 |
| **Linux**, reproductor MPRIS falso (5 canciones) | Todas vistas. Los 5 botones llegan (Next, PlayPause ×2, Previous, SetPosition) |
| **Linux, VLC de verdad** (`cvlc --control dbus`) | Las 2 canciones, la portada del MP3 (file://) y los botones |
| **Linux, OBS de verdad** (libobs + texto freetype2 + Xvfb) | Fuente creada, 4 canciones anunciadas, 3 capturas, cierre de OBS en 76 ms |
| **Windows (Windows Server 2025, CI)**, reproductor que se anuncia en SMTC como cualquier app de escritorio | Todas las canciones, **portada (datos)** y botones: Next, Pause, Play y Previous llegan al reproductor |
| **Windows**, plan B con un «vlc.exe» falso | Las 2 canciones del título. `WM_APPCOMMAND` de pausa y siguiente llega a la ventana |
| **Windows**, carga con la obs.dll de **OBS 33.0.1** | `sonatron.dll` y `sonatron-smtc.dll` cargan |
| **macOS 26.7.3 (CI)**, reproductor con MPNowPlayingInfoCenter | **El ayudante dentro de perl lee «Now Playing» en macOS 26**: canciones, portada y botones (next y toggle ×2 llegan) |
| Cliente del ayudante de Mac con ayudante falso (en Linux) | OK |

### Consumo

| | CPU |
| --- | --- |
| Lector solo, Linux (20 s, canción nueva cada 3 s) | 0,09 % de un núcleo, 5 MB |
| Lector solo, Windows SMTC (22 s) | 0,36 % de un núcleo |
| Lector solo, macOS (20 s) | 0,04 % de un núcleo |
| Plan B de ventanas, Windows | 0,00 % |
| OBS completo con la fuente de Sonatron frente a OBS con una fuente de texto normal (30 s, render por CPU) | **6,1 % frente a 8,5 %**: Sonatron entero gasta menos que una fuente de texto normal |
| Parar el lector | 0-110 ms |

## Hallazgos

1. **macOS 15.4+ y 26**: el método de cargar nuestro ayudante dentro de `/usr/bin/perl` funciona en macOS 26.7.3. Es el riesgo que esperábamos y queda resuelto por ahora. Si Apple lo cierra, quedan el archivo de texto y, en la fase 1, AppleScript para Spotify y Música.
2. **OBS 33 en Windows no exporta `gs_image_file4_*`** (ahora se llaman `gs_image_file_ex_*`). Un plugin que las use **no carga**: error 127. Sonatron usa `gs_create_texture_file_data` y `gs_texture_create`, que sí están. **Hay que avisar al resto de la gama Tron**: cualquier plugin que cargue imágenes con `gs_image_file*` fallará en OBS 33 para Windows.
3. VLC publica dos nombres MPRIS a la vez. Sin el arreglo, la tarjeta parpadeaba entre los dos.
4. Algunos reproductores pasan un instante por «parado» al cambiar de canción. Sin el margen de 2 s, la tarjeta se ocultaba un momento.
5. En la prueba de Windows, PowerShell pasa los argumentos en ANSI. Solo afecta a la prueba, no al plugin.
6. OBS crea una fuente «perdida» si pides un tipo que no existe, como el texto de Windows en Linux. Hay que comprobar que el tipo existe antes de crearla.

## Normas de la gama Tron que ya cumple

- Nada de `os_atomic_*` ni `os_fopen` con MinGW. Se comprueba al compilar: si una función del sistema se toma como de obs.dll, la compilación falla.
- Nunca se llama a OBS con un candado propio cogido. El núcleo avisa al plugin fuera de su candado.
- El módulo y `sonatron-smtc.dll` quedan fijados en memoria. Al cerrar, cada lector espera como mucho entre 1 y 1,5 s y, si no acaba, se suelta. El trabajador que baja portadas no se espera.
- En el hilo gráfico no se lee el disco ni la red: la portada se decodifica en el trabajador y en el hilo gráfico solo se sube.

## Lo que falta probar (Poti)

- Windows 10/11 de verdad con OBS 33: Spotify, YouTube en Chrome/Edge/Firefox, Reproductor multimedia, VLC (plan B) y AIMP o foobar2000 si los usa.
- Mac de verdad: Spotify, Música y Safari o Chrome.
- Los atajos de teclado y el historial al acabar un directo.

## Fase 1 (propuesta)

Diseños gama Tron de la tarjeta (Patricia), panel acoplable «Música» con controles, lista de apps y filtros, aviso DMCA en el panel, historial con botón «copiar para la descripción del VOD», menú Herramientas › CodePoti › Sonatron, guía inicial con imágenes, instalador común (ProgramData), logo SONA + TRON azul, `!cancion` con TotalChatron, alta en CodePoti Suite y AppleScript como plan B en Mac.

## Añadido 2026-12-11: Apple Music en Windows, Mac y Linux

| Dónde | Cómo lo lee Sonatron | Probado |
|---|---|---|
| Windows, app **Apple Music** (Microsoft Store) | SMTC, como Spotify. Apple manda «Artista — Álbum» junto en el campo artista: Sonatron lo separa. | CI: reproductor que se presenta como Apple Music → artista y álbum separados, botón Siguiente OK |
| Windows, **iTunes** | iTunes no avisa a Windows: lector nuevo por su interfaz COM (`src/win/lector-itunes.c`), solo con la ventana de iTunes abierta (nunca abre iTunes). Canción, álbum, portada, posición y botones. | CI: iTunes falso COM → canciones, pausa/sigue y siguiente OK (0,9 % CPU con el falso) |
| Windows/Linux, web **music.apple.com** | El navegador (Chrome, Edge, Firefox) lo pasa a SMTC / MPRIS. | Igual que YouTube en el navegador; sin probar con la web de Apple (pide cuenta) |
| Linux, **Cider** y **Sidra** (clientes no oficiales) | MPRIS propio de cada app. | Igual que VLC/MPRIS; nombre reconocido |
| Mac, app Música | Now Playing (ya estaba) | CI macOS 26 |

Todas cuentan como «con derechos» para el aviso DMCA.
