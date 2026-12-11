/*
 * Sonatron by DarthPoti - lector de Linux: MPRIS por D-Bus (sin playerctl)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Escucha en el bus de sesion a todos los reproductores que cumplen MPRIS
 * (Spotify, Firefox, Chrome/Chromium/Brave, VLC, Rhythmbox, Elisa, mpv con
 * mpris...). Solo trabaja cuando un reproductor avisa de un cambio; la
 * posicion se corrige cada 10 s mientras suena.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* pthread_timedjoin_np */
#endif
#include "../lector.h"
#include "../nucleo.h"
#include <gio/gio.h>
#include <pthread.h>
#include <string.h>
#include <time.h>

#define PREFIJO_BUS "org.mpris.MediaPlayer2."
#define RUTA "/org/mpris/MediaPlayer2"
#define IFACE_PLAYER "org.mpris.MediaPlayer2.Player"
#define MAXJ 16

struct jugador {
	bool usado;
	char bus[160];   /* org.mpris.MediaPlayer2.spotify */
	char owner[64];  /* :1.42 */
	char trackid[256];
	sn_sesion s;
};

static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER; /* solo protege jug[] para orden() */
static struct jugador jug[MAXJ];
static GDBusConnection *conn = NULL;
static GMainContext *ctx = NULL;
static GMainLoop *loop = NULL;
static pthread_t hilo;
static bool hilo_vivo = false;
static volatile int parar = 0;
static char estado[256] = "sin iniciar";

const char *sn_sistema_estado(void)
{
	return estado;
}

static struct jugador *por_owner(const char *owner)
{
	for (int i = 0; i < MAXJ; i++)
		if (jug[i].usado && !strcmp(jug[i].owner, owner))
			return &jug[i];
	return NULL;
}

static struct jugador *por_bus(const char *bus)
{
	for (int i = 0; i < MAXJ; i++)
		if (jug[i].usado && !strcmp(jug[i].bus, bus))
			return &jug[i];
	return NULL;
}

static void publicar(struct jugador *j)
{
	sn_nucleo_actualizar(&j->s);
}

static void leer_metadata(struct jugador *j, GVariant *md)
{
	GVariantIter it;
	const char *k;
	GVariant *v;
	char titulo[512] = "", artista[512] = "", album[256] = "", url[1024] = "", track[256] = "";
	int64_t dur = 0;
	g_variant_iter_init(&it, md);
	while (g_variant_iter_next(&it, "{&sv}", &k, &v)) {
		if (!strcmp(k, "xesam:title") && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) {
			sn_copiar(titulo, sizeof(titulo), g_variant_get_string(v, NULL));
		} else if (!strcmp(k, "xesam:artist")) {
			if (g_variant_is_of_type(v, G_VARIANT_TYPE_STRING_ARRAY)) {
				gsize n = 0;
				const gchar **a = g_variant_get_strv(v, &n);
				for (gsize i = 0; i < n; i++) {
					if (i)
						g_strlcat(artista, ", ", sizeof(artista));
					g_strlcat(artista, a[i], sizeof(artista));
				}
				g_free(a);
			} else if (g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) {
				sn_copiar(artista, sizeof(artista), g_variant_get_string(v, NULL));
			}
		} else if (!strcmp(k, "xesam:album") && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) {
			sn_copiar(album, sizeof(album), g_variant_get_string(v, NULL));
		} else if (!strcmp(k, "mpris:artUrl") && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) {
			const char *u = g_variant_get_string(v, NULL);
			/* Spotify antiguo daba open.spotify.com/image, que ya no sirve */
			const char *viejo = "https://open.spotify.com/image/";
			if (!strncmp(u, viejo, strlen(viejo)))
				g_snprintf(url, sizeof(url), "https://i.scdn.co/image/%s", u + strlen(viejo));
			else
				sn_copiar(url, sizeof(url), u);
		} else if (!strcmp(k, "mpris:length")) {
			if (g_variant_is_of_type(v, G_VARIANT_TYPE_INT64))
				dur = g_variant_get_int64(v) / 1000;
			else if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT64))
				dur = (int64_t)(g_variant_get_uint64(v) / 1000);
			else if (g_variant_is_of_type(v, G_VARIANT_TYPE_DOUBLE))
				dur = (int64_t)(g_variant_get_double(v) / 1000);
		} else if (!strcmp(k, "mpris:trackid")) {
			if (g_variant_is_of_type(v, G_VARIANT_TYPE_OBJECT_PATH) ||
			    g_variant_is_of_type(v, G_VARIANT_TYPE_STRING))
				sn_copiar(track, sizeof(track), g_variant_get_string(v, NULL));
		}
		g_variant_unref(v);
	}
	if (!*artista)
		sn_limpiar_titulo(artista, sizeof(artista), titulo, sizeof(titulo));
	bool otra = strcmp(titulo, j->s.titulo) || strcmp(artista, j->s.artista);
	sn_copiar(j->s.titulo, sizeof(j->s.titulo), titulo);
	sn_copiar(j->s.artista, sizeof(j->s.artista), artista);
	sn_copiar(j->s.album, sizeof(j->s.album), album);
	sn_copiar(j->s.portada_url, sizeof(j->s.portada_url), url);
	j->s.dur_ms = dur;
	pthread_mutex_lock(&mtx);
	sn_copiar(j->trackid, sizeof(j->trackid), track);
	pthread_mutex_unlock(&mtx);
	if (otra) {
		j->s.pos_ms = 0;
		j->s.pos_t_ns = sn_reloj_ns();
	}
}

