/* Sonatron by DarthPoti - piezas compartidas del plugin (con OBS)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <obs-module.h>
#include <graphics/image-file.h>
#include "nucleo.h"

/* lo que se muestra ahora (copia; la fuente la consulta en su tick) */
void sn_plugin_pista(sn_pista *out, uint64_t *version);
/* portada actual ya subida a la GPU (solo en el hilo grafico); NULL si no hay */
gs_texture_t *sn_plugin_portada(uint32_t *cx, uint32_t *cy);
/* formato del texto (ajustes globales) */
const char *sn_plugin_formato(void);
/* manda una orden al reproductor que se muestra */
bool sn_plugin_orden(int orden, int64_t arg);

extern struct obs_source_info sn_fuente_info;
