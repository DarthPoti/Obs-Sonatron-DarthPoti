/*
 * Sonatron by DarthPoti - plugin de OBS que enseña la musica que suena en tu
 * PC (cualquier app) con su portada, y te deja controlarla
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Fase 0: lectores de los tres sistemas + fuente de prueba + historial del
 * directo + aviso de derechos en el registro + atajos de teclado.
 */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* dladdr */
#endif
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <util/threading.h>
#include <graphics/vec2.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "version.h"
#include "nucleo.h"
#include "lector.h"
#include "plugin.h"
#include "updater.h"
#include "http.h"
#include "qtbridge.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("sonatron", "es-ES")
OBS_MODULE_AUTHOR("DarthPoti")

#ifdef __APPLE__
void sn_mac_rutas(const char *script, const char *dylib);
#endif

const char *obs_module_name(void)
{
	return "Sonatron";
}

const char *obs_module_description(void)
{
	return "Sonatron by DarthPoti: la música que suena en tu PC (cualquier app), con portada y controles";
}

/* ------------------------------------------------------------------ */
/* ajustes globales (fase 0: archivo sonatron.json; el panel llega en la fase 1) */

static sn_ajustes ajustes;
static char formato[256] = "{artista} - {titulo}";
static char archivo_ruta[1024] = "", archivo_patron[256] = "", archivo_nombre[128] = "";
static int archivo_minutos = 0;
static char patrones_ventana[4096] = "";
static bool buscar_portadas_online = false;

static void cargar_ajustes(void)
{
	memset(&ajustes, 0, sizeof(ajustes));
	ajustes.segundos_pausa = 8;
	char *ruta = obs_module_config_path("sonatron.json");
	obs_data_t *d = ruta ? obs_data_create_from_json_file_safe(ruta, "bak") : NULL;
	if (d) {
		sn_copiar(ajustes.solo_apps, sizeof(ajustes.solo_apps), obs_data_get_string(d, "solo_apps"));
		sn_copiar(ajustes.ignorar_apps, sizeof(ajustes.ignorar_apps), obs_data_get_string(d, "ignorar_apps"));
		sn_copiar(ajustes.apps_seguras, sizeof(ajustes.apps_seguras), obs_data_get_string(d, "apps_seguras"));
		ajustes.mostrar_en_pausa = obs_data_get_bool(d, "mostrar_en_pausa");
		if (obs_data_has_user_value(d, "segundos_pausa"))
			ajustes.segundos_pausa = (int)obs_data_get_int(d, "segundos_pausa");
		if (*obs_data_get_string(d, "formato"))
			sn_copiar(formato, sizeof(formato), obs_data_get_string(d, "formato"));
		sn_copiar(archivo_ruta, sizeof(archivo_ruta), obs_data_get_string(d, "archivo_ruta"));
		sn_copiar(archivo_patron, sizeof(archivo_patron), obs_data_get_string(d, "archivo_patron"));
		sn_copiar(archivo_nombre, sizeof(archivo_nombre), obs_data_get_string(d, "archivo_nombre"));
		archivo_minutos = (int)obs_data_get_int(d, "archivo_minutos");
		sn_copiar(patrones_ventana, sizeof(patrones_ventana), obs_data_get_string(d, "patrones_ventana"));
		buscar_portadas_online = obs_data_get_bool(d, "buscar_portadas_online");
		obs_data_release(d);
	}
	bfree(ruta);
}

const char *sn_plugin_formato(void)
{
	return formato;
}

/* ------------------------------------------------------------------ */
/* estado compartido con las fuentes                                    */

static pthread_mutex_t mtx; /* protege actual/version/trabajo */
static sn_pista actual;
static uint64_t version = 0;

void sn_plugin_pista(sn_pista *out, uint64_t *v)
{
	pthread_mutex_lock(&mtx);
	*out = actual;
	if (v)
		*v = version;
	pthread_mutex_unlock(&mtx);
}