static void leer_estado(struct jugador *j, const char *st)
{
	j->s.estado = !strcmp(st, "Playing") ? SN_SONANDO : !strcmp(st, "Paused") ? SN_PAUSA : SN_PARADO;
}

static void leer_props(struct jugador *j, GVariant *props)
{
	GVariantIter it;
	const char *k;
	GVariant *v;
	g_variant_iter_init(&it, props);
	while (g_variant_iter_next(&it, "{&sv}", &k, &v)) {
		if (!strcmp(k, "Metadata") && g_variant_is_of_type(v, G_VARIANT_TYPE_VARDICT))
			leer_metadata(j, v);
		else if (!strcmp(k, "PlaybackStatus") && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING))
			leer_estado(j, g_variant_get_string(v, NULL));
		else if (!strcmp(k, "Position") && g_variant_is_of_type(v, G_VARIANT_TYPE_INT64)) {
			j->s.pos_ms = g_variant_get_int64(v) / 1000;
			j->s.pos_t_ns = sn_reloj_ns();
		}
		g_variant_unref(v);
	}
}

static void pedir_posicion(struct jugador *j);

static void al_getall(GObject *src, GAsyncResult *res, gpointer data)
{
	char *bus = data;
	GError *err = NULL;
	GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
	struct jugador *j = por_bus(bus);
	if (r && j) {
		GVariant *props = g_variant_get_child_value(r, 0);
		leer_props(j, props);
		g_variant_unref(props);
		publicar(j);
	} else if (err) {
		sn_log(SN_LOG_DEBUG, "MPRIS: %s no responde: %s", bus, err->message);
	}
	if (r)
		g_variant_unref(r);
	g_clear_error(&err);
	g_free(bus);
}

static void al_identity(GObject *src, GAsyncResult *res, gpointer data)
{
	char *bus = data;
	GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, NULL);
	struct jugador *j = por_bus(bus);
	if (r && j) {
		GVariant *v = NULL;
		g_variant_get(r, "(v)", &v);
		if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING) && *g_variant_get_string(v, NULL)) {
			/* nombre conocido (Spotify, Firefox...) antes que el que da la app */
			const char *idn = g_variant_get_string(v, NULL);
			char final[128];
			if (!sn_nombre_conocido(j->bus, final, sizeof(final)) &&
			    !sn_nombre_conocido(idn, final, sizeof(final)))
				sn_copiar(final, sizeof(final), idn);
			sn_copiar(j->s.app, sizeof(j->s.app), final);
			if (*j->s.titulo)
				publicar(j);
		}
		if (v)
			g_variant_unref(v);
		g_variant_unref(r);
	}
	g_free(bus);
}

static void refrescar(struct jugador *j)
{
	g_dbus_connection_call(conn, j->bus, RUTA, "org.freedesktop.DBus.Properties", "GetAll",
			       g_variant_new("(s)", IFACE_PLAYER), G_VARIANT_TYPE("(a{sv})"),
			       G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, NULL, al_getall, g_strdup(j->bus));
}

