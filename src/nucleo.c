/*
 * Sonatron by DarthPoti - nucleo comun (sin OBS)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "nucleo.h"
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* ------------------------------------------------------------------ */
/* utilidades                                                          */

void sn_copiar(char *dst, size_t n, const char *src)
{
	if (!n)
		return;
	if (!src)
		src = "";
	size_t l = strlen(src);
	if (l >= n) {
		l = n - 1;
		/* no cortar un caracter UTF-8 por la mitad */
		while (l > 0 && ((unsigned char)src[l] & 0xC0) == 0x80)
			l--;
	}
	memcpy(dst, src, l);
	dst[l] = 0;
}

static uint64_t reloj_falso = 0;

void sn_reloj_falso(uint64_t ns); /* solo pruebas */
void sn_reloj_falso(uint64_t ns)
{
	reloj_falso = ns;
}

uint64_t sn_reloj_ns(void)
{
	if (reloj_falso)
		return reloj_falso;
#ifdef _WIN32
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart)
		QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (uint64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
#endif
}

uint32_t sn_hash(const void *data, size_t len)
{
	const uint8_t *p = data;
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < len; i++) {
		h ^= p[i];
		h *= 16777619u;
	}
	return h ? h : 1;
}

size_t sn_base64_decodificar(const char *in, uint8_t *out, size_t max)
{
	static int8_t tabla[256];
	static bool lista = false;
	if (!lista) {
		const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		memset(tabla, -1, sizeof(tabla));
		for (int i = 0; i < 64; i++)
			tabla[(unsigned char)a[i]] = (int8_t)i;
		tabla['-'] = 62; /* variante URL */
		tabla['_'] = 63;
		lista = true;
	}
	uint32_t acc = 0;
	int bits = 0;
	size_t n = 0;
	for (; *in; in++) {
		int8_t v = tabla[(unsigned char)*in];
		if (v < 0)
			continue; /* '=', saltos de linea... */
		acc = (acc << 6) | (uint32_t)v;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			if (n >= max)
				return n;
			out[n++] = (uint8_t)(acc >> bits);
		}
	}
	return n;
}

static sn_log_fn log_fn = NULL;

void sn_log_poner(sn_log_fn fn)
{
	log_fn = fn;
}

void sn_log(int nivel, const char *fmt, ...)
{
	char buf[2048];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (log_fn)
		log_fn(nivel, buf);
	else if (nivel <= SN_LOG_INFO)
		fprintf(stderr, "[Sonatron] %s\n", buf);
}

