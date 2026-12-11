/*
 * Sonatron by DarthPoti - plan B de Windows: titulo de ventana
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Para reproductores que no avisan a Windows (VLC 3, Winamp, MusicBee,
 * MPC-HC, foobar2000 sin componente...). Cada 2 s se miran los titulos de
 * las ventanas visibles de esos programas y se aplican patrones
 * ({artista} - {titulo} - Winamp). El usuario puede añadir los suyos:
 *   programa.exe;patron;Nombre
 */
#include "../lector.h"
#include "../nucleo.h"
#include <windows.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *patrones_serie =
	"vlc.exe;{artista} - {titulo} - Reproductor multimedia VLC;VLC\n"
	"vlc.exe;{titulo} - Reproductor multimedia VLC;VLC\n"
	"vlc.exe;{artista} - {titulo} - VLC media player;VLC\n"
	"vlc.exe;{titulo} - VLC media player;VLC\n"
	"foobar2000.exe;{artista} - {titulo}{*}[foobar2000]{*};foobar2000\n"
	"winamp.exe;{*}. {artista} - {titulo} - Winamp{*};Winamp\n"
	"winamp.exe;{artista} - {titulo} - Winamp{*};Winamp\n"
	"musicbee.exe;{artista} - {titulo} - MusicBee;MusicBee\n"
	"aimp.exe;{artista} - {titulo};AIMP\n"
	"mpc-hc64.exe;{titulo} - MPC-HC{*};MPC-HC\n"
	"mpc-hc.exe;{titulo} - MPC-HC{*};MPC-HC\n"
	"mpc-be64.exe;{titulo} - MPC-BE{*};MPC-BE\n"
	"potplayermini64.exe;{titulo} - PotPlayer;PotPlayer\n"
	"spotify.exe;{artista} - {titulo};Spotify\n";

#define MAXP 64
#define MAXV 16

struct patron {
	char exe[64];
	char pat[256];
	char nombre[64];
};

struct vista {
	bool usada, tocada;
	char exe[64];
	char texto[1100];
	HWND hwnd;
};

static struct patron pats[MAXP];
static int npats = 0;
static struct vista vistas[MAXV];
static pthread_t hilo;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static bool vivo = false, parar = false, acabado = false;

/* cache pid -> exe para no abrir procesos cada vez */
static struct {
	DWORD pid;
	char exe[64];
} cache[64];
static int ncache = 0;

static void minusculas(char *s)
{
	for (; *s; s++)
		if (*s >= 'A' && *s <= 'Z')
			*s = (char)(*s + 32);
}

static void cargar_patrones(const char *extra)
{
	npats = 0;
	const char *fuentes[2] = {extra ? extra : "", patrones_serie}; /* los del usuario primero */
	for (int f = 0; f < 2; f++) {
		const char *p = fuentes[f];
		while (*p && npats < MAXP) {
			const char *fin = strchr(p, '\n');
			size_t l = fin ? (size_t)(fin - p) : strlen(p);
			char linea[512];
			if (l >= sizeof(linea))
				l = sizeof(linea) - 1;
			memcpy(linea, p, l);
			linea[l] = 0;
			char *a = strchr(linea, ';');
			char *b = a ? strchr(a + 1, ';') : NULL;
			if (a && linea[0] != '#') {
				*a = 0;
				if (b)
					*b = 0;
				struct patron *pt = &pats[npats++];
				sn_copiar(pt->exe, sizeof(pt->exe), linea);
				minusculas(pt->exe);
				sn_copiar(pt->pat, sizeof(pt->pat), a + 1);
				sn_copiar(pt->nombre, sizeof(pt->nombre), b ? b + 1 : "");
				/* quitar \r y espacios */
				size_t lp = strlen(pt->pat);
				while (lp && (pt->pat[lp - 1] == '\r' || pt->pat[lp - 1] == ' '))
					pt->pat[--lp] = 0;
				size_t ln = strlen(pt->nombre);
				while (ln && (pt->nombre[ln - 1] == '\r' || pt->nombre[ln - 1] == ' '))
					pt->nombre[--ln] = 0;
			}
			p = fin ? fin + 1 : p + l;
		}
	}
}