static void quitar(const char *bus);

/* «org.mpris.MediaPlayer2.vlc.instance123» -> largo de «...vlc» (0 si no) */
static size_t base_instancia(const char *bus)
{
	const char *p = strstr(bus, ".instance");
	return p ? (size_t)(p - bus) : 0;
}

static void anadir(const char *bus, const char *owner)
{
	if (!g_str_has_prefix(bus, PREFIJO_BUS))
		return;
	/* playerctld solo repite al reproductor activo: duplicaria */
	if (!strcmp(bus, PREFIJO_BUS "playerctld"))
		return;
	struct jugador *j = por_bus(bus);
	struct jugador *alias = por_owner(owner);
	/* VLC publica «vlc» y «vlc.instanceNNN» a la vez: nos quedamos con el
	 * nombre corto. (Chromium solo usa nombres .instance: esos se quedan.) */
	size_t lb = base_instancia(bus);
	if (!j && lb) {
		char base[160];
		sn_copiar(base, sizeof(base), bus);
		base[lb] = 0;
		if (por_bus(base))
			return;
	}
	if (!j && !lb) {
		for (int i = 0; i < MAXJ; i++) {
			size_t li = jug[i].usado ? base_instancia(jug[i].bus) : 0;
			if (li && li == strlen(bus) && !strncmp(jug[i].bus, bus, li)) {
				char viejo[160];
				sn_copiar(viejo, sizeof(viejo), jug[i].bus);
				quitar(viejo);
			}
		}
	}
	if (!j && alias) {
		/* el mismo programa con dos nombres (VLC: vlc y vlc.instanceNNN) */
		sn_log(SN_LOG_DEBUG, "MPRIS: %s es otro nombre de %s", bus, alias->bus);
		return;
	}
	if (!j) {
		pthread_mutex_lock(&mtx);
		for (int i = 0; i < MAXJ; i++)
			if (!jug[i].usado) {
				j = &jug[i];
				memset(j, 0, sizeof(*j));
				j->usado = true;
				sn_copiar(j->bus, sizeof(j->bus), bus);
				break;
			}
		pthread_mutex_unlock(&mtx);
		if (!j)
			return;
		g_snprintf(j->s.id, sizeof(j->s.id), SN_ID_MPRIS "%s", bus + strlen(PREFIJO_BUS));
		sn_nombre_app(bus, j->s.app, sizeof(j->s.app));
		j->s.origen = SN_OR_SISTEMA;
		j->s.pos_ms = -1;
		sn_log(SN_LOG_INFO, "MPRIS: reproductor visto: %s", bus);
	}
	sn_copiar(j->owner, sizeof(j->owner), owner);
	g_dbus_connection_call(conn, bus, RUTA, "org.freedesktop.DBus.Properties", "Get",
			       g_variant_new("(ss)", "org.mpris.MediaPlayer2", "Identity"), G_VARIANT_TYPE("(v)"),
			       G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, NULL, al_identity, g_strdup(bus));
	refrescar(j);
}

static void quitar(const char *bus)
{
	struct jugador *j = por_bus(bus);
	if (!j)
		return;
	char id[192];
	sn_copiar(id, sizeof(id), j->s.id);
	pthread_mutex_lock(&mtx);
	j->usado = false;
	pthread_mutex_unlock(&mtx);
	sn_log(SN_LOG_INFO, "MPRIS: reproductor cerrado: %s", bus);
	sn_nucleo_quitar(id);
}

static void al_owner(GDBusConnection *c, const gchar *sender, const gchar *path, const gchar *iface,
		     const gchar *signal, GVariant *params, gpointer data)
{
	const char *name, *viejo, *nuevo;
	g_variant_get(params, "(&s&s&s)", &name, &viejo, &nuevo);
	if (*nuevo)
		anadir(name, nuevo);
	else
		quitar(name);
}

