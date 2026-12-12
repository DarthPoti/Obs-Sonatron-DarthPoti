/*
 * Sonatron by DarthPoti - guia de uso (ventana Qt comun de la gama Tron)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sale sola la primera vez que se abre OBS tras instalar o actualizar
 * Sonatron y se puede volver a ver en Herramientas › CodePoti › Sonatron ›
 * Guía de uso o con el boton de las propiedades de la fuente.
 */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plugin.h"
#include "qtbridge.h"
#include "version.h"

#define PASOS 6
#define PASO_DISENOS 3 /* «Elige el diseño» */

static bool tras_actualizar = false;

static const char *idioma(void)
{
	const char *loc = obs_get_locale();
	return loc && !strncmp(loc, "es", 2) ? "es" : "en";
}

static char *imagen(const char *nombre)
{
	struct dstr rel = {0};
	dstr_printf(&rel, "guia/%s/%s.png", idioma(), nombre);
	char *r = obs_module_file(rel.array);
	dstr_free(&rel);
	char *abs = r ? os_get_abs_path_ptr(r) : NULL;
	bfree(r);
	return abs;
}

static bool mostrar(bool novedades, int empezar_en)
{
	const struct sn_qt_fns *qt = sn_qt();
	void *mw = obs_frontend_get_main_window();
	if (!qt->guia || !mw)
		return false;
	struct sn_guide_page pag[PASOS + 1];
	char *imgs[PASOS + 1] = {0};
	struct dstr chips[PASOS + 1] = {0};
	struct dstr tit_nov = {0}, pie = {0};
	int n = 0, inicio = 0;
	dstr_printf(&tit_nov, "%s %s", obs_module_text("Guia.TituloNovedades"), SN_VERSION);
	if (novedades) {
		dstr_copy(&chips[n], obs_module_text("Guia.ChipNovedades"));
		imgs[n] = imagen("novedades");
		pag[n] = (struct sn_guide_page){chips[n].array, tit_nov.array, obs_module_text("Guia.Novedades"), imgs[n]};
		n++;
	}
	for (int i = 1; i <= PASOS; i++) {
		if (novedades && i == 1)
			continue; /* ya lo tenia instalado: sin bienvenida */
		char k[32], kt[32], im[16];
		snprintf(k, sizeof(k), "Guia.%d", i);
		snprintf(kt, sizeof(kt), "Guia.Titulo%d", i);
		snprintf(im, sizeof(im), "paso-%d", i);
		dstr_printf(&chips[n], obs_module_text("Guia.Chip"), i, PASOS);
		imgs[n] = imagen(im);
		if (i == empezar_en)
			inicio = n;
		pag[n] = (struct sn_guide_page){chips[n].array, obs_module_text(kt), obs_module_text(k), imgs[n]};
		n++;
	}
	dstr_printf(&pie, "Sonatron %s by DarthPoti", SN_VERSION);
	struct sn_guide_labels et = {obs_module_text("Guia.TituloVentana"), obs_module_text("Guia.Atras"),
				     obs_module_text("Guia.Siguiente"), obs_module_text("Guia.Cerrar"),
				     obs_module_text("Guia.Terminar"), pie.array};
	bool ok = qt->guia(SN_GUIDE_ABI, mw, &et, pag, n, inicio) == 1;
	for (int i = 0; i < n; i++) {
		bfree(imgs[i]);
		dstr_free(&chips[i]);
	}
	dstr_free(&tit_nov);
	dstr_free(&pie);
	return ok;
}

void sn_guia_abrir(bool en_disenos)
{
	if (!mostrar(false, en_disenos ? PASO_DISENOS : 1))
		blog(LOG_INFO, "[Sonatron] la guia no se puede abrir (sin la parte Qt)");
}

static void menu_guia(void *d)
{
	(void)d;
	sn_guia_abrir(false);
}

/* una vez por version instalada; se recuerda en la carpeta de ajustes */
static bool guia_vista(void)
{
	char *ruta = obs_module_config_path("estado.json");
	bool vista = false;
	if (ruta) {
		obs_data_t *d = obs_data_create_from_json_file(ruta);
		if (!d)
			d = obs_data_create();
		const char *antes = obs_data_get_string(d, "guia_version");
		vista = !strcmp(antes, SN_VERSION);
		tras_actualizar = !vista && *antes;
		if (!vista) {
			obs_data_set_string(d, "guia_version", SN_VERSION);
			obs_data_save_json_safe(d, ruta, "tmp", "bak");
		}
		obs_data_release(d);
	}
	bfree(ruta);
	return vista;
}

static void al_evento(enum obs_frontend_event ev, void *d)
{
	(void)d;
	if (ev == OBS_FRONTEND_EVENT_FINISHED_LOADING && !guia_vista()) {
		if (getenv("SONATRON_SIN_GUIA"))
			return;
		mostrar(tras_actualizar, 1);
	}
}

void sn_guia_iniciar(void)
{
	sn_menu_add(obs_module_text("Menu.Guia"), obs_module_text("Menu.GuiaPlano"), -1, menu_guia, NULL);
	obs_frontend_add_event_callback(al_evento, NULL);
}

void sn_guia_terminar(void)
{
	obs_frontend_remove_event_callback(al_evento, NULL);
}