static int minus(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

/* busca aguja en pajar sin mayusculas (ASCII) */
static bool contiene_ci(const char *pajar, const char *aguja)
{
	if (!pajar || !aguja || !*aguja)
		return false;
	size_t la = strlen(aguja);
	for (const char *p = pajar; *p; p++) {
		size_t i = 0;
		while (i < la && p[i] && minus((unsigned char)p[i]) == minus((unsigned char)aguja[i]))
			i++;
		if (i == la)
			return true;
	}
	return false;
}

static void recortar(char *s)
{
	size_t l = strlen(s);
	while (l && (unsigned char)s[l - 1] <= ' ')
		s[--l] = 0;
	size_t i = 0;
	while (s[i] && (unsigned char)s[i] <= ' ')
		i++;
	if (i)
		memmove(s, s + i, l - i + 1);
}

/* Recorre una lista «a, b\nc» y llama a fn por cada elemento no vacio. */
static bool lista_algun(const char *lista, bool (*fn)(const char *elem, void *d), void *d)
{
	if (!lista)
		return false;
	const char *p = lista;
	while (*p) {
		const char *fin = p;
		while (*fin && *fin != ',' && *fin != '\n' && *fin != ';')
			fin++;
		char elem[256];
		size_t l = (size_t)(fin - p);
		if (l >= sizeof(elem))
			l = sizeof(elem) - 1;
		memcpy(elem, p, l);
		elem[l] = 0;
		recortar(elem);
		if (*elem && fn(elem, d))
			return true;
		p = *fin ? fin + 1 : fin;
	}
	return false;
}

static bool elem_en_texto(const char *elem, void *d)
{
	return contiene_ci((const char *)d, elem);
}

bool sn_lista_contiene(const char *lista, const char *texto)
{
	return lista_algun(lista, elem_en_texto, (void *)texto);
}

static bool lista_vacia(const char *lista)
{
	if (!lista)
		return true;
	for (const char *p = lista; *p; p++)
		if (!(*p == ',' || *p == ';' || (unsigned char)*p <= ' '))
			return false;
	return true;
}

/* ------------------------------------------------------------------ */
/* nombres de apps y derechos                                           */

static const struct {
	const char *clave;
	const char *nombre;
} nombres[] = {
	{"spotify", "Spotify"},
	{"308046B0AF4A39CB", "Firefox"},
	{"firefox", "Firefox"},
	{"msedge", "Edge"},
	{"MicrosoftEdge", "Edge"},
	{"chromium", "Chromium"},
	{"chrome", "Chrome"},
	{"brave", "Brave"},
	{"opera", "Opera"},
	{"vivaldi", "Vivaldi"},
	{"com.apple.Safari", "Safari"},
	{"ZuneMusic", "Reproductor multimedia"},
	{"ZuneVideo", "Películas y TV"},
	{"com.apple.Music", "Apple Music"},
	{"AppleMusic", "Apple Music"},
	{"AppleInc.AppleMusic", "Apple Music"},
	{"itunes", "iTunes"},
	{"com.apple.podcasts", "Podcasts"},
	{"cider", "Cider"},
	{"sidra", "Sidra"},
	{"tidal", "TIDAL"},
	{"deezer", "Deezer"},
	{"AmazonMusic", "Amazon Music"},
	{"amazon music", "Amazon Music"},
	{"ytmdesktop", "YouTube Music"},
	{"youtube-music", "YouTube Music"},
	{"youtube music", "YouTube Music"},
	{"soundcloud", "SoundCloud"},
	{"qobuz", "Qobuz"},
	{"vlc", "VLC"},
	{"foobar2000", "foobar2000"},
	{"aimp", "AIMP"},
	{"musicbee", "MusicBee"},
	{"winamp", "Winamp"},
	{"mpc-hc", "MPC-HC"},
	{"mpc-be", "MPC-BE"},
	{"rhythmbox", "Rhythmbox"},
	{"elisa", "Elisa"},
	{"strawberry", "Strawberry"},
	{"clementine", "Clementine"},
	{"audacious", "Audacious"},
	{"lollypop", "Lollypop"},
	{"amberol", "Amberol"},
	{"mpv", "mpv"},
	{"pretzel", "Pretzel"},
};

bool sn_nombre_conocido(const char *id, char *out, size_t n)
{
	if (!id)
		return false;
	for (size_t i = 0; i < sizeof(nombres) / sizeof(nombres[0]); i++) {
		if (contiene_ci(id, nombres[i].clave)) {
			sn_copiar(out, n, nombres[i].nombre);
			return true;
		}
	}
	return false;
}

void sn_nombre_app(const char *id, char *out, size_t n)
{
	if (!id)
		id = "";
	if (sn_nombre_conocido(id, out, n))
		return;
	/* org.mpris.MediaPlayer2.nombre.instance123 -> Nombre */
	const char *p = id;
	const char *mpris = "org.mpris.MediaPlayer2.";
	if (!strncmp(p, mpris, strlen(mpris)))
		p += strlen(mpris);
	/* ruta C:\...\algo.exe o AUMID Empresa.App_hash!App */
	const char *b = p;
	for (const char *q = p; *q; q++)
		if (*q == '\\' || *q == '/')
			b = q + 1;
	char tmp[256];
	sn_copiar(tmp, sizeof(tmp), b);
	char *bang = strchr(tmp, '!');
	if (bang)
		*bang = 0;
	char *us = strchr(tmp, '_');
	if (us)
		*us = 0;
	size_t l = strlen(tmp);
	if (l > 4 && !strcmp(tmp + l - 4, ".exe"))
		tmp[l - 4] = 0;
	else if (l > 4 && !strcmp(tmp + l - 4, ".EXE"))
		tmp[l - 4] = 0;
	char *inst = strstr(tmp, ".instance");
	if (inst)
		*inst = 0;
	/* Empresa.App -> App */
	char *punto = strrchr(tmp, '.');
	if (punto && punto[1])
		memmove(tmp, punto + 1, strlen(punto + 1) + 1);
	if (!*tmp)
		sn_copiar(tmp, sizeof(tmp), "Reproductor");
	tmp[0] = (char)toupper((unsigned char)tmp[0]);
	sn_copiar(out, n, tmp);
}

static const char *apps_con_derechos[] = {
	"spotify", "apple music", "com.apple.music", "applemusic", "itunes", "cider", "sidra", "tidal", "deezer",
	"amazon music", "amazonmusic", "youtube music", "ytmdesktop", "ytmusic", "soundcloud", "qobuz",
	"napster", "pandora",
};

int sn_dmca_clasificar(const char *app, const char *id, const char *seguras)
{
	if (sn_lista_contiene(seguras, app) || sn_lista_contiene(seguras, id))
		return SN_DMCA_SEGURA;
	if (contiene_ci(app, "pretzel") || contiene_ci(id, "pretzel"))
		return SN_DMCA_SEGURA; /* musica pensada para directos */
	for (size_t i = 0; i < sizeof(apps_con_derechos) / sizeof(apps_con_derechos[0]); i++)
		if (contiene_ci(app, apps_con_derechos[i]) || contiene_ci(id, apps_con_derechos[i]))
			return SN_DMCA_RIESGO;
	return SN_DMCA_DESCONOCIDA;
}

/* ------------------------------------------------------------------ */
/* patrones                                                              */

enum { CAP_NADA = 0, CAP_ARTISTA, CAP_TITULO, CAP_ALBUM, CAP_ALGO };

struct caps {
	const char *ini[5];
	size_t len[5];
};

static int marcador(const char *p, size_t *largo)
{
	static const struct {
		const char *t;
		int c;
	} m[] = {{"{artista}", CAP_ARTISTA}, {"{artist}", CAP_ARTISTA}, {"{titulo}", CAP_TITULO},
		 {"{title}", CAP_TITULO},    {"{album}", CAP_ALBUM},    {"{*}", CAP_ALGO}};
	for (size_t i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
		size_t l = strlen(m[i].t);
		if (!strncmp(p, m[i].t, l)) {
			*largo = l;
			return m[i].c;
		}
	}
	return CAP_NADA;
}

static bool casar(const char *p, const char *t, struct caps *c, int prof)
{
	if (prof > 12)
		return false;
	while (*p) {
		size_t lm;
		int cap = marcador(p, &lm);
		if (cap) {
			const char *resto = p + lm;
			size_t min = cap == CAP_ALGO ? 0 : 1;
			size_t lt = strlen(t);
			size_t lsig;
			/* un campo seguido de {*} coge lo maximo; si no, lo minimo */
			bool codicioso = cap != CAP_ALGO && marcador(resto, &lsig) == CAP_ALGO;
			for (size_t k = 0; k + min <= lt; k++) {
				size_t l = codicioso ? lt - k : min + k;
				/* no cortar un caracter UTF-8 */
				if (l < lt && ((unsigned char)t[l] & 0xC0) == 0x80)
					continue;
				c->ini[cap] = t;
				c->len[cap] = l;
				if (casar(resto, t + l, c, prof + 1))
					return true;
			}
			c->len[cap] = 0;
			return false;
		}
		if (!*t || minus((unsigned char)*p) != minus((unsigned char)*t))
			return false;
		p++;
		t++;
	}
	return *t == 0;
}

static void sacar(const struct caps *c, int cap, char *out, size_t n)
{
	if (!out || !n)
		return;
	size_t l = c->len[cap];
	char tmp[1024];
	if (l >= sizeof(tmp))
		l = sizeof(tmp) - 1;
	if (c->ini[cap])
		memcpy(tmp, c->ini[cap], l);
	tmp[c->ini[cap] ? l : 0] = 0;
	recortar(tmp);
	sn_copiar(out, n, tmp);
}

bool sn_patron_casar(const char *patron, const char *texto, char *artista, size_t na, char *titulo, size_t nt,
		     char *album, size_t nal)
{
	struct caps c;
	memset(&c, 0, sizeof(c));
	if (!patron || !texto || !*patron)
		return false;
	if (!casar(patron, texto, &c, 0))
		return false;
	sacar(&c, CAP_ARTISTA, artista, na);
	sacar(&c, CAP_TITULO, titulo, nt);
	sacar(&c, CAP_ALBUM, album, nal);
	return true;
}

void sn_limpiar_titulo(char *artista, size_t na, char *titulo, size_t nt)
{
	static const char *ext[] = {".mp3", ".flac", ".m4a", ".ogg", ".opus", ".wav", ".aac", ".wma", ".mp4", ".mkv", ".webm"};
	size_t l = strlen(titulo);
	for (size_t i = 0; i < sizeof(ext) / sizeof(ext[0]); i++) {
		size_t le = strlen(ext[i]);
		if (l > le) {
			bool igual = true;
			for (size_t k = 0; k < le; k++)
				if (minus((unsigned char)titulo[l - le + k]) != ext[i][k])
					igual = false;
			if (igual) {
				titulo[l - le] = 0;
				break;
			}
		}
	}
	if (!*artista) {
		char *sep = strstr(titulo, " - ");
		if (sep && sep != titulo && sep[3]) {
			*sep = 0;
			char resto[1024];
			sn_copiar(resto, sizeof(resto), sep + 3);
			sn_copiar(artista, na, titulo);
			sn_copiar(titulo, nt, resto);
		}
	}
	recortar(artista);
	recortar(titulo);
}

bool sn_separar_apple(const char *app_id, char *artista, size_t na, char *album, size_t nal)
{
	if (!app_id || !artista || !album || *album)
		return false;
	if (!contiene_ci(app_id, "applemusic") && !contiene_ci(app_id, "itunes"))
		return false;
	char *sep = strstr(artista, " \xE2\x80\x94 "); /* « — » (raya) */
	if (!sep || sep == artista || !sep[5])
		return false;
	sn_copiar(album, nal, sep + 5);
	*sep = 0;
	recortar(artista);
	recortar(album);
	(void)na;
	return true;
}

static const char *separadores[] = {" - ", " · ", " | ", " — ", " – ", " / "};
#define NSEP (sizeof(separadores) / sizeof(separadores[0]))

static void limpiar_separadores(char *s)
{
	bool cambio = true;
	while (cambio) {
		cambio = false;
		recortar(s);
		for (size_t i = 0; i < NSEP; i++) {
			const char *sep = separadores[i] + 1; /* sin el espacio de delante */
			size_t ls = strlen(sep);
			size_t l = strlen(s);
			/* al principio: «- Cancion» */
			if (!strncmp(s, sep, ls)) {
				memmove(s, s + ls, l - ls + 1);
				cambio = true;
				break;
			}
			/* al final: «Cancion -» */
			char fin[8];
			sn_copiar(fin, sizeof(fin), separadores[i]);
			size_t lf = strlen(fin) - 1; /* « -» */
			if (l >= lf && !strncmp(s + l - lf, fin, lf)) {
				s[l - lf] = 0;
				cambio = true;
				break;
			}
			/* doble: «A -  - B» o «A -  · B»: se queda el segundo */
			for (size_t j = 0; j < NSEP && !cambio; j++) {
				char doble[24];
				snprintf(doble, sizeof(doble), "%s%s", separadores[i], separadores[j]);
				char *d = strstr(s, doble);
				if (d) {
					size_t quitar = strlen(separadores[i]);
					memmove(d, d + quitar, strlen(d + quitar) + 1);
					cambio = true;
				}
			}
			if (cambio)
				break;
		}
	}
}

void sn_formatear(const char *fmt, const sn_pista *p, char *out, size_t n)
{
	if (!n)
		return;
	if (!fmt || !*fmt)
		fmt = "{artista} - {titulo}";
	char buf[2048];
	size_t o = 0;
	for (const char *f = fmt; *f && o < sizeof(buf) - 1;) {
		const char *val = NULL;
		size_t lm = 0;
		if (!strncmp(f, "{titulo}", 8) || !strncmp(f, "{title}", 7)) {
			val = p->titulo;
			lm = !strncmp(f, "{titulo}", 8) ? 8 : 7;
		} else if (!strncmp(f, "{artista}", 9)) {
			val = p->artista;
			lm = 9;
		} else if (!strncmp(f, "{artist}", 8)) {
			val = p->artista;
			lm = 8;
		} else if (!strncmp(f, "{album}", 7)) {
			val = p->album;
			lm = 7;
		} else if (!strncmp(f, "{app}", 5)) {
			val = p->app;
			lm = 5;
		}
		if (val) {
			size_t lv = strlen(val);
			if (lv > sizeof(buf) - 1 - o)
				lv = sizeof(buf) - 1 - o;
			memcpy(buf + o, val, lv);
			o += lv;
			f += lm;
		} else {
			buf[o++] = *f++;
		}
	}
	buf[o] = 0;
	limpiar_separadores(buf);
	sn_copiar(out, n, buf);
}

/* ------------------------------------------------------------------ */
/* estado: reproductores vistos y eleccion                               */

struct ses {
	bool usada;
	sn_sesion s;
	uint8_t *portada;
	size_t portada_len;
	uint32_t portada_hash;
	uint64_t t_empezo;   /* cuando empezo a sonar (para elegir la mas reciente) */
	uint64_t t_pausa;    /* cuando paso a pausa */
	uint32_t cancion_n;  /* sube cada vez que esta sesion cambia de cancion */
};

struct hist {
	int64_t t_s; /* segundos desde que empezo el directo */
	char app[64];
	char texto[600];
	int dmca;
	char id[192];
	uint32_t cancion_n;
};

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t entrega = PTHREAD_MUTEX_INITIALIZER;
static struct ses ses[SN_MAX_SESIONES];
static sn_ajustes aj = {.mostrar_en_pausa = false, .segundos_pausa = 8};
static sn_aviso_fn aviso_fn = NULL;
static void *aviso_data = NULL;
static sn_pista mostrada; /* lo ultimo que se aviso (sin portada) */
static uint64_t t_hist0 = 0;
static int64_t hist_epoch = 0;
static bool hist_activo = false;
static struct hist *hist = NULL;
static int hist_n = 0, hist_cap = 0;
static struct hist pendiente;
static uint64_t pendiente_t = 0;
static bool hay_pendiente = false;

#define HIST_MIN_NS (10ull * 1000000000ull) /* una cancion cuenta si suena 10 s */

void sn_nucleo_iniciar(sn_aviso_fn fn, void *data)
{
	pthread_mutex_lock(&mtx);
	aviso_fn = fn;
	aviso_data = data;
	memset(&mostrada, 0, sizeof(mostrada));
	pthread_mutex_unlock(&mtx);
}

void sn_nucleo_terminar(void)
{
	pthread_mutex_lock(&entrega);
	pthread_mutex_lock(&mtx);
	aviso_fn = NULL;
	aviso_data = NULL;
	for (int i = 0; i < SN_MAX_SESIONES; i++) {
		free(ses[i].portada);
		memset(&ses[i], 0, sizeof(ses[i]));
	}
	free(hist);
	hist = NULL;
	hist_n = hist_cap = 0;
	hay_pendiente = false;
	hist_activo = false;
	pthread_mutex_unlock(&mtx);
	pthread_mutex_unlock(&entrega);
}

void sn_nucleo_ajustes(const sn_ajustes *a)
{
	pthread_mutex_lock(&mtx);
	aj = *a;
	pthread_mutex_unlock(&mtx);
	sn_nucleo_tic();
}

static bool pasa_filtros(const struct ses *e)
{
	if (!lista_vacia(aj.solo_apps) && !sn_lista_contiene(aj.solo_apps, e->s.app) &&
	    !sn_lista_contiene(aj.solo_apps, e->s.id))
		return false;
	if (sn_lista_contiene(aj.ignorar_apps, e->s.app) || sn_lista_contiene(aj.ignorar_apps, e->s.id))
		return false;
	return true;
}

static struct ses *elegir(uint64_t ahora)
{
	struct ses *mejor = NULL;
	for (int i = 0; i < SN_MAX_SESIONES; i++) {
		struct ses *e = &ses[i];
		if (!e->usada || e->s.estado != SN_SONANDO || (!*e->s.titulo && !*e->s.artista) || !pasa_filtros(e))
			continue;
		if (!mejor || e->s.origen < mejor->s.origen ||
		    (e->s.origen == mejor->s.origen && e->t_empezo > mejor->t_empezo))
			mejor = e;
	}
	if (mejor)
		return mejor;
	/* nada sonando: la que se mostraba, si esta en pausa */
	for (int i = 0; i < SN_MAX_SESIONES; i++) {
		struct ses *e = &ses[i];
		if (!e->usada || strcmp(e->s.id, mostrada.id) || !mostrada.hay || !pasa_filtros(e))
			continue;
		/* entre cancion y cancion algunos reproductores pasan un momento
		 * por «parado»: no se oculta si dura menos de 2 s */
		if (e->s.estado == SN_PARADO && ahora - e->t_pausa < 2000000000ull)
			return e;
		if (e->s.estado != SN_PAUSA)
			continue;
		if (aj.mostrar_en_pausa || ahora - e->t_pausa < (uint64_t)aj.segundos_pausa * 1000000000ull)
			return e;
	}
	return NULL;
}

static bool misma_cancion(const sn_pista *a, const struct ses *e)
{
	return !strcmp(a->id, e->s.id) && !strcmp(a->titulo, e->s.titulo) && !strcmp(a->artista, e->s.artista);
}

static void hist_cerrar_pendiente(uint64_t ahora, bool forzar)
{
	if (!hay_pendiente)
		return;
	if (forzar || ahora - pendiente_t >= HIST_MIN_NS) {
		/* la misma cancion que vuelve a mostrarse (tras otra app o una
		 * pausa) no se apunta dos veces */
		bool repetida = hist_n > 0 && !strcmp(hist[hist_n - 1].id, pendiente.id) &&
				hist[hist_n - 1].cancion_n == pendiente.cancion_n;
		if (!repetida) {
			if (hist_n == hist_cap) {
				int nc = hist_cap ? hist_cap * 2 : 64;
				struct hist *nh = realloc(hist, sizeof(*hist) * (size_t)nc);
				if (!nh)
					return;
				hist = nh;
				hist_cap = nc;
			}
			hist[hist_n++] = pendiente;
		}
	}
	hay_pendiente = false;
}

static void hist_nueva(const sn_pista *p, uint32_t cancion_n, uint64_t ahora)
{
	if (!hist_activo)
		return;
	if (hay_pendiente && !strcmp(pendiente.id, p->id) && pendiente.cancion_n == cancion_n)
		return; /* sigue siendo la misma */
	hist_cerrar_pendiente(ahora, false);
	memset(&pendiente, 0, sizeof(pendiente));
	pendiente.t_s = (int64_t)((ahora - t_hist0) / 1000000000ull);
	sn_copiar(pendiente.app, sizeof(pendiente.app), p->app);
	sn_formatear("{artista} - {titulo}", p, pendiente.texto, sizeof(pendiente.texto));
	pendiente.dmca = p->dmca;
	sn_copiar(pendiente.id, sizeof(pendiente.id), p->id);
	pendiente.cancion_n = cancion_n;
	pendiente_t = ahora;
	hay_pendiente = true;
}

/* Calcula que hay que mostrar y, si cambia, avisa (fuera de mtx). */
static void revisar(void)
{
	pthread_mutex_lock(&entrega);
	pthread_mutex_lock(&mtx);
	uint64_t ahora = sn_reloj_ns();
	struct ses *e = elegir(ahora);
	sn_pista nueva;
	memset(&nueva, 0, sizeof(nueva));
	int cambios = 0;
	if (e) {
		sn_copiar(nueva.id, sizeof(nueva.id), e->s.id);
		sn_copiar(nueva.app, sizeof(nueva.app), e->s.app);
		sn_copiar(nueva.titulo, sizeof(nueva.titulo), e->s.titulo);
		sn_copiar(nueva.artista, sizeof(nueva.artista), e->s.artista);
		sn_copiar(nueva.album, sizeof(nueva.album), e->s.album);
		sn_copiar(nueva.portada_url, sizeof(nueva.portada_url), e->s.portada_url);
		sn_copiar(nueva.portada_mime, sizeof(nueva.portada_mime), e->s.portada_mime);
		nueva.estado = e->s.estado;
		nueva.origen = e->s.origen;
		nueva.pos_ms = e->s.pos_ms;
		nueva.dur_ms = e->s.dur_ms;
		nueva.pos_t_ns = e->s.pos_t_ns;
		nueva.portada_hash = e->portada_hash ? e->portada_hash
						     : (*e->s.portada_url ? sn_hash(e->s.portada_url,
										   strlen(e->s.portada_url))
									  : 0);
		nueva.dmca = sn_dmca_clasificar(e->s.app, e->s.id, aj.apps_seguras);
		nueva.hay = true;
		if (!mostrada.hay || !misma_cancion(&mostrada, e))
			cambios |= SN_CAMBIO_CANCION;
		if (mostrada.estado != nueva.estado)
			cambios |= SN_CAMBIO_ESTADO;
		else if (nueva.pos_ms >= 0 && mostrada.pos_ms >= 0) {
			/* salto de posicion (adelantar/atrasar) frente a lo esperado */
			double esperado = (double)mostrada.pos_ms;
			if (mostrada.estado == SN_SONANDO)
				esperado += (double)(nueva.pos_t_ns - mostrada.pos_t_ns) / 1e6;
			double dif = (double)nueva.pos_ms - esperado;
			if (dif > 2000 || dif < -2000)
				cambios |= SN_CAMBIO_ESTADO;
		}
		if (mostrada.portada_hash != nueva.portada_hash)
			cambios |= SN_CAMBIO_PORTADA;
		if ((cambios & SN_CAMBIO_CANCION) && nueva.estado == SN_SONANDO)
			hist_nueva(&nueva, e->cancion_n, ahora);
	} else if (mostrada.hay) {
		cambios = SN_CAMBIO_NADA;
		hist_cerrar_pendiente(ahora, false);
	}
	sn_aviso_fn fn = aviso_fn;
	void *fd = aviso_data;
	uint8_t *copia = NULL;
	if (cambios && e && e->portada && e->portada_len) {
		copia = malloc(e->portada_len);
		if (copia) {
			memcpy(copia, e->portada, e->portada_len);
			nueva.portada = copia;
			nueva.portada_len = e->portada_len;
		}
	}
	if (cambios) {
		mostrada = nueva;
		mostrada.portada = NULL;
		mostrada.portada_len = 0;
	}
	pthread_mutex_unlock(&mtx);
	if (cambios && fn)
		fn(fd, &nueva, cambios);
	free(copia);
	pthread_mutex_unlock(&entrega);
}

void sn_nucleo_actualizar(const sn_sesion *s)
{
	if (!s || !*s->id)
		return;
	pthread_mutex_lock(&mtx);
	uint64_t ahora = sn_reloj_ns();
	struct ses *e = NULL, *libre = NULL, *vieja = NULL;
	for (int i = 0; i < SN_MAX_SESIONES; i++) {
		if (ses[i].usada && !strcmp(ses[i].s.id, s->id)) {
			e = &ses[i];
			break;
		}
		if (!ses[i].usada && !libre)
			libre = &ses[i];
		if (ses[i].usada && ses[i].s.estado != SN_SONANDO && (!vieja || ses[i].t_pausa < vieja->t_pausa))
			vieja = &ses[i];
	}
	bool nueva = false;
	if (!e) {
		e = libre ? libre : vieja;
		if (!e) {
			pthread_mutex_unlock(&mtx);
			return;
		}
		free(e->portada);
		memset(e, 0, sizeof(*e));
		e->usada = true;
		nueva = true;
	}
	int antes = nueva ? SN_PARADO : e->s.estado;
	bool otra = nueva || strcmp(e->s.titulo, s->titulo) || strcmp(e->s.artista, s->artista);
	e->s = *s;
	e->s.portada = NULL;
	if (!*e->s.app)
		sn_nombre_app(s->id, e->s.app, sizeof(e->s.app));
	if (otra)
		e->cancion_n++;
	if (s->estado == SN_SONANDO && (antes != SN_SONANDO || otra))
		e->t_empezo = ahora;
	if (s->estado != SN_SONANDO && antes == SN_SONANDO)
		e->t_pausa = ahora;
	if (s->estado != SN_SONANDO && nueva)
		e->t_pausa = ahora;
	if (s->portada && s->portada_len) {
		uint32_t h = sn_hash(s->portada, s->portada_len);
		if (h != e->portada_hash) {
			uint8_t *c = malloc(s->portada_len);
			if (c) {
				memcpy(c, s->portada, s->portada_len);
				free(e->portada);
				e->portada = c;
				e->portada_len = s->portada_len;
				e->portada_hash = h;
			}
		}
	} else if (otra || !*s->portada_url) {
		/* cancion nueva sin imagen propia: no arrastrar la anterior */
		if (otra) {
			free(e->portada);
			e->portada = NULL;
			e->portada_len = 0;
			e->portada_hash = 0;
		}
	}
	pthread_mutex_unlock(&mtx);
	revisar();
}

void sn_nucleo_quitar(const char *id)
{
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < SN_MAX_SESIONES; i++) {
		if (ses[i].usada && !strcmp(ses[i].s.id, id)) {
			free(ses[i].portada);
			memset(&ses[i], 0, sizeof(ses[i]));
		}
	}
	pthread_mutex_unlock(&mtx);
	revisar();
}