static void al_props(GDBusConnection *c, const gchar *sender, const gchar *path, const gchar *iface,
		     const gchar *signal, GVariant *params, gpointer data)
{
	const char *ifc;
	GVariant *cambiadas = NULL, *invalidadas = NULL;
	g_variant_get(params, "(&s@a{sv}@as)", &ifc, &cambiadas, &invalidadas);
	struct jugador *j = sender ? por_owner(sender) : NULL;
	if (j && !strcmp(ifc, IFACE_PLAYER)) {
		int antes = j->s.estado;
		leer_props(j, cambiadas);
		/* algunos (Chromium) solo invalidan: pedirlo todo */
		if (g_variant_n_children(invalidadas) > 0)
			refrescar(j);
		else {
			if (j->s.estado != antes)
				pedir_posicion(j);
			publicar(j);
		}
	}
	if (cambiadas)
		g_variant_unref(cambiadas);
	if (invalidadas)
		g_variant_unref(invalidadas);
}

static void al_seeked(GDBusConnection *c, const gchar *sender, const gchar *path, const gchar *iface,
		      const gchar *signal, GVariant *params, gpointer data)
{
	struct jugador *j = sender ? por_owner(sender) : NULL;
	if (!j || !g_variant_is_of_type(params, G_VARIANT_TYPE("(x)")))
		return;
	gint64 pos;
	g_variant_get(params, "(x)", &pos);
	j->s.pos_ms = pos / 1000;
	j->s.pos_t_ns = sn_reloj_ns();
	publicar(j);
}

static void al_posicion(GObject *src, GAsyncResult *res, gpointer data)
{
	char *bus = data;
	GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, NULL);
	struct jugador *j = por_bus(bus);
	if (r && j) {
		GVariant *v = NULL;
		g_variant_get(r, "(v)", &v);
		if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_INT64)) {
			j->s.pos_ms = g_variant_get_int64(v) / 1000;
			j->s.pos_t_ns = sn_reloj_ns();
			publicar(j);
		}
		if (v)
			g_variant_unref(v);
	}
	if (r)
		g_variant_unref(r);
	g_free(bus);
}

static void pedir_posicion(struct jugador *j)
{
	g_dbus_connection_call(conn, j->bus, RUTA, "org.freedesktop.DBus.Properties", "Get",
			       g_variant_new("(ss)", IFACE_PLAYER, "Position"), G_VARIANT_TYPE("(v)"),
			       G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, NULL, al_posicion, g_strdup(j->bus));
}

static gboolean cada_10s(gpointer d)
{
	for (int i = 0; i < MAXJ; i++)
		if (jug[i].usado && jug[i].s.estado == SN_SONANDO)
			pedir_posicion(&jug[i]);
	return G_SOURCE_CONTINUE;
}