bool sn_plugin_orden(int orden, int64_t arg)
{
	char id[192];
	pthread_mutex_lock(&mtx);
	sn_copiar(id, sizeof(id), actual.id);
	bool hay = actual.hay;
	pthread_mutex_unlock(&mtx);
	if (!hay)
		return false;
	return sn_sistema_orden(id, orden, arg) || sn_ventanas_orden(id, orden, arg);
}

/* ------------------------------------------------------------------ */
/* trabajador: archivo de texto y portadas (nunca en el hilo grafico)   */

static pthread_t trabajador;
static bool trabajador_vivo = false;
static pthread_cond_t cond_trab;
static bool trab_salir = false;
static bool trab_texto = false;
static char texto_pend[1200] = "";
static bool trab_portada = false;
static uint32_t portada_hash_pend = 0;
static uint8_t *portada_datos_pend = NULL;
static size_t portada_len_pend = 0;
static char portada_url_pend[1024] = "";

/* portada lista (bytes jpg/png) para las fuentes: la dibuja Qt en el hilo de
 * cada fuente; aqui nunca se decodifica nada en el hilo grafico */
static pthread_mutex_t img_mtx;
static uint8_t *portada_bytes = NULL;
static size_t portada_bytes_len = 0;
static uint32_t portada_bytes_hash = 0;

bool sn_plugin_portada_datos(uint32_t *hash, uint8_t **datos, size_t *len)
{
	bool cambio = false;
	pthread_mutex_lock(&img_mtx);
	if (*hash != portada_bytes_hash) {
		*hash = portada_bytes_hash;
		*datos = portada_bytes_len ? bmemdup(portada_bytes, portada_bytes_len) : NULL;
		*len = portada_bytes_len;
		cambio = true;
	}
	pthread_mutex_unlock(&img_mtx);
	return cambio;
}

static char *ruta_config(const char *nombre)
{
	char *r = obs_module_config_path(nombre);
	return r;
}

static bool escribir_archivo(const char *ruta, const void *datos, size_t n)
{
	/* nada de os_fopen: con MinGW el FILE seria de otro CRT y cerraria OBS */
#ifdef _WIN32
	wchar_t w[1024];
	if (!MultiByteToWideChar(CP_UTF8, 0, ruta, -1, w, 1024))
		return false;
	FILE *f = _wfopen(w, L"wb");
#else
	FILE *f = fopen(ruta, "wb");
#endif
	if (!f)
		return false;
	bool ok = fwrite(datos, 1, n, f) == n;
	fclose(f);
	return ok;
}

static uint8_t *leer_archivo(const char *ruta, size_t *n)
{
#ifdef _WIN32
	wchar_t w[1024];
	if (!MultiByteToWideChar(CP_UTF8, 0, ruta, -1, w, 1024))
		return NULL;
	FILE *f = _wfopen(w, L"rb");
#else
	FILE *f = fopen(ruta, "rb");
#endif
	if (!f)
		return NULL;
	uint8_t *d = NULL;
	if (fseek(f, 0, SEEK_END) == 0) {
		long t = ftell(f);
		if (t > 0 && t < 16 * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0) {
			d = bmalloc((size_t)t);
			if (fread(d, 1, (size_t)t, f) != (size_t)t) {
				bfree(d);
				d = NULL;
			} else {
				*n = (size_t)t;
			}
		}
	}
	fclose(f);
	return d;
}

static void url_a_ruta(const char *url, char *out, size_t n)
{
	/* file:///home/x/a%20b.jpg -> /home/x/a b.jpg ; file:///C:/x -> C:/x */
	const char *p = url + 7;
#ifdef _WIN32
	if (p[0] == '/' && p[2] == ':')
		p++;
#endif
	size_t o = 0;
	for (; *p && o + 1 < n; p++) {
		if (*p == '%' && p[1] && p[2]) {
			char h[3] = {p[1], p[2], 0};
			out[o++] = (char)strtol(h, NULL, 16);
			p += 2;
		} else {
			out[o++] = *p;
		}
	}
	out[o] = 0;
}