void sn_nucleo_quitar_prefijo(const char *prefijo)
{
	size_t l = strlen(prefijo);
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < SN_MAX_SESIONES; i++) {
		if (ses[i].usada && !strncmp(ses[i].s.id, prefijo, l)) {
			free(ses[i].portada);
			memset(&ses[i], 0, sizeof(ses[i]));
		}
	}
	pthread_mutex_unlock(&mtx);
	revisar();
}

void sn_nucleo_tic(void)
{
	revisar();
}

bool sn_nucleo_actual(sn_pista *out)
{
	pthread_mutex_lock(&mtx);
	*out = mostrada;
	out->portada = NULL;
	out->portada_len = 0;
	bool hay = mostrada.hay;
	pthread_mutex_unlock(&mtx);
	return hay;
}

size_t sn_nucleo_lista(char *buf, size_t n)
{
	static const char *est[] = {"parado", "sonando", "pausa"};
	static const char *ori[] = {"sistema", "ventana", "archivo"};
	size_t o = 0;
	if (n)
		buf[0] = 0;
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < SN_MAX_SESIONES && o + 1 < n; i++) {
		if (!ses[i].usada)
			continue;
		int w = snprintf(buf + o, n - o, "%s|%s|%s|%s\n", ses[i].s.app, est[ses[i].s.estado % 3],
				 ori[ses[i].s.origen % 3], ses[i].s.id);
		if (w < 0 || (size_t)w >= n - o)
			break;
		o += (size_t)w;
	}
	pthread_mutex_unlock(&mtx);
	return o;
}