static void *principal(void *arg)
{
	GError *err = NULL;
	g_main_context_push_thread_default(ctx);
	conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
	if (!conn) {
		g_snprintf(estado, sizeof(estado), "sin bus de sesion D-Bus: %s", err ? err->message : "?");
		sn_log(SN_LOG_AVISO, "MPRIS: %s", estado);
		g_clear_error(&err);
		g_main_context_pop_thread_default(ctx);
		return NULL;
	}
	guint s1 = g_dbus_connection_signal_subscribe(conn, "org.freedesktop.DBus", "org.freedesktop.DBus",
						      "NameOwnerChanged", "/org/freedesktop/DBus", "org.mpris.MediaPlayer2",
						      G_DBUS_SIGNAL_FLAGS_MATCH_ARG0_NAMESPACE, al_owner, NULL, NULL);
	guint s2 = g_dbus_connection_signal_subscribe(conn, NULL, "org.freedesktop.DBus.Properties",
						      "PropertiesChanged", RUTA, IFACE_PLAYER, G_DBUS_SIGNAL_FLAGS_NONE,
						      al_props, NULL, NULL);
	guint s3 = g_dbus_connection_signal_subscribe(conn, NULL, IFACE_PLAYER, "Seeked", RUTA, NULL,
						      G_DBUS_SIGNAL_FLAGS_NONE, al_seeked, NULL, NULL);
	GVariant *r = g_dbus_connection_call_sync(conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
						  "org.freedesktop.DBus", "ListNames", NULL, G_VARIANT_TYPE("(as)"),
						  G_DBUS_CALL_FLAGS_NONE, 2000, NULL, &err);
	int vistos = 0;
	if (r) {
		GVariantIter *it;
		const char *name;
		g_variant_get(r, "(as)", &it);
		while (g_variant_iter_next(it, "&s", &name)) {
			if (!g_str_has_prefix(name, PREFIJO_BUS))
				continue;
			GVariant *o = g_dbus_connection_call_sync(conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
								  "org.freedesktop.DBus", "GetNameOwner",
								  g_variant_new("(s)", name), G_VARIANT_TYPE("(s)"),
								  G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
			if (o) {
				const char *owner;
				g_variant_get(o, "(&s)", &owner);
				anadir(name, owner);
				vistos++;
				g_variant_unref(o);
			}
		}
		g_variant_iter_free(it);
		g_variant_unref(r);
	}
	g_clear_error(&err);
	g_snprintf(estado, sizeof(estado), "MPRIS (D-Bus) activo");
	sn_log(SN_LOG_INFO, "MPRIS: escuchando el bus de sesion (%d reproductores al empezar)", vistos);
	GSource *t = g_timeout_source_new_seconds(10);
	g_source_set_callback(t, cada_10s, NULL, NULL);
	g_source_attach(t, ctx);
	if (!parar)
		g_main_loop_run(loop);
	g_source_destroy(t);
	g_source_unref(t);
	g_dbus_connection_signal_unsubscribe(conn, s1);
	g_dbus_connection_signal_unsubscribe(conn, s2);
	g_dbus_connection_signal_unsubscribe(conn, s3);
	/* vaciar lo pendiente (respuestas que lleguen tarde) */
	while (g_main_context_iteration(ctx, FALSE))
		;
	g_object_unref(conn);
	conn = NULL;
	g_main_context_pop_thread_default(ctx);
	return NULL;
}

bool sn_sistema_iniciar(void)
{
	if (hilo_vivo)
		return true;
	parar = 0;
	memset(jug, 0, sizeof(jug));
	ctx = g_main_context_new();
	loop = g_main_loop_new(ctx, FALSE);
	if (pthread_create(&hilo, NULL, principal, NULL) != 0) {
		g_main_loop_unref(loop);
		g_main_context_unref(ctx);
		loop = NULL;
		ctx = NULL;
		return false;
	}
	hilo_vivo = true;
	return true;
}

static gboolean salir(gpointer d)
{
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

void sn_sistema_parar(void)
{
	if (!hilo_vivo)
		return;
	parar = 1;
	g_main_context_invoke(ctx, salir, NULL);
	g_main_loop_quit(loop);
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 1;
	if (pthread_timedjoin_np(hilo, NULL, &ts) != 0) {
		/* no esperamos mas: el modulo esta fijado y el hilo acabara solo */
		sn_log(SN_LOG_AVISO, "MPRIS: el hilo no acabo a tiempo; se suelta");
		pthread_detach(hilo);
	} else {
		g_main_loop_unref(loop);
		g_main_context_unref(ctx);
	}
	hilo_vivo = false;
	loop = NULL;
	ctx = NULL;
	sn_nucleo_quitar_prefijo(SN_ID_MPRIS);
}

bool sn_sistema_orden(const char *id, int orden, int64_t arg)
{
	GDBusConnection *c = conn;
	if (!c || !id)
		return false;
	char bus[160] = "", track[256] = "";
	pthread_mutex_lock(&mtx);
	for (int i = 0; i < MAXJ; i++)
		if (jug[i].usado && !strcmp(jug[i].s.id, id)) {
			sn_copiar(bus, sizeof(bus), jug[i].bus);
			sn_copiar(track, sizeof(track), jug[i].trackid);
		}
	pthread_mutex_unlock(&mtx);
	if (!*bus)
		return false;
	const char *metodo = NULL;
	GVariant *params = NULL;
	switch (orden) {
	case SN_ORDEN_PAUSA:
		metodo = "PlayPause";
		break;
	case SN_ORDEN_SIGUIENTE:
		metodo = "Next";
		break;
	case SN_ORDEN_ANTERIOR:
		metodo = "Previous";
		break;
	case SN_ORDEN_PLAY:
		metodo = "Play";
		break;
	case SN_ORDEN_PARAR_MUSICA:
		metodo = "Pause";
		break;
	case SN_ORDEN_IR:
		if (!*track || !g_variant_is_object_path(track))
			return false;
		metodo = "SetPosition";
		params = g_variant_new("(ox)", track, (gint64)arg * 1000);
		break;
	default:
		return false;
	}
	g_dbus_connection_call(c, bus, RUTA, IFACE_PLAYER, metodo, params, NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START,
			       2000, NULL, NULL, NULL);
	return true;
}
