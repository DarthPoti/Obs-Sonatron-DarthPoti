/*
 * Sonatron by DarthPoti - lector de macOS: "Now Playing" del sistema
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Desde macOS 15.4 Apple solo deja leer «Now Playing» (MediaRemote) a
 * programas del propio sistema. Por eso la lectura la hace un ayudante
 * nuestro (sonatron-mr.dylib) que se carga dentro de /usr/bin/perl, un
 * programa del sistema que si tiene permiso. Funciona igual en macOS 11-15.
 *
 * El ayudante manda una linea JSON por cambio por su salida y recibe las
 * ordenes por su entrada («toggle», «next»...). Si OBS se cierra, su
 * entrada se cierra y el ayudante sale solo. Este archivo es POSIX puro
 * (tambien se compila en Linux para las pruebas, con un ayudante falso).
 */
#include "../lector.h"
#include "../nucleo.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static char ruta_script[1024] = "", ruta_dylib[1024] = "";
static char estado[256] = "sin iniciar";
static pthread_t hilo;
static bool vivo = false;
static volatile int parar = 0;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static pid_t pid_ayudante = 0;
static int fd_ordenes = -1;
static char id_actual[192] = "";

void sn_mac_rutas(const char *script, const char *dylib);
void sn_mac_rutas(const char *script, const char *dylib)
{
	sn_copiar(ruta_script, sizeof(ruta_script), script);
	sn_copiar(ruta_dylib, sizeof(ruta_dylib), dylib);
}

const char *sn_sistema_estado(void)
{
	return estado;
}

/* ---- JSON plano: {"clave": "texto" | numero | true/false, ...} ---- */

struct campo {
	char clave[24];
	char *valor; /* texto ya decodificado (numeros tal cual) */
};

static size_t poner_utf8(char *o, unsigned cp)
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

static unsigned hex4(const char *p)
{
	unsigned v = 0;
	for (int i = 0; i < 4; i++) {
		char c = p[i];
		v <<= 4;
		if (c >= '0' && c <= '9')
			v |= (unsigned)(c - '0');
		else if (c >= 'a' && c <= 'f')
			v |= (unsigned)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			v |= (unsigned)(c - 'A' + 10);
		else
			return 0xFFFFFFFF;
	}
	return v;
}

/* decodifica en el sitio la cadena que empieza en *p (tras la comilla) */
static char *leer_cadena(char **p)
{
	char *s = *p, *o = *p;
	char *ini = o;
	while (*s && *s != '"') {
		if (*s == '\\' && s[1]) {
			s++;
			switch (*s) {
			case 'n':
				*o++ = '\n';
				break;
			case 't':
				*o++ = '\t';
				break;
			case 'r':
				*o++ = '\r';
				break;
			case 'b':
			case 'f':
				break;
			case 'u': {
				if (strlen(s) < 5)
					break;
				unsigned cp = hex4(s + 1);
				s += 4;
				if (cp >= 0xD800 && cp < 0xDC00 && s[1] == '\\' && s[2] == 'u') {
					unsigned c2 = hex4(s + 3);
					if (c2 >= 0xDC00 && c2 < 0xE000) {
						cp = 0x10000 + ((cp - 0xD800) << 10) + (c2 - 0xDC00);
						s += 6;
					}
				}
				if (cp != 0xFFFFFFFF && cp)
					o += poner_utf8(o, cp); /* siempre cabe: \uXXXX son 6 bytes */
				break;
			}
			default:
				*o++ = *s;
			}
			s++;
		} else {
			*o++ = *s++;
		}
	}
	if (*s == '"')
		s++;
	*o = 0;
	*p = s;
	return ini;
}

/* Publico para las pruebas. Modifica la linea. Devuelve campos leidos. */
int sn_json_plano(char *linea, struct campo *c, int max);
int sn_json_plano(char *linea, struct campo *c, int max)
{
	char *p = strchr(linea, '{');
	int n = 0;
	if (!p)
		return 0;
	p++;
	while (*p && n < max) {
		while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t')
			p++;
		if (*p != '"')
			break;
		p++;
		char *k = leer_cadena(&p);
		while (*p == ' ' || *p == ':')
			p++;
		char *v;
		if (*p == '"') {
			p++;
			v = leer_cadena(&p);
		} else {
			v = p;
			while (*p && *p != ',' && *p != '}')
				p++;
			if (*p) {
				*p = 0;
				p++;
			}
			/* quitar espacios del final */
			size_t l = strlen(v);
			while (l && (v[l - 1] == ' ' || v[l - 1] == '\n'))
				v[--l] = 0;
		}
		sn_copiar(c[n].clave, sizeof(c[n].clave), k);
		c[n].valor = v;
		n++;
	}
	return n;
}

static const char *valor(struct campo *c, int n, const char *clave)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(c[i].clave, clave))
			return c[i].valor;
	return NULL;
}