static void preparar_portada(uint32_t hash, uint8_t *datos, size_t len, const char *url)
{
	(void)hash;
	uint8_t *propio = NULL;
	size_t n = 0;
	if (datos && len) {
		propio = bmemdup(datos, len);
		n = len;
	} else if (url && *url) {
		if (!strncmp(url, "file://", 7)) {
			char ruta[1024];
			url_a_ruta(url, ruta, sizeof(ruta));
			propio = leer_archivo(ruta, &n);
		} else if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) {
			long st = 0;
			uint8_t *d = (uint8_t *)sn_http_ex("GET", url, NULL, NULL, &st, &n, NULL, NULL);
			if (d && st == 200 && n > 0 && n < 16 * 1024 * 1024)
				propio = d;
			else {
				bfree(d);
				n = 0;
				blog(LOG_INFO, "[Sonatron] no se pudo bajar la portada (%ld)", st);
			}
		}
	}
	uint32_t h = propio && n ? sn_hash(propio, n) : 0;
	if (propio && n && !h)
		h = 1;
	pthread_mutex_lock(&img_mtx);
	bfree(portada_bytes);
	portada_bytes = propio;
	portada_bytes_len = propio ? n : 0;
	portada_bytes_hash = h;
	pthread_mutex_unlock(&img_mtx);
}

static void *trabajar(void *arg)
{
	os_set_thread_name("sonatron: trabajador");
	pthread_mutex_lock(&mtx);
	while (!trab_salir) {
		if (!trab_texto && !trab_portada) {
			pthread_cond_wait(&cond_trab, &mtx);
			continue;
		}
		if (trab_texto) {
			char t[1200];
			sn_copiar(t, sizeof(t), texto_pend);
			trab_texto = false;
			pthread_mutex_unlock(&mtx);
			char *r = ruta_config("cancion.txt");
			if (r)
				escribir_archivo(r, t, strlen(t));
			bfree(r);
			pthread_mutex_lock(&mtx);
		}
		if (trab_portada) {
			uint32_t h = portada_hash_pend;
			uint8_t *d = portada_datos_pend;
			size_t l = portada_len_pend;
			char url[1024];
			sn_copiar(url, sizeof(url), portada_url_pend);
			portada_datos_pend = NULL;
			trab_portada = false;
			pthread_mutex_unlock(&mtx);
			preparar_portada(h, d, l, url);
			bfree(d);
			pthread_mutex_lock(&mtx);
		}
	}
	pthread_mutex_unlock(&mtx);
	return NULL;
}

/* ------------------------------------------------------------------ */
/* avisos del nucleo                                                     */

