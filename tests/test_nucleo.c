/* Sonatron by DarthPoti - pruebas del nucleo (sin OBS)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "../src/nucleo.h"
#include <stdio.h>
#include <string.h>

void sn_reloj_falso(uint64_t ns);

static int ok = 0, fallos = 0;
#define CHECK(c, ...)                                   \
	do {                                            \
		if (c) {                                \
			ok++;                           \
		} else {                                \
			fallos++;                       \
			printf("FALLO %s:%d: ", __FILE__, __LINE__); \
			printf(__VA_ARGS__);            \
			printf("\n");                   \
		}                                       \
	} while (0)

static int avisos = 0, ult_cambios = 0;
static sn_pista ult;
static uint64_t t = 1000000000ull;

static void aviso(void *d, const sn_pista *p, int cambios)
{
	(void)d;
	avisos++;
	ult_cambios = cambios;
	ult = *p;
	ult.portada = NULL;
}

static void avanzar(double s)
{
	t += (uint64_t)(s * 1e9);
	sn_reloj_falso(t);
}

static sn_sesion ses(const char *id, const char *app, const char *art, const char *tit, int estado)
{
	sn_sesion s;
	memset(&s, 0, sizeof(s));
	sn_copiar(s.id, sizeof(s.id), id);
	sn_copiar(s.app, sizeof(s.app), app);
	sn_copiar(s.artista, sizeof(s.artista), art);
	sn_copiar(s.titulo, sizeof(s.titulo), tit);
	s.estado = estado;
	s.pos_ms = 0;
	s.pos_t_ns = t;
	return s;
}

static void patrones(void)
{
	char a[256], ti[256], al[256];
	CHECK(sn_patron_casar("{artista} - {titulo} - Reproductor multimedia VLC",
			      "Rosalía - Despechá - Reproductor multimedia VLC", a, sizeof(a), ti, sizeof(ti), al,
			      sizeof(al)) &&
		      !strcmp(a, "Rosalía") && !strcmp(ti, "Despechá"),
	      "vlc: '%s' '%s'", a, ti);
	CHECK(!sn_patron_casar("{artista} - {titulo} - VLC media player", "VLC media player", a, sizeof(a), ti,
			       sizeof(ti), NULL, 0),
	      "vlc parado no casa");
	CHECK(sn_patron_casar("{*}. {artista} - {titulo} - Winamp{*}", "12. Queen - Bohemian Rhapsody - Winamp [Paused]",
			      a, sizeof(a), ti, sizeof(ti), NULL, 0) &&
		      !strcmp(a, "Queen") && !strcmp(ti, "Bohemian Rhapsody"),
	      "winamp: '%s' '%s'", a, ti);
	CHECK(sn_patron_casar("{artista} - {titulo}{*}[foobar2000]{*}", "Daft Punk - One More Time  [foobar2000]", a,
			      sizeof(a), ti, sizeof(ti), NULL, 0) &&
		      !strcmp(a, "Daft Punk") && !strcmp(ti, "One More Time"),
	      "foobar: '%s' '%s'", a, ti);
	/* titulo con guiones: el artista se queda con lo primero */
	CHECK(sn_patron_casar("{artista} - {titulo} - MusicBee", "AC/DC - Back In Black - Remastered - MusicBee", a,
			      sizeof(a), ti, sizeof(ti), NULL, 0) &&
		      !strcmp(a, "AC/DC") && !strcmp(ti, "Back In Black - Remastered"),
	      "musicbee: '%s' '%s'", a, ti);
	strcpy(a, "");
	strcpy(ti, "Bad Bunny - Tití Me Preguntó.mp3");
	sn_limpiar_titulo(a, sizeof(a), ti, sizeof(ti));
	CHECK(!strcmp(a, "Bad Bunny") && !strcmp(ti, "Tití Me Preguntó"), "limpiar: '%s' '%s'", a, ti);
	strcpy(a, "");
	strcpy(ti, "cancion_sin_artista.FLAC");
	sn_limpiar_titulo(a, sizeof(a), ti, sizeof(ti));
	CHECK(!strcmp(a, "") && !strcmp(ti, "cancion_sin_artista"), "limpiar 2: '%s' '%s'", a, ti);
	/* Apple Music para Windows: «Artista — Album» en el artista */
	{
		char ar[128] = "Rosalía \xE2\x80\x94 MOTOMAMI", al[128] = "";
		CHECK(sn_separar_apple("AppleInc.AppleMusicWin_nzyj5cx40ttqa!App", ar, sizeof(ar), al, sizeof(al)) &&
			      !strcmp(ar, "Rosalía") && !strcmp(al, "MOTOMAMI"),
		      "apple: '%s' '%s'", ar, al);
		char ar2[128] = "AC/DC \xE2\x80\x94 Back In Black", al2[128] = "";
		CHECK(!sn_separar_apple("Spotify.exe", ar2, sizeof(ar2), al2, sizeof(al2)) && !*al2,
		      "apple solo en Apple Music: '%s'", ar2);
		char ar3[128] = "Queen \xE2\x80\x94 Live", al3[128] = "A Night at the Opera";
		CHECK(!sn_separar_apple("AppleMusic", ar3, sizeof(ar3), al3, sizeof(al3)), "apple con album: '%s'", ar3);
		char ar4[128] = "Estopa", al4[128] = "";
		CHECK(!sn_separar_apple("iTunes", ar4, sizeof(ar4), al4, sizeof(al4)) && !strcmp(ar4, "Estopa"),
		      "apple sin raya");
	}
	/* mayusculas sin importar en lo literal */
	CHECK(sn_patron_casar("{titulo} - mpc-hc", "Algo - MPC-HC", NULL, 0, ti, sizeof(ti), NULL, 0) &&
		      !strcmp(ti, "Algo"),
	      "mpc: '%s'", ti);
}