/* ------------------------------------------------------------------ */
/* historial                                                             */

void sn_historial_empezar(int64_t epoch_s)
{
	pthread_mutex_lock(&mtx);
	hist_n = 0;
	hay_pendiente = false;
	hist_activo = true;
	t_hist0 = sn_reloj_ns();
	hist_epoch = epoch_s;
	/* si ya esta sonando algo, cuenta desde ya */
	if (mostrada.hay && mostrada.estado == SN_SONANDO) {
		for (int i = 0; i < SN_MAX_SESIONES; i++)
			if (ses[i].usada && !strcmp(ses[i].s.id, mostrada.id)) {
				sn_pista p = mostrada;
				hist_nueva(&p, ses[i].cancion_n, t_hist0);
			}
	}
	pthread_mutex_unlock(&mtx);
}

int sn_historial_cuantas(void)
{
	pthread_mutex_lock(&mtx);
	int n = hist_n + (hay_pendiente && sn_reloj_ns() - pendiente_t >= HIST_MIN_NS ? 1 : 0);
	pthread_mutex_unlock(&mtx);
	return n;
}

int sn_historial_texto(char *buf, size_t n, bool ingles)
{
	if (!n)
		return 0;
	buf[0] = 0;
	pthread_mutex_lock(&mtx);
	hist_cerrar_pendiente(sn_reloj_ns(), false);
	size_t o = 0;
	char fecha[64] = "";
	time_t ep = (time_t)hist_epoch;
	struct tm tmv;
#ifdef _WIN32
	localtime_s(&tmv, &ep);
#else
	localtime_r(&ep, &tmv);
#endif
	strftime(fecha, sizeof(fecha), "%d/%m/%Y %H:%M", &tmv);
	int w = snprintf(buf, n, ingles ? "Sonatron by DarthPoti - songs played on stream (%s)\n\n"
					: "Sonatron by DarthPoti - canciones del directo (%s)\n\n",
			 fecha);
	o = w > 0 ? (size_t)w : 0;
	int riesgo = 0;
	for (int i = 0; i < hist_n && o + 1 < n; i++) {
		int64_t t = hist[i].t_s;
		if (hist[i].dmca == SN_DMCA_RIESGO)
			riesgo++;
		w = snprintf(buf + o, n - o, "%02d:%02d:%02d  %s  (%s)%s\n", (int)(t / 3600), (int)(t / 60 % 60),
			     (int)(t % 60), hist[i].texto, hist[i].app,
			     hist[i].dmca == SN_DMCA_RIESGO ? (ingles ? "  [!] may be copyrighted"
								     : "  [!] puede tener derechos")
							    : "");
		if (w < 0 || (size_t)w >= n - o)
			break;
		o += (size_t)w;
	}
	if (o + 1 < n)
		snprintf(buf + o, n - o,
			 ingles ? "\nTotal: %d songs. Possibly copyrighted: %d.\n"
				: "\nTotal: %d canciones. Con posibles derechos: %d.\n",
			 hist_n, riesgo);
	int total = hist_n;
	hist_n = 0;
	hist_activo = false;
	pthread_mutex_unlock(&mtx);
	return total;
}