/* ---- ayudante ---- */

static uint8_t *portada = NULL;
static size_t portada_len = 0;
static char portada_mime[32] = "";

static void procesar(char *linea)
{
	struct campo c[24];
	int n = sn_json_plano(linea, c, 24);
	const char *t = valor(c, n, "t");
	if (!t)
		return;
	if (!strcmp(t, "listo")) {
		snprintf(estado, sizeof(estado), "Now Playing (MediaRemote) activo");
		sn_log(SN_LOG_INFO, "Mac: ayudante listo (%s)", valor(c, n, "info") ? valor(c, n, "info") : "");
		return;
	}
	if (!strcmp(t, "error")) {
		const char *m = valor(c, n, "msg");
		snprintf(estado, sizeof(estado), "ayudante: %s", m ? m : "error");
		sn_log(SN_LOG_AVISO, "Mac: %s", estado);
		return;
	}
	if (!strcmp(t, "nada")) {
		if (*id_actual)
			sn_nucleo_quitar(id_actual);
		id_actual[0] = 0;
		return;
	}
	if (strcmp(t, "pista"))
		return;
	sn_sesion s;
	memset(&s, 0, sizeof(s));
	const char *id = valor(c, n, "id");
	snprintf(s.id, sizeof(s.id), SN_ID_MAC "%s", id && *id ? id : "sistema");
	char anterior[192];
	sn_copiar(anterior, sizeof(anterior), id_actual);
	sn_copiar(id_actual, sizeof(id_actual), s.id);
	const char *app = valor(c, n, "app");
	char conocido[128];
	if (sn_nombre_conocido(id, conocido, sizeof(conocido)))
		sn_copiar(s.app, sizeof(s.app), conocido);
	else
		sn_copiar(s.app, sizeof(s.app), app && *app ? app : "");
	sn_copiar(s.titulo, sizeof(s.titulo), valor(c, n, "titulo"));
	sn_copiar(s.artista, sizeof(s.artista), valor(c, n, "artista"));
	sn_copiar(s.album, sizeof(s.album), valor(c, n, "album"));
	if (!*s.artista)
		sn_limpiar_titulo(s.artista, sizeof(s.artista), s.titulo, sizeof(s.titulo));
	const char *e = valor(c, n, "estado");
	s.estado = e ? atoi(e) : SN_SONANDO;
	const char *pos = valor(c, n, "pos"), *dur = valor(c, n, "dur");
	s.pos_ms = pos ? atoll(pos) : -1;
	s.dur_ms = dur ? atoll(dur) : 0;
	s.pos_t_ns = sn_reloj_ns();
	s.origen = SN_OR_SISTEMA;
	const char *b64 = valor(c, n, "portada");
	if (b64) {
		size_t max = strlen(b64) * 3 / 4 + 4;
		uint8_t *nueva = malloc(max);
		if (nueva) {
			free(portada);
			portada = nueva;
			portada_len = sn_base64_decodificar(b64, portada, max);
			sn_copiar(portada_mime, sizeof(portada_mime), valor(c, n, "mime"));
		}
	} else if (valor(c, n, "sin_portada")) {
		free(portada);
		portada = NULL;
		portada_len = 0;
	}
	s.portada = portada;
	s.portada_len = portada_len;
	sn_copiar(s.portada_mime, sizeof(s.portada_mime), portada_mime);
	sn_nucleo_actualizar(&s);
	/* MediaRemote solo da la app activa: la anterior se quita despues de
	 * poner la nueva para que no parpadee */
	if (*anterior && strcmp(anterior, s.id))
		sn_nucleo_quitar(anterior);
}

static bool lanzar(int *fd_out)
{
	int in[2], out[2];
	if (pipe(in) || pipe(out))
		return false;
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, in[0], 0);
	posix_spawn_file_actions_adddup2(&fa, out[1], 1);
	posix_spawn_file_actions_addclose(&fa, in[1]);
	posix_spawn_file_actions_addclose(&fa, out[0]);
	pid_t pid = 0;
	int r;
	const char *prueba = getenv("SN_MR_CMD"); /* pruebas: ayudante falso */
	if (prueba) {
		char *argv[] = {"/bin/sh", "-c", (char *)prueba, NULL};
		r = posix_spawn(&pid, "/bin/sh", &fa, NULL, argv, environ);
	} else {
		char *argv[] = {"/usr/bin/perl", ruta_script, ruta_dylib, NULL};
		r = posix_spawn(&pid, "/usr/bin/perl", &fa, NULL, argv, environ);
	}
	posix_spawn_file_actions_destroy(&fa);
	close(in[0]);
	close(out[1]);
	if (r != 0) {
		close(in[1]);
		close(out[0]);
		snprintf(estado, sizeof(estado), "no se pudo lanzar el ayudante (%s)", strerror(r));
		return false;
	}
	fcntl(in[1], F_SETFD, FD_CLOEXEC);
	fcntl(out[0], F_SETFD, FD_CLOEXEC);
	/* que una escritura a un ayudante muerto no mate a OBS con SIGPIPE */
	signal(SIGPIPE, SIG_IGN);
	pthread_mutex_lock(&mtx);
	pid_ayudante = pid;
	fd_ordenes = in[1];
	pthread_mutex_unlock(&mtx);
	*fd_out = out[0];
	return true;
}