static bool exe_de(DWORD pid, char *out, size_t n)
{
	for (int i = 0; i < ncache; i++)
		if (cache[i].pid == pid) {
			sn_copiar(out, n, cache[i].exe);
			return *out != 0;
		}
	char exe[64] = "";
	HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (h) {
		wchar_t ruta[MAX_PATH];
		DWORD tam = MAX_PATH;
		if (QueryFullProcessImageNameW(h, 0, ruta, &tam)) {
			const wchar_t *b = wcsrchr(ruta, L'\\');
			WideCharToMultiByte(CP_UTF8, 0, b ? b + 1 : ruta, -1, exe, sizeof(exe), NULL, NULL);
			minusculas(exe);
		}
		CloseHandle(h);
	}
	int i = ncache < 64 ? ncache++ : (int)(pid % 64);
	cache[i].pid = pid;
	sn_copiar(cache[i].exe, sizeof(cache[i].exe), exe);
	sn_copiar(out, n, exe);
	return *exe != 0;
}

static bool exe_interesa(const char *exe)
{
	for (int i = 0; i < npats; i++)
		if (!strcmp(pats[i].exe, exe))
			return true;
	return false;
}

static void ver(const char *exe, const char *titulo, HWND hwnd)
{
	for (int i = 0; i < npats; i++) {
		if (strcmp(pats[i].exe, exe))
			continue;
		sn_sesion s;
		memset(&s, 0, sizeof(s));
		if (!sn_patron_casar(pats[i].pat, titulo, s.artista, sizeof(s.artista), s.titulo, sizeof(s.titulo), s.album,
				     sizeof(s.album)))
			continue;
		sn_limpiar_titulo(s.artista, sizeof(s.artista), s.titulo, sizeof(s.titulo));
		if (!*s.titulo)
			continue;
		snprintf(s.id, sizeof(s.id), SN_ID_VENTANA "%s", exe);
		if (*pats[i].nombre)
			sn_copiar(s.app, sizeof(s.app), pats[i].nombre);
		else
			sn_nombre_app(exe, s.app, sizeof(s.app));
		/* Winamp y otros ponen el estado en el titulo */
		s.estado = (strstr(titulo, "[Paused]") || strstr(titulo, "[Pausado]") || strstr(titulo, "[Stopped]") ||
			    strstr(titulo, "[Detenido]"))
				   ? SN_PAUSA
				   : SN_SONANDO;
		s.origen = SN_OR_VENTANA;
		s.pos_ms = -1;
		struct vista *v = NULL, *libre = NULL;
		for (int k = 0; k < MAXV; k++) {
			if (vistas[k].usada && !strcmp(vistas[k].exe, exe))
				v = &vistas[k];
			else if (!vistas[k].usada && !libre)
				libre = &vistas[k];
		}
		if (!v && !libre)
			return;
		if (!v) {
			v = libre;
			memset(v, 0, sizeof(*v));
			v->usada = true;
			sn_copiar(v->exe, sizeof(v->exe), exe);
		}
		v->tocada = true;
		char texto[1100];
		snprintf(texto, sizeof(texto), "%d|%s", s.estado, titulo);
		pthread_mutex_lock(&mtx);
		v->hwnd = hwnd;
		pthread_mutex_unlock(&mtx);
		if (strcmp(texto, v->texto)) {
			sn_copiar(v->texto, sizeof(v->texto), texto);
			sn_nucleo_actualizar(&s);
		}
		return;
	}
}

struct recorrido {
	int vistas;
};

static BOOL CALLBACK por_ventana(HWND h, LPARAM lp)
{
	if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER))
		return TRUE;
	wchar_t wt[512];
	int n = GetWindowTextW(h, wt, 512);
	if (n <= 0)
		return TRUE;
	DWORD pid = 0;
	GetWindowThreadProcessId(h, &pid);
	char exe[64];
	if (!pid || !exe_de(pid, exe, sizeof(exe)) || !exe_interesa(exe))
		return TRUE;
	char titulo[1024];
	WideCharToMultiByte(CP_UTF8, 0, wt, -1, titulo, sizeof(titulo), NULL, NULL);
	((struct recorrido *)lp)->vistas++;
	ver(exe, titulo, h);
	return TRUE;
}

