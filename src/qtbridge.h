/* Sonatron by DarthPoti - puente con la parte Qt (dibujo, guia y menu CodePoti)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include "raster-api.h"
#include "guide-qt.h"

struct sn_qt_fns {
	sn_raster_medida_fn medida;
	sn_raster_tarjeta_fn tarjeta;
	sn_raster_liberar_fn liberar;
	sn_raster_letras_fn letras;
	sn_guide_qt_show_fn guia;
	sn_codepoti_menu_add_fn menu_add;
	sn_codepoti_menu_check_fn menu_check;
	sn_codepoti_menu_remove_fn menu_remove;
};

/* carga la parte Qt (en Windows, sonatron-ui.dll) y registra las letras */
void sn_qt_iniciar(void);
const struct sn_qt_fns *sn_qt(void);
/* true si se puede dibujar la tarjeta */
bool sn_qt_listo(void);
/* Herramientas › CodePoti › Sonatron › texto (o Herramientas › plano si no
 * hay Qt). Desde el hilo de la interfaz. */
void *sn_menu_add(const char *texto, const char *plano, int marcado, void (*cb)(void *), void *data);
void sn_menu_terminar(void);