static void al_cambio(void *data, const sn_pista *p, int cambios)
{
	char texto[1200] = "";
	if (p->hay)
		sn_formatear(formato, p, texto, sizeof(texto));
	if (cambios & SN_CAMBIO_CANCION) {
		static const char *ori[] = {"sistema", "ventana", "archivo"};
		blog(LOG_INFO, "[Sonatron] Ahora suena: %s (%s, %s)%s", texto, p->app, ori[p->origen % 3],
		     p->dmca == SN_DMCA_RIESGO ? " [aviso: app con musica con derechos]" : "");
		if (p->dmca == SN_DMCA_RIESGO && obs_frontend_streaming_active())
			blog(LOG_WARNING,
			     "[Sonatron] AVISO DMCA: estás en directo con música de %s; puede tener derechos de autor",
			     p->app);
	} else if (cambios & SN_CAMBIO_NADA) {
		blog(LOG_INFO, "[Sonatron] No suena nada");
	}
	pthread_mutex_lock(&mtx);
	actual = *p;
	actual.portada = NULL;
	actual.portada_len = 0;
	version++;
	if (cambios & (SN_CAMBIO_CANCION | SN_CAMBIO_NADA)) {
		sn_copiar(texto_pend, sizeof(texto_pend), texto);
		trab_texto = true;
	}
	if (cambios & (SN_CAMBIO_PORTADA | SN_CAMBIO_NADA | SN_CAMBIO_CANCION)) {
		bfree(portada_datos_pend);
		portada_datos_pend = NULL;
		portada_len_pend = 0;
		if (p->hay && p->portada && p->portada_len) {
			portada_datos_pend = bmemdup(p->portada, p->portada_len);
			portada_len_pend = p->portada_len;
		}
		bool url_ok = p->hay && (!strncmp(p->portada_url, "file://", 7) || buscar_portadas_online ||
					 !strncmp(p->portada_url, "https://i.scdn.co/", 18));
		sn_copiar(portada_url_pend, sizeof(portada_url_pend), url_ok ? p->portada_url : "");
		portada_hash_pend = p->portada_hash;
		trab_portada = true;
	}
	pthread_cond_signal(&cond_trab);
	pthread_mutex_unlock(&mtx);
}

/* revisar pausas cada segundo */
static float acumulado = 0;
static void tic(void *param, float seconds)
{
	(void)param;
	acumulado += seconds;
	if (acumulado >= 1.0f) {
		acumulado = 0;
		sn_nucleo_tic();
	}
}

/* ------------------------------------------------------------------ */
/* historial del directo                                                 */

static void guardar_historial(void)
{
	if (sn_historial_cuantas() == 0) {
		char tmp[256];
		sn_historial_texto(tmp, sizeof(tmp), false); /* vaciar */
		return;
	}
	size_t n = 256 * 1024;
	char *buf = bmalloc(n);
	int total = sn_historial_texto(buf, n, false);
	char nombre[128];
	time_t t = time(NULL);
	struct tm tmv;
#ifdef _WIN32
	localtime_s(&tmv, &t);
#else
	localtime_r(&t, &tmv);
#endif
	strftime(nombre, sizeof(nombre), "historial/%Y-%m-%d_%H-%M.txt", &tmv);
	char *dir = ruta_config("historial");
	if (dir)
		os_mkdirs(dir);
	char *ruta = ruta_config(nombre);
	if (ruta && escribir_archivo(ruta, buf, strlen(buf)))
		blog(LOG_INFO, "[Sonatron] Historial del directo guardado (%d canciones): %s", total, ruta);
	bfree(ruta);
	bfree(dir);
	bfree(buf);
}

static void al_evento(enum obs_frontend_event e, void *d)
{
	switch (e) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		sn_historial_empezar((int64_t)time(NULL));
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		guardar_historial();
		break;
	default:
		break;
	}
}

/* ------------------------------------------------------------------ */
/* atajos                                                                */

static obs_hotkey_id hk[3] = {OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID};

static void atajo(void *data, obs_hotkey_id id, obs_hotkey_t *k, bool pulsado)
{
	if (!pulsado)
		return;
	sn_plugin_orden((int)(intptr_t)data, 0);
}

/* ------------------------------------------------------------------ */
/* menu Herramientas › CodePoti › Sonatron                               */

struct buscar_fuente {
	obs_source_t *encontrada;
};

static bool buscar_en_escena(obs_scene_t *escena, obs_sceneitem_t *item, void *data)
{
	(void)escena;
	struct buscar_fuente *b = data;
	obs_source_t *s = obs_sceneitem_get_source(item);
	if (s && !strcmp(obs_source_get_unversioned_id(s), "sonatron_fuente")) {
		b->encontrada = obs_source_get_ref(s);
		return false;
	}
	return true;
}

static bool buscar_global(void *data, obs_source_t *s)
{
	struct buscar_fuente *b = data;
	if (!strcmp(obs_source_get_unversioned_id(s), "sonatron_fuente")) {
		b->encontrada = obs_source_get_ref(s);
		return false;
	}
	return true;
}