static void *principal(void *arg)
{
	pthread_mutex_lock(&mtx);
	int vueltas = 0;
	while (!parar) {
		pthread_mutex_unlock(&mtx);
		for (int k = 0; k < MAXV; k++)
			vistas[k].tocada = false;
		struct recorrido r = {0};
		EnumWindows(por_ventana, (LPARAM)&r);
		for (int k = 0; k < MAXV; k++) {
			if (vistas[k].usada && !vistas[k].tocada) {
				char id[192];
				snprintf(id, sizeof(id), SN_ID_VENTANA "%s", vistas[k].exe);
				vistas[k].usada = false;
				sn_nucleo_quitar(id);
			}
		}
		/* la cache de procesos se vacia de vez en cuando (pids reutilizados) */
		if (++vueltas % 150 == 0)
			ncache = 0;
		pthread_mutex_lock(&mtx);
		if (parar)
			break;
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		ts.tv_sec += 2;
		pthread_cond_timedwait(&cond, &mtx, &ts);
	}
	acabado = true;
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&mtx);
	return NULL;
}

bool sn_ventanas_iniciar(const char *extra)
{
	if (vivo)
		return true;
	sn_itunes_iniciar();
	cargar_patrones(extra);
	memset(vistas, 0, sizeof(vistas));
	parar = false;
	acabado = false;
	if (pthread_create(&hilo, NULL, principal, NULL) != 0)
		return false;
	vivo = true;
	sn_log(SN_LOG_INFO, "Ventanas: plan B activo (%d patrones)", npats);
	return true;
}

void sn_ventanas_parar(void)
{
	sn_itunes_parar();
	if (!vivo)
		return;
	pthread_mutex_lock(&mtx);
	parar = true;
	pthread_cond_broadcast(&cond);
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 1;
	while (!acabado)
		if (pthread_cond_timedwait(&cond, &mtx, &ts) != 0)
			break;
	bool fin = acabado;
	pthread_mutex_unlock(&mtx);
	if (fin)
		pthread_join(hilo, NULL);
	else
		pthread_detach(hilo);
	vivo = false;
	sn_nucleo_quitar_prefijo(SN_ID_VENTANA);
}

bool sn_ventanas_orden(const char *id, int orden, int64_t arg)
{
	if (sn_itunes_orden(id, orden, arg))
		return true;
	size_t lp = strlen(SN_ID_VENTANA);
	if (!id || strncmp(id, SN_ID_VENTANA, lp))
		return false;
	HWND h = NULL;
	pthread_mutex_lock(&mtx);
	for (int k = 0; k < MAXV; k++)
		if (vistas[k].usada && !strcmp(vistas[k].exe, id + lp))
			h = vistas[k].hwnd;
	pthread_mutex_unlock(&mtx);
	if (!h)
		return false;
	/* WM_APPCOMMAND: lo entienden VLC, Winamp, foobar2000, MusicBee, MPC... */
	int cmd = orden == SN_ORDEN_PAUSA	   ? APPCOMMAND_MEDIA_PLAY_PAUSE
		  : orden == SN_ORDEN_SIGUIENTE   ? APPCOMMAND_MEDIA_NEXTTRACK
		  : orden == SN_ORDEN_ANTERIOR    ? APPCOMMAND_MEDIA_PREVIOUSTRACK
		  : orden == SN_ORDEN_PLAY	   ? APPCOMMAND_MEDIA_PLAY
		  : orden == SN_ORDEN_PARAR_MUSICA ? APPCOMMAND_MEDIA_PAUSE
						   : 0;
	if (!cmd)
		return false;
	return PostMessageW(h, WM_APPCOMMAND, (WPARAM)h, MAKELPARAM(0, cmd)) != 0;
}
