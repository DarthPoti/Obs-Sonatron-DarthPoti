/* Sonatron by DarthPoti - reproductor MPRIS falso para las pruebas (Linux)
 *
 * Publica org.mpris.MediaPlayer2.<nombre> y cambia de cancion cada N
 * segundos con PropertiesChanged. Atiende PlayPause/Next/Previous/Pause/Play
 * y lo escribe en la salida («ORDEN Next») para comprobar los botones.
 * uso: mpris_falso nombre segundos_por_cancion [segundos_totales]
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *xml =
	"<node>"
	" <interface name='org.mpris.MediaPlayer2'>"
	"  <property name='Identity' type='s' access='read'/>"
	"  <property name='DesktopEntry' type='s' access='read'/>"
	" </interface>"
	" <interface name='org.mpris.MediaPlayer2.Player'>"
	"  <method name='PlayPause'/><method name='Play'/><method name='Pause'/>"
	"  <method name='Next'/><method name='Previous'/><method name='Stop'/>"
	"  <method name='SetPosition'><arg type='o' direction='in'/><arg type='x' direction='in'/></method>"
	"  <signal name='Seeked'><arg type='x'/></signal>"
	"  <property name='PlaybackStatus' type='s' access='read'/>"
	"  <property name='Metadata' type='a{sv}' access='read'/>"
	"  <property name='Position' type='x' access='read'/>"
	" </interface>"
	"</node>";

static const char *canciones[][3] = {
	{"Rosalía", "Despechá", "Motomami +"},
	{"Queen", "Bohemian Rhapsody", "A Night at the Opera"},
	{"Bad Bunny", "Tití Me Preguntó", "Un Verano Sin Ti"},
	{"Daft Punk", "One More Time", "Discover"},
	{"Estopa", "Como Camarón", "Estopa"},
};
#define NC 5

static GDBusConnection *conn;
static int actual = 0;
static gboolean sonando = TRUE;
static gint64 t_inicio;
static char nombre[64];

static GVariant *metadata(void)
{
	GVariantBuilder b;
	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	char track[64];
	g_snprintf(track, sizeof(track), "/org/sonatron/track/%d", actual);
	g_variant_builder_add(&b, "{sv}", "mpris:trackid", g_variant_new_object_path(track));
	g_variant_builder_add(&b, "{sv}", "xesam:title", g_variant_new_string(canciones[actual][1]));
	const char *art[] = {canciones[actual][0], NULL};
	g_variant_builder_add(&b, "{sv}", "xesam:artist", g_variant_new_strv(art, 1));
	g_variant_builder_add(&b, "{sv}", "xesam:album", g_variant_new_string(canciones[actual][2]));
	g_variant_builder_add(&b, "{sv}", "mpris:length", g_variant_new_int64(200000000));
	char url[512];
	const char *portada = getenv("SN_PORTADA");
	if (portada) {
		g_snprintf(url, sizeof(url), "file://%s", portada);
		g_variant_builder_add(&b, "{sv}", "mpris:artUrl", g_variant_new_string(url));
	}
	return g_variant_builder_end(&b);
}

static void emitir(gboolean meta)
{
	GVariantBuilder b;
	g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
	if (meta)
		g_variant_builder_add(&b, "{sv}", "Metadata", metadata());
	g_variant_builder_add(&b, "{sv}", "PlaybackStatus", g_variant_new_string(sonando ? "Playing" : "Paused"));
	g_dbus_connection_emit_signal(conn, NULL, "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties",
				      "PropertiesChanged",
				      g_variant_new("(sa{sv}as)", "org.mpris.MediaPlayer2.Player", &b, NULL), NULL);
	printf("EMITE %s - %s (%s)\n", canciones[actual][0], canciones[actual][1], sonando ? "sonando" : "pausa");
	fflush(stdout);
}

static void metodo(GDBusConnection *c, const gchar *sender, const gchar *path, const gchar *iface,
		   const gchar *method, GVariant *params, GDBusMethodInvocation *inv, gpointer d)
{
	printf("ORDEN %s\n", method);
	fflush(stdout);
	if (!strcmp(method, "Next")) {
		actual = (actual + 1) % NC;
		t_inicio = g_get_monotonic_time();
		emitir(TRUE);
	} else if (!strcmp(method, "Previous")) {
		actual = (actual + NC - 1) % NC;
		t_inicio = g_get_monotonic_time();
		emitir(TRUE);
	} else if (!strcmp(method, "PlayPause")) {
		sonando = !sonando;
		emitir(FALSE);
	} else if (!strcmp(method, "Pause")) {
		sonando = FALSE;
		emitir(FALSE);
	} else if (!strcmp(method, "Play")) {
		sonando = TRUE;
		emitir(FALSE);
	} else if (!strcmp(method, "SetPosition")) {
		const char *tr;
		gint64 pos;
		g_variant_get(params, "(&ox)", &tr, &pos);
		t_inicio = g_get_monotonic_time() - pos;
		g_dbus_connection_emit_signal(conn, NULL, "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2.Player",
					      "Seeked", g_variant_new("(x)", pos), NULL);
	}
	g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *prop(GDBusConnection *c, const gchar *sender, const gchar *path, const gchar *iface,
		      const gchar *name, GError **err, gpointer d)
{
	if (!strcmp(name, "Identity"))
		return g_variant_new_string(nombre);
	if (!strcmp(name, "DesktopEntry"))
		return g_variant_new_string(nombre);
	if (!strcmp(name, "PlaybackStatus"))
		return g_variant_new_string(sonando ? "Playing" : "Paused");
	if (!strcmp(name, "Metadata"))
		return metadata();
	if (!strcmp(name, "Position"))
		return g_variant_new_int64(g_get_monotonic_time() - t_inicio);
	return NULL;
}

static gboolean siguiente(gpointer d)
{
	actual = (actual + 1) % NC;
	t_inicio = g_get_monotonic_time();
	emitir(TRUE);
	return G_SOURCE_CONTINUE;
}

static gboolean fin(gpointer d)
{
	g_main_loop_quit(d);
	return G_SOURCE_REMOVE;
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "uso: %s nombre segundos [total]\n", argv[0]);
		return 2;
	}
	g_strlcpy(nombre, argv[1], sizeof(nombre));
	int cada = atoi(argv[2]);
	int total = argc > 3 ? atoi(argv[3]) : 0;
	GError *err = NULL;
	conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
	if (!conn) {
		fprintf(stderr, "sin bus: %s\n", err->message);
		return 1;
	}
	GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(xml, NULL);
	static const GDBusInterfaceVTable vt = {metodo, prop, NULL, {0}};
	g_dbus_connection_register_object(conn, "/org/mpris/MediaPlayer2", info->interfaces[0], &vt, NULL, NULL, NULL);
	g_dbus_connection_register_object(conn, "/org/mpris/MediaPlayer2", info->interfaces[1], &vt, NULL, NULL, NULL);
	char bus[128];
	g_snprintf(bus, sizeof(bus), "org.mpris.MediaPlayer2.%s", nombre);
	GVariant *r = g_dbus_connection_call_sync(conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
						  "org.freedesktop.DBus", "RequestName", g_variant_new("(su)", bus, 4),
						  NULL, 0, -1, NULL, &err);
	if (!r) {
		fprintf(stderr, "no puedo pedir %s: %s\n", bus, err->message);
		return 1;
	}
	g_variant_unref(r);
	t_inicio = g_get_monotonic_time();
	printf("LISTO %s\n", bus);
	fflush(stdout);
	GMainLoop *loop = g_main_loop_new(NULL, FALSE);
	if (cada > 0)
		g_timeout_add_seconds(cada, siguiente, NULL);
	if (total > 0)
		g_timeout_add_seconds(total, fin, loop);
	g_main_loop_run(loop);
	return 0;
}