/* crea la tarjeta en la escena actual (abajo a la izquierda) */
static obs_source_t *crear_en_escena(void)
{
	obs_source_t *esc_src = obs_frontend_get_current_scene();
	obs_scene_t *escena = esc_src ? obs_scene_from_source(esc_src) : NULL;
	obs_source_t *s = NULL;
	if (escena) {
		char nombre[128];
		snprintf(nombre, sizeof(nombre), "%s", obs_module_text("Fuente.NombreEscena"));
		for (int i = 2; i < 100; i++) {
			obs_source_t *ya = obs_get_source_by_name(nombre);
			if (!ya)
				break;
			obs_source_release(ya);
			snprintf(nombre, sizeof(nombre), "%s %d", obs_module_text("Fuente.NombreEscena"), i);
		}
		s = obs_source_create("sonatron_fuente", nombre, NULL, NULL);
		if (s) {
			obs_sceneitem_t *it = obs_scene_add(escena, s);
			struct obs_video_info ovi;
			if (it && obs_get_video_info(&ovi)) {
				uint32_t h = obs_source_get_height(s);
				struct vec2 pos;
				vec2_set(&pos, 40.f, (float)ovi.base_height - (float)h - 40.f);
				obs_sceneitem_set_pos(it, &pos);
			}
		}
	}
	obs_source_release(esc_src);
	return s;
}

static void menu_anadir(void *d)
{
	(void)d;
	obs_source_t *s = crear_en_escena();
	if (s) {
		obs_frontend_open_source_properties(s);
		obs_source_release(s);
	}
}

static void menu_disenos(void *d)
{
	(void)d;
	struct buscar_fuente b = {NULL};
	obs_source_t *esc_src = obs_frontend_get_current_scene();
	obs_scene_t *escena = esc_src ? obs_scene_from_source(esc_src) : NULL;
	if (escena)
		obs_scene_enum_items(escena, buscar_en_escena, &b);
	obs_source_release(esc_src);
	if (!b.encontrada)
		obs_enum_sources(buscar_global, &b);
	if (!b.encontrada)
		b.encontrada = crear_en_escena();
	if (b.encontrada) {
		obs_frontend_open_source_properties(b.encontrada);
		obs_source_release(b.encontrada);
	}
}

static void menu_iniciar(void)
{
	sn_menu_add(obs_module_text("Menu.Anadir"), obs_module_text("Menu.AnadirPlano"), -1, menu_anadir, NULL);
	sn_menu_add(obs_module_text("Menu.Disenos"), obs_module_text("Menu.DisenosPlano"), -1, menu_disenos, NULL);
	sn_guia_iniciar();
	sn_updater_init();
}

/* ------------------------------------------------------------------ */
/* modulo                                                                */

static void fijar_modulo(void)
{
#ifdef _WIN32
	HMODULE h = NULL;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
			   (LPCWSTR)(void *)fijar_modulo, &h);
#else
	Dl_info info;
	if (dladdr((void *)fijar_modulo, &info) && info.dli_fname)
		dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);
#endif
}

static void log_nucleo(int nivel, const char *msg)
{
	int l = nivel <= SN_LOG_ERROR ? LOG_ERROR
		: nivel <= SN_LOG_AVISO ? LOG_WARNING
		: nivel <= SN_LOG_INFO	? LOG_INFO
					: LOG_DEBUG;
	blog(l, "[Sonatron] %s", msg);
}

static bool iniciado = false;