static void cerrar_ayudante(void)
{
	pthread_mutex_lock(&mtx);
	pid_t pid = pid_ayudante;
	if (fd_ordenes >= 0)
		close(fd_ordenes);
	fd_ordenes = -1;
	pid_ayudante = 0;
	pthread_mutex_unlock(&mtx);
	if (pid <= 0)
		return;
	/* al cerrar su entrada sale solo; si no, se le termina */
	for (int i = 0; i < 10; i++) {
		if (waitpid(pid, NULL, WNOHANG) == pid)
			return;
		usleep(30000);
	}
	kill(pid, SIGTERM);
	for (int i = 0; i < 10; i++) {
		if (waitpid(pid, NULL, WNOHANG) == pid)
			return;
		usleep(30000);
	}
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
}

static void *principal(void *arg)
{
	int intentos = 0;
	while (!parar && intentos < 6) {
		int fd;
		if (!lanzar(&fd)) {
			sn_log(SN_LOG_AVISO, "Mac: %s", estado);
			break;
		}
		FILE *f = fdopen(fd, "r");
		char *linea = NULL;
		size_t cap = 0;
		time_t t_ini = time(NULL);
		while (!parar && f && getline(&linea, &cap, f) > 0)
			procesar(linea);
		free(linea);
		if (f)
			fclose(f);
		cerrar_ayudante();
		if (*id_actual) {
			sn_nucleo_quitar(id_actual);
			id_actual[0] = 0;
		}
		if (parar)
			break;
		/* el ayudante se ha cerrado: reintentar con esperas crecientes */
		if (time(NULL) - t_ini > 60)
			intentos = 0;
		intentos++;
		snprintf(estado, sizeof(estado), "el ayudante se cerro; reintento %d", intentos);
		sn_log(SN_LOG_AVISO, "Mac: %s", estado);
		for (int i = 0; i < intentos * 20 && !parar; i++)
			usleep(100000);
	}
	free(portada);
	portada = NULL;
	portada_len = 0;
	return NULL;
}

bool sn_sistema_iniciar(void)
{
	if (vivo)
		return true;
	/* pruebas: rutas por variables de entorno */
	if (!*ruta_script && getenv("SN_MR_SCRIPT") && getenv("SN_MR_DYLIB"))
		sn_mac_rutas(getenv("SN_MR_SCRIPT"), getenv("SN_MR_DYLIB"));
	if (!getenv("SN_MR_CMD") && (!*ruta_script || !*ruta_dylib)) {
		snprintf(estado, sizeof(estado), "faltan los archivos del ayudante");
		return false;
	}
	parar = 0;
	if (pthread_create(&hilo, NULL, principal, NULL) != 0)
		return false;
	vivo = true;
	snprintf(estado, sizeof(estado), "arrancando el ayudante");
	return true;
}

void sn_sistema_parar(void)
{
	if (!vivo)
		return;
	parar = 1;
	/* cerrar la entrada del ayudante: sale, su salida se cierra y el hilo
	 * deja de leer */
	cerrar_ayudante(); /* como mucho ~0,6 s; despues el hilo ve el final */
	pthread_join(hilo, NULL);
	vivo = false;
	sn_nucleo_quitar_prefijo(SN_ID_MAC);
}

bool sn_sistema_orden(const char *id, int orden, int64_t arg)
{
	char cmd[64];
	switch (orden) {
	case SN_ORDEN_PAUSA:
		snprintf(cmd, sizeof(cmd), "toggle\n");
		break;
	case SN_ORDEN_SIGUIENTE:
		snprintf(cmd, sizeof(cmd), "next\n");
		break;
	case SN_ORDEN_ANTERIOR:
		snprintf(cmd, sizeof(cmd), "prev\n");
		break;
	case SN_ORDEN_PLAY:
		snprintf(cmd, sizeof(cmd), "play\n");
		break;
	case SN_ORDEN_PARAR_MUSICA:
		snprintf(cmd, sizeof(cmd), "pause\n");
		break;
	case SN_ORDEN_IR:
		snprintf(cmd, sizeof(cmd), "seek %lld\n", (long long)arg);
		break;
	default:
		return false;
	}
	(void)id;
	pthread_mutex_lock(&mtx);
	bool ok = fd_ordenes >= 0 && write(fd_ordenes, cmd, strlen(cmd)) == (ssize_t)strlen(cmd);
	pthread_mutex_unlock(&mtx);
	return ok;
}
