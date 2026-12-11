/*
 * Sonatron by DarthPoti - lector de archivo de texto (los tres sistemas)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Para programas de radio (ZaraRadio, RadioBoss, mAirList...) o cualquier
 * cosa que escriba la cancion en un .txt. Se mira una vez por segundo solo
 * la fecha del archivo; se lee cuando cambia. Primera linea con texto; el
 * patron separa artista y titulo ({artista} - {titulo} de serie).
 * Admite UTF-8, UTF-16 (con BOM) y Windows-1252.
 */
#include "lector.h"
#include "nucleo.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

static pthread_t hilo;
static bool vivo = false;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static bool parar = false, acabado = false;
static char ruta[1024], patron[256], nombre[128];
static int minutos_inactivo = 0;

#define ID_ARCHIVO SN_ID_ARCHIVO "texto"

static FILE *abrir(const char *r)
{
#ifdef _WIN32
	wchar_t w[1024];
	if (!MultiByteToWideChar(CP_UTF8, 0, r, -1, w, 1024))
		return NULL;
	return _wfopen(w, L"rb");
#else
	return fopen(r, "rb");
#endif
}

static bool fecha(const char *r, int64_t *mt, int64_t *tam)
{
#ifdef _WIN32
	wchar_t w[1024];
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (!MultiByteToWideChar(CP_UTF8, 0, r, -1, w, 1024) || !GetFileAttributesExW(w, GetFileExInfoStandard, &d))
		return false;
	*mt = ((int64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
	*tam = ((int64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
	return true;
#else
	struct stat st;
	if (stat(r, &st) != 0)
		return false;
#ifdef __APPLE__
	*mt = (int64_t)st.st_mtime * 1000000000ll + st.st_mtimespec.tv_nsec;
#else
	*mt = (int64_t)st.st_mtime * 1000000000ll + st.st_mtim.tv_nsec;
#endif
	*tam = (int64_t)st.st_size;
	return true;
#endif
}

static bool utf8_valido(const unsigned char *s, size_t n)
{
	for (size_t i = 0; i < n;) {
		unsigned char c = s[i];
		size_t l = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
		if (!l || i + l > n)
			return false;
		for (size_t k = 1; k < l; k++)
			if ((s[i + k] & 0xC0) != 0x80)
				return false;
		i += l;
	}
	return true;
}

static size_t poner_utf8(char *o, uint32_t cp)
{
	if (cp < 0x80) {
		o[0] = (char)cp;
		return 1;
	}
	if (cp < 0x800) {
		o[0] = (char)(0xC0 | (cp >> 6));
		o[1] = (char)(0x80 | (cp & 0x3F));
		return 2;
	}
	if (cp < 0x10000) {
		o[0] = (char)(0xE0 | (cp >> 12));
		o[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
		o[2] = (char)(0x80 | (cp & 0x3F));
		return 3;
	}
	o[0] = (char)(0xF0 | (cp >> 18));
	o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
	o[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
	o[3] = (char)(0x80 | (cp & 0x3F));
	return 4;
}

/* Pasa el contenido a UTF-8 (devuelve memoria propia). Publico para pruebas. */
char *sn_texto_a_utf8(const unsigned char *b, size_t n);
char *sn_texto_a_utf8(const unsigned char *b, size_t n)
{
	char *o = malloc(n * 3 + 8);
	if (!o)
		return NULL;
	size_t k = 0;
	if (n >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
		bool le = b[0] == 0xFF;
		for (size_t i = 2; i + 1 < n; i += 2) {
			uint32_t u = le ? (uint32_t)(b[i] | (b[i + 1] << 8)) : (uint32_t)((b[i] << 8) | b[i + 1]);
			if (u >= 0xD800 && u < 0xDC00 && i + 3 < n) {
				uint32_t u2 = le ? (uint32_t)(b[i + 2] | (b[i + 3] << 8))
						 : (uint32_t)((b[i + 2] << 8) | b[i + 3]);
				u = 0x10000 + ((u - 0xD800) << 10) + (u2 - 0xDC00);
				i += 2;
			}
			k += poner_utf8(o + k, u);
		}
	} else {
		size_t ini = (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) ? 3 : 0;
		if (utf8_valido(b + ini, n - ini)) {
			memcpy(o, b + ini, n - ini);
			k = n - ini;
		} else {
			/* Windows-1252: 0x80-0x9F tienen su tabla; el resto es Latin-1 */
			static const uint16_t t[32] = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
						       0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
						       0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
						       0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
			for (size_t i = 0; i < n; i++) {
				uint32_t c = b[i];
				if (c >= 0x80 && c < 0xA0)
					c = t[c - 0x80];
				k += poner_utf8(o + k, c);
			}
		}
	}
	o[k] = 0;
	return o;
}

/* Primera linea con texto; si es XML, <Title> y <Artist>. Publico para pruebas. */
bool sn_archivo_analizar(const char *texto, const char *pat, char *art, size_t na, char *tit, size_t nt);
static bool etiqueta(const char *t, const char *nom, char *out, size_t n)
{
	char a[64], c[64];
	snprintf(a, sizeof(a), "<%s>", nom);
	snprintf(c, sizeof(c), "</%s>", nom);
	/* sin mayusculas */
	const char *p = NULL;
	size_t la = strlen(a);
	for (const char *q = t; *q && !p; q++) {
		size_t i = 0;
		while (i < la && q[i] && ((q[i] | 32) == (a[i] | 32)))
			i++;
		if (i == la)
			p = q + la;
	}
	if (!p)
		return false;
	const char *f = p;
	size_t lc = strlen(c);
	while (*f) {
		size_t i = 0;
		while (i < lc && f[i] && ((f[i] | 32) == (c[i] | 32)))
			i++;
		if (i == lc)
			break;
		f++;
	}
	size_t l = (size_t)(f - p);
	char tmp[1024];
	if (l >= sizeof(tmp))
		l = sizeof(tmp) - 1;
	memcpy(tmp, p, l);
	tmp[l] = 0;
	sn_copiar(out, n, tmp);
	return true;
}

bool sn_archivo_analizar(const char *texto, const char *pat, char *art, size_t na, char *tit, size_t nt)
{
	art[0] = tit[0] = 0;
	if (strchr(texto, '<') && etiqueta(texto, "Title", tit, nt)) {
		etiqueta(texto, "Artist", art, na);
		return *tit != 0;
	}
	const char *p = texto;
	while (*p) {
		const char *f = p;
		while (*f && *f != '\n' && *f != '\r')
			f++;
		char linea[1024];
		size_t l = (size_t)(f - p);
		if (l >= sizeof(linea))
			l = sizeof(linea) - 1;
		memcpy(linea, p, l);
		linea[l] = 0;
		char *s = linea;
		while (*s == ' ' || *s == '\t')
			s++;
		if (*s) {
			if (!pat || !*pat)
				pat = "{artista} - {titulo}";
			if (!sn_patron_casar(pat, s, art, na, tit, nt, NULL, 0)) {
				/* sin separador: toda la linea es el titulo */
				art[0] = 0;
				sn_copiar(tit, nt, s);
				size_t lt = strlen(tit);
				while (lt && (unsigned char)tit[lt - 1] <= ' ')
					tit[--lt] = 0;
			}
			return *tit != 0;
		}
		p = *f ? f + 1 : f;
	}
	return false;
}

static void *principal(void *arg)
{
	int64_t mt_ant = -1, tam_ant = -1;
	time_t ult_cambio = time(NULL);
	char ult_texto[1100] = "";
	bool publicado = false;
	pthread_mutex_lock(&mtx);
	while (!parar) {
		char r[1024], pat[256], nom[128];
		int inact = minutos_inactivo;
		sn_copiar(r, sizeof(r), ruta);
		sn_copiar(pat, sizeof(pat), patron);
		sn_copiar(nom, sizeof(nom), nombre);
		pthread_mutex_unlock(&mtx);

		int64_t mt, tam;
		bool existe = fecha(r, &mt, &tam);
		bool hay = false;
		if (existe && (mt != mt_ant || tam != tam_ant)) {
			mt_ant = mt;
			tam_ant = tam;
			FILE *f = abrir(r);
			unsigned char buf[16384];
			size_t n = f ? fread(buf, 1, sizeof(buf), f) : 0;
			if (f)
				fclose(f);
			char *u = sn_texto_a_utf8(buf, n);
			sn_sesion s;
			memset(&s, 0, sizeof(s));
			if (u && sn_archivo_analizar(u, pat, s.artista, sizeof(s.artista), s.titulo, sizeof(s.titulo))) {
				char texto[1100];
				snprintf(texto, sizeof(texto), "%s\x1f%s", s.artista, s.titulo);
				if (strcmp(texto, ult_texto)) {
					sn_copiar(ult_texto, sizeof(ult_texto), texto);
					ult_cambio = time(NULL);
				}
				sn_copiar(s.id, sizeof(s.id), ID_ARCHIVO);
				sn_copiar(s.app, sizeof(s.app), *nom ? nom : "Radio");
				s.estado = SN_SONANDO;
				s.origen = SN_OR_ARCHIVO;
				s.pos_ms = -1;
				sn_nucleo_actualizar(&s);
				publicado = true;
				hay = true;
			} else if (publicado) {
				sn_nucleo_quitar(ID_ARCHIVO);
				publicado = false;
				ult_texto[0] = 0;
			}
			free(u);
			(void)hay;
		} else if (!existe && publicado) {
			sn_nucleo_quitar(ID_ARCHIVO);
			publicado = false;
			mt_ant = tam_ant = -1;
			ult_texto[0] = 0;
		}
		if (publicado && inact > 0 && time(NULL) - ult_cambio > (time_t)inact * 60) {
			sn_nucleo_quitar(ID_ARCHIVO);
			publicado = false;
			/* se vuelve a mostrar cuando cambie el archivo */
		}

		pthread_mutex_lock(&mtx);
		if (parar)
			break;
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		ts.tv_sec += 1;
		pthread_cond_timedwait(&cond, &mtx, &ts);
	}
	pthread_mutex_unlock(&mtx);
	if (publicado)
		sn_nucleo_quitar(ID_ARCHIVO);
	pthread_mutex_lock(&mtx);
	acabado = true;
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&mtx);
	return NULL;
}

bool sn_archivo_iniciar(const char *r, const char *pat, const char *nom, int minutos)
{
	pthread_mutex_lock(&mtx);
	sn_copiar(ruta, sizeof(ruta), r);
	sn_copiar(patron, sizeof(patron), pat);
	sn_copiar(nombre, sizeof(nombre), nom);
	minutos_inactivo = minutos;
	pthread_mutex_unlock(&mtx);
	if (vivo)
		return true; /* ya corre: coge los ajustes nuevos en el siguiente segundo */
	if (!r || !*r)
		return false;
	parar = false;
	acabado = false;
	if (pthread_create(&hilo, NULL, principal, NULL) != 0)
		return false;
	vivo = true;
	sn_log(SN_LOG_INFO, "Archivo: leyendo la cancion de %s", r);
	return true;
}

void sn_archivo_parar(void)
{
	if (!vivo)
		return;
	pthread_mutex_lock(&mtx);
	parar = true;
	pthread_cond_broadcast(&cond);
	/* acaba enseguida salvo que una carpeta de red se haya quedado colgada:
	 * entonces no se espera mas de 1,5 s (el hilo acabara solo) */
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 1;
	ts.tv_nsec += 500000000;
	if (ts.tv_nsec >= 1000000000) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000;
	}
	while (!acabado)
		if (pthread_cond_timedwait(&cond, &mtx, &ts) != 0)
			break;
	bool fin = acabado;
	pthread_mutex_unlock(&mtx);
	if (fin)
		pthread_join(hilo, NULL);
	else {
		sn_log(SN_LOG_AVISO, "Archivo: el archivo no responde; se suelta el hilo");
		pthread_detach(hilo);
	}
	vivo = false;
}