bool obs_module_load(void)
{
	fijar_modulo();
	pthread_mutex_init(&mtx, NULL);
	pthread_mutex_init(&img_mtx, NULL);
	pthread_cond_init(&cond_trab, NULL);
	char *dir = obs_module_config_path("");
	if (dir)
		os_mkdirs(dir);
	bfree(dir);
	cargar_ajustes();
	sn_log_poner(log_nucleo);
	sn_nucleo_iniciar(al_cambio, NULL);
	sn_nucleo_ajustes(&ajustes);
	sn_qt_iniciar();
	if (!sn_qt_listo())
		blog(LOG_WARNING, "[Sonatron] sin la parte Qt la tarjeta no se puede dibujar");
	obs_register_source(&sn_fuente_info);
	trab_salir = false;
	trabajador_vivo = pthread_create(&trabajador, NULL, trabajar, NULL) == 0;
	obs_add_tick_callback(tic, NULL);
	blog(LOG_INFO, "[Sonatron] Sonatron %s by DarthPoti cargado", SONATRON_VERSION);
	return true;
}

void obs_module_post_load(void)
{
#ifdef __APPLE__
	char *s = obs_module_file("sonatron-mr.pl");
	char *d = obs_module_file("sonatron-mr.dylib");
	char *sa = s ? os_get_abs_path_ptr(s) : NULL;
	char *da = d ? os_get_abs_path_ptr(d) : NULL;
	sn_mac_rutas(sa ? sa : "", da ? da : "");
	bfree(s);
	bfree(d);
	bfree(sa);
	bfree(da);
#endif
	if (!sn_sistema_iniciar())
		blog(LOG_WARNING, "[Sonatron] el lector del sistema no arranca: %s", sn_sistema_estado());
	sn_ventanas_iniciar(patrones_ventana);
	if (*archivo_ruta)
		sn_archivo_iniciar(archivo_ruta, archivo_patron, archivo_nombre, archivo_minutos);
	{
		obs_frontend_add_event_callback(al_evento, NULL);
		hk[0] = obs_hotkey_register_frontend("sonatron.pausa", obs_module_text("Atajo.Pausa"), atajo,
						     (void *)(intptr_t)SN_ORDEN_PAUSA);
		hk[1] = obs_hotkey_register_frontend("sonatron.siguiente", obs_module_text("Atajo.Siguiente"), atajo,
						     (void *)(intptr_t)SN_ORDEN_SIGUIENTE);
		hk[2] = obs_hotkey_register_frontend("sonatron.anterior", obs_module_text("Atajo.Anterior"), atajo,
						     (void *)(intptr_t)SN_ORDEN_ANTERIOR);
	}
	menu_iniciar();
	iniciado = true;
}

void obs_module_unload(void)
{
	if (iniciado) {
		obs_frontend_remove_event_callback(al_evento, NULL);
		sn_guia_terminar();
		sn_updater_shutdown();
		sn_menu_terminar();
		if (obs_frontend_streaming_active())
			guardar_historial();
	}
	obs_remove_tick_callback(tic, NULL);
	/* cada lector espera como mucho ~1,5 s y si no, se suelta */
	sn_sistema_parar();
	sn_ventanas_parar();
	sn_archivo_parar();
	sn_nucleo_terminar();
	if (trabajador_vivo) {
		pthread_mutex_lock(&mtx);
		trab_salir = true;
		pthread_cond_signal(&cond_trab);
		pthread_mutex_unlock(&mtx);
		/* el trabajador puede estar bajando una portada (curl, 10 s como
		 * mucho): no se le espera; el modulo esta fijado en memoria */
		pthread_detach(trabajador);
		trabajador_vivo = false;
	}
	/* portada guardada (si el trabajador aun la cambia, ya da igual: OBS se cierra) */
	pthread_mutex_lock(&mtx);
	bfree(portada_datos_pend);
	portada_datos_pend = NULL;
	pthread_mutex_unlock(&mtx);
	pthread_mutex_lock(&img_mtx);
	bfree(portada_bytes);
	portada_bytes = NULL;
	portada_bytes_len = 0;
	portada_bytes_hash = 0;
	pthread_mutex_unlock(&img_mtx);
	blog(LOG_INFO, "[Sonatron] descargado");
}
