/*
 * Sonatron by DarthPoti - ventana de la guia (Qt)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Interfaz en C para la ventana de la guia. En macOS y Linux se compila
 * dentro del plugin; en Windows va en sonatron-ui.dll (compilada con
 * MSVC, como el Qt de OBS) y el plugin la carga al abrir la guia.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(SN_GUIDE_DLL)
#define SN_GUIDE_API __declspec(dllexport)
#else
#define SN_GUIDE_API
#endif

struct sn_guide_page {
	const char *chip;  /* "Paso 2 de 7", "Novedades"... */
	const char *title; /* titulo grande */
	const char *text;  /* texto (\n = salto de linea) */
	const char *image; /* ruta a un .png (puede ser NULL) */
};

struct sn_guide_labels {
	const char *window_title;
	const char *prev;   /* "Atras" */
	const char *next;   /* "Siguiente" */
	const char *close;  /* "Cerrar guia" */
	const char *done;   /* "Entendido" (ultimo paso) */
	const char *footer; /* "Sonatron 1.0.0 by DarthPoti" */
};

#define SN_GUIDE_ABI 1

/* Abre (o trae al frente) la ventana de la guia. parent = ventana principal
 * de OBS (obs_frontend_get_main_window). Llamar desde el hilo de la
 * interfaz. Copia todos los textos. Devuelve 1 si la ha mostrado. */
SN_GUIDE_API int sn_guide_qt_show(int abi, void *parent, const struct sn_guide_labels *labels,
				  const struct sn_guide_page *pages, int count, int start);
typedef int (*sn_guide_qt_show_fn)(int abi, void *parent, const struct sn_guide_labels *labels,
				   const struct sn_guide_page *pages, int count, int start);

/* Submenu compartido «CodePoti» en Herramientas (norma de todos los plugins
 * by DarthPoti). El primer plugin que llega crea Herramientas › CodePoti
 * (QMenu con objectName "CodePotiMenu", al principio de Herramientas y con
 * un separador); los demas lo encuentran por ese nombre. Dentro, cada plugin
 * tiene su submenu (objectName "CodePoti.<Plugin>", p. ej.
 * "CodePoti.Sonatron"), en orden alfabetico. Llamar desde el hilo de
 * la interfaz. checked: -1 = accion normal; 0/1 = casilla. Devuelve un
 * identificador de la accion (para sn_codepoti_menu_check) o NULL. */
typedef void (*sn_menu_cb)(void *data);
SN_GUIDE_API void *sn_codepoti_menu_add(int abi, void *main_window, const char *plugin_id,
					const char *plugin_title, const char *text, int checked,
					sn_menu_cb cb, void *data);
typedef void *(*sn_codepoti_menu_add_fn)(int abi, void *main_window, const char *plugin_id,
					 const char *plugin_title, const char *text, int checked,
					 sn_menu_cb cb, void *data);
SN_GUIDE_API void sn_codepoti_menu_check(void *action, int checked);
typedef void (*sn_codepoti_menu_check_fn)(void *action, int checked);
/* Al cerrar OBS (OBS_FRONTEND_EVENT_EXIT): quita el submenu del plugin y
 * CodePoti si se queda vacio. */
SN_GUIDE_API void sn_codepoti_menu_remove(int abi, void *main_window, const char *plugin_title);
typedef void (*sn_codepoti_menu_remove_fn)(int abi, void *main_window, const char *plugin_title);

#ifdef __cplusplus
}
#endif
