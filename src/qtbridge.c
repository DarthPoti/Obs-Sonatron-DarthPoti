/* Sonatron by DarthPoti - puente con la parte Qt (dibujo, guia y menu CodePoti)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * En Windows la parte Qt va en sonatron-ui.dll (compilada con MSVC como el
 * Qt de OBS) y el plugin, compilado con MinGW, solo la llama en C. En macOS
 * y Linux va dentro del propio plugin. */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include "qtbridge.h"

static struct sn_qt_fns fns;

#ifdef _WIN32
#include <windows.h>
#define CARGAR(campo, tipo, nombre) fns.campo = (tipo)(void *)GetProcAddress(h, nombre)
static void cargar(void)
{
	char *rel = obs_module_file("sonatron-ui.dll");
	/* LoadLibraryEx con LOAD_WITH_ALTERED_SEARCH_PATH quiere ruta absoluta con '\\' */
	char *ruta = rel ? os_get_abs_path_ptr(rel) : NULL;
	DWORD err = 0;
	if (ruta) {
		for (char *c = ruta; *c; c++)
			if (*c == '/')
				*c = '\\';
		int n = MultiByteToWideChar(CP_UTF8, 0, ruta, -1, NULL, 0);
		wchar_t *w = bzalloc(sizeof(wchar_t) * (n > 0 ? n : 1));
		MultiByteToWideChar(CP_UTF8, 0, ruta, -1, w, n);
		HMODULE h = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
		err = h ? 0 : GetLastError();
		if (!h)
			h = LoadLibraryW(w);
		bfree(w);
		if (h) {
			CARGAR(medida, sn_raster_medida_fn, "sn_raster_medida");
			CARGAR(tarjeta, sn_raster_tarjeta_fn, "sn_raster_tarjeta");
			CARGAR(liberar, sn_raster_liberar_fn, "sn_raster_liberar");
			CARGAR(letras, sn_raster_letras_fn, "sn_raster_letras");
			CARGAR(guia, sn_guide_qt_show_fn, "sn_guide_qt_show");
			CARGAR(menu_add, sn_codepoti_menu_add_fn, "sn_codepoti_menu_add");
			CARGAR(menu_check, sn_codepoti_menu_check_fn, "sn_codepoti_menu_check");
			CARGAR(menu_remove, sn_codepoti_menu_remove_fn, "sn_codepoti_menu_remove");
		}
	}
	if (!sn_qt_listo())
		blog(LOG_WARNING, "[Sonatron] no se pudo cargar la parte Qt (%s, error %lu)", ruta ? ruta : "sin ruta",
		     (unsigned long)err);
	bfree(ruta);
	bfree(rel);
}
#else
static void cargar(void)
{
	fns.medida = sn_raster_medida;
	fns.tarjeta = sn_raster_tarjeta;
	fns.liberar = sn_raster_liberar;
	fns.letras = sn_raster_letras;
	fns.guia = sn_guide_qt_show;
	fns.menu_add = sn_codepoti_menu_add;
	fns.menu_check = sn_codepoti_menu_check;
	fns.menu_remove = sn_codepoti_menu_remove;
}
#endif

void sn_qt_iniciar(void)
{
	static bool hecho = false;
	if (hecho)
		return;
	hecho = true;
	cargar();
	if (fns.letras) {
		char *rel = obs_module_file("fonts");
		char *dir = rel ? os_get_abs_path_ptr(rel) : NULL;
		int n = dir ? fns.letras(SN_RASTER_ABI, dir) : 0;
		blog(LOG_INFO, "[Sonatron] letras propias cargadas: %d", n);
		bfree(dir);
		bfree(rel);
	}
}

const struct sn_qt_fns *sn_qt(void)
{
	return &fns;
}

bool sn_qt_listo(void)
{
	return fns.medida && fns.tarjeta && fns.liberar;
}

static bool salida_enganchada = false;

static void al_salir(enum obs_frontend_event ev, void *data)
{
	(void)data;
	if (ev != OBS_FRONTEND_EVENT_EXIT)
		return;
	void *mw = obs_frontend_get_main_window();
	if (fns.menu_remove && mw)
		fns.menu_remove(SN_GUIDE_ABI, mw, "Sonatron");
}

void *sn_menu_add(const char *texto, const char *plano, int marcado, void (*cb)(void *), void *data)
{
	void *mw = obs_frontend_get_main_window();
	if (!salida_enganchada) {
		obs_frontend_add_event_callback(al_salir, NULL);
		salida_enganchada = true;
	}
	if (fns.menu_add && mw) {
		void *item = fns.menu_add(SN_GUIDE_ABI, mw, "sonatron", "Sonatron", texto, marcado, cb, data);
		if (item)
			return item;
	}
	obs_frontend_add_tools_menu_item(plano, cb, data);
	return NULL;
}

void sn_menu_terminar(void)
{
	if (salida_enganchada) {
		obs_frontend_remove_event_callback(al_salir, NULL);
		salida_enganchada = false;
	}
}