static void formato(void)
{
	sn_pista p;
	memset(&p, 0, sizeof(p));
	char o[512];
	strcpy(p.titulo, "Despechá");
	strcpy(p.artista, "Rosalía");
	strcpy(p.app, "Spotify");
	sn_formatear("{artista} - {titulo}", &p, o, sizeof(o));
	CHECK(!strcmp(o, "Rosalía - Despechá"), "fmt1 '%s'", o);
	p.artista[0] = 0;
	sn_formatear("{artista} - {titulo}", &p, o, sizeof(o));
	CHECK(!strcmp(o, "Despechá"), "fmt sin artista '%s'", o);
	sn_formatear("{titulo} - {artista} · {app}", &p, o, sizeof(o));
	CHECK(!strcmp(o, "Despechá · Spotify"), "fmt doble '%s'", o);
	sn_formatear("♫ {titulo} | {album}", &p, o, sizeof(o));
	CHECK(!strcmp(o, "♫ Despechá"), "fmt album vacio '%s'", o);
	sn_formatear("", &p, o, sizeof(o));
	CHECK(!strcmp(o, "Despechá"), "fmt por defecto '%s'", o);
}

static void nombres_y_dmca(void)
{
	char n[128];
	sn_nombre_app("Spotify.exe", n, sizeof(n));
	CHECK(!strcmp(n, "Spotify"), "%s", n);
	sn_nombre_app("308046B0AF4A39CB", n, sizeof(n));
	CHECK(!strcmp(n, "Firefox"), "%s", n);
	sn_nombre_app("Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic", n, sizeof(n));
	CHECK(!strcmp(n, "Reproductor multimedia"), "%s", n);
	sn_nombre_app("org.mpris.MediaPlayer2.fooplayer.instance1234", n, sizeof(n));
	CHECK(!strcmp(n, "Fooplayer"), "%s", n);
	sn_nombre_app("C:\\Program Files\\Raro\\raroplayer.exe", n, sizeof(n));
	CHECK(!strcmp(n, "Raroplayer"), "%s", n);
	sn_nombre_app("com.apple.Music", n, sizeof(n));
	CHECK(!strcmp(n, "Apple Music"), "%s", n);
	CHECK(sn_dmca_clasificar("Spotify", "Spotify.exe", "") == SN_DMCA_RIESGO, "spotify riesgo");
	CHECK(sn_dmca_clasificar("Spotify", "Spotify.exe", "pretzel, spotify") == SN_DMCA_SEGURA, "lista segura");
	CHECK(sn_dmca_clasificar("Chrome", "chrome", "") == SN_DMCA_DESCONOCIDA, "navegador desconocido");
	CHECK(sn_dmca_clasificar("Pretzel", "pretzel", "") == SN_DMCA_SEGURA, "pretzel seguro");
	CHECK(sn_lista_contiene("vlc,\n  firefox ", "Mozilla Firefox"), "lista contiene");
	CHECK(!sn_lista_contiene(" , ", "algo"), "lista vacia");
	uint8_t b[16];
	size_t l = sn_base64_decodificar("SG9sYQ==", b, sizeof(b));
	CHECK(l == 4 && !memcmp(b, "Hola", 4), "base64");
}

static void eleccion(void)
{
	sn_reloj_falso(t);
	sn_nucleo_iniciar(aviso, NULL);
	sn_ajustes a;
	memset(&a, 0, sizeof(a));
	a.segundos_pausa = 8;
	sn_nucleo_ajustes(&a);
	sn_historial_empezar(1765400000);

	sn_sesion s1 = ses("mpris:spotify", "Spotify", "Queen", "Bohemian Rhapsody", SN_SONANDO);
	sn_nucleo_actualizar(&s1);
	CHECK(avisos == 1 && (ult_cambios & SN_CAMBIO_CANCION) && !strcmp(ult.titulo, "Bohemian Rhapsody") &&
		      ult.dmca == SN_DMCA_RIESGO,
	      "primera cancion (avisos=%d)", avisos);
	/* misma informacion otra vez: sin aviso */
	avanzar(1);
	s1.pos_ms = 1000;
	s1.pos_t_ns = t;
	sn_nucleo_actualizar(&s1);
	CHECK(avisos == 1, "repetida sin aviso (avisos=%d)", avisos);
	/* salto de posicion: aviso de estado */
	s1.pos_ms = 60000;
	sn_nucleo_actualizar(&s1);
	CHECK(avisos == 2 && ult_cambios == SN_CAMBIO_ESTADO, "salto de posicion (%d)", ult_cambios);
	avanzar(20);
	/* empieza a sonar el navegador: pasa a mostrarse (la mas reciente) */
	sn_sesion s2 = ses("mpris:firefox", "Firefox", "", "Lofi beats - YouTube", SN_SONANDO);
	sn_nucleo_actualizar(&s2);
	CHECK(!strcmp(ult.id, "mpris:firefox"), "gana la mas reciente (%s)", ult.id);
	/* se ignora el navegador */
	strcpy(a.ignorar_apps, "firefox");
	sn_nucleo_ajustes(&a);
	CHECK(!strcmp(ult.id, "mpris:spotify"), "ignorar firefox (%s)", ult.id);
	a.ignorar_apps[0] = 0;
	strcpy(a.solo_apps, "spotify");
	sn_nucleo_ajustes(&a);
	CHECK(!strcmp(ult.id, "mpris:spotify"), "solo spotify (%s)", ult.id);
	a.solo_apps[0] = 0;
	sn_nucleo_ajustes(&a);
	sn_nucleo_quitar("mpris:firefox");
	CHECK(!strcmp(ult.id, "mpris:spotify"), "quitar firefox");
	/* plan B (ventana) nunca gana a una del sistema que suena */
	avanzar(20);
	sn_sesion s3 = ses("ventana:vlc.exe", "VLC", "Otro", "Tema", SN_SONANDO);
	s3.origen = SN_OR_VENTANA;
	sn_nucleo_actualizar(&s3);
	CHECK(!strcmp(ult.id, "mpris:spotify"), "ventana no gana (%s)", ult.id);
	/* pausa en spotify: gana VLC que sigue sonando */
	s1.estado = SN_PAUSA;
	sn_nucleo_actualizar(&s1);
	CHECK(!strcmp(ult.id, "ventana:vlc.exe"), "pausa -> vlc (%s)", ult.id);
	sn_nucleo_quitar("ventana:vlc.exe");
	/* nada sonando: la de spotify en pausa no estaba mostrada -> nada */
	CHECK(!ult.hay || ult_cambios == SN_CAMBIO_NADA, "nada tras quitar vlc");
	/* vuelve spotify, pausa 5 s (se ve), 10 s (se oculta) */
	avanzar(1);
	s1.estado = SN_SONANDO;
	sn_nucleo_actualizar(&s1);
	CHECK(ult.hay && ult.estado == SN_SONANDO, "spotify vuelve");
	avanzar(15);
	s1.estado = SN_PAUSA;
	sn_nucleo_actualizar(&s1);
	CHECK(ult.hay && ult.estado == SN_PAUSA, "pausa visible");
	avanzar(5);
	sn_nucleo_tic();
	CHECK(ult.hay && ult.estado == SN_PAUSA, "pausa visible a los 5 s");
	avanzar(5);
	sn_nucleo_tic();
	CHECK(ult_cambios == SN_CAMBIO_NADA, "oculta tras 8 s en pausa (%d)", ult_cambios);
	/* con mostrar_en_pausa sigue */
	a.mostrar_en_pausa = true;
	sn_nucleo_ajustes(&a);
	s1.estado = SN_SONANDO;
	sn_nucleo_actualizar(&s1);
	avanzar(2);
	s1.estado = SN_PAUSA;
	sn_nucleo_actualizar(&s1);
	avanzar(60);
	sn_nucleo_tic();
	CHECK(ult.hay && ult.estado == SN_PAUSA, "mostrar en pausa");
	/* saltos rapidos (<10 s) no entran en el historial */
	s1.estado = SN_SONANDO;
	strcpy(s1.titulo, "Salto 1");
	sn_nucleo_actualizar(&s1);
	avanzar(3);
	strcpy(s1.titulo, "Salto 2");
	sn_nucleo_actualizar(&s1);
	avanzar(3);
	strcpy(s1.titulo, "Under Pressure");
	sn_nucleo_actualizar(&s1);
	avanzar(200);
	/* portada: cambia el hash */
	uint8_t img[] = {1, 2, 3, 4};
	s1.portada = img;
	s1.portada_len = sizeof(img);
	sn_nucleo_actualizar(&s1);
	CHECK(ult_cambios == SN_CAMBIO_PORTADA && ult.portada_hash, "portada (%d)", ult_cambios);
	char h[4096];
	int n = sn_historial_texto(h, sizeof(h), false);
	CHECK(n == 2, "historial: %d canciones\n%s", n, h);
	CHECK(strstr(h, "Queen - Bohemian Rhapsody") && strstr(h, "Under Pressure") && !strstr(h, "Salto") &&
		      strstr(h, "puede tener derechos"),
	      "texto del historial:\n%s", h);
	printf("%s", h);
	char l[1024];
	sn_nucleo_lista(l, sizeof(l));
	CHECK(strstr(l, "Spotify|pausa") || strstr(l, "Spotify|sonando"), "lista: %s", l);
	sn_nucleo_terminar();
}

int main(void)
{
	patrones();
	formato();
	nombres_y_dmca();
	eleccion();
	printf("nucleo: %d de %d\n", ok, ok + fallos);
	return fallos ? 1 : 0;
}
