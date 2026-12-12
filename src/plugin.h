/* Sonatron by DarthPoti - piezas compartidas del plugin (con OBS)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <obs-module.h>
#include <graphics/graphics.h>
#include "nucleo.h"

/* lo que se muestra ahora (copia; la fuente la consulta en su tick) */
void sn_plugin_pista(sn_pista *out, uint64_t *version);
/* portada actual (bytes de la imagen). Si su hash no es *hash, pone el nuevo
 * hash y una copia (bfree) en *datos (NULL si no hay) y devuelve true. */
bool sn_plugin_portada_datos(uint32_t *hash, uint8_t **datos, size_t *len);
/* abre la guia (hilo de la interfaz). en_disenos: empieza por los diseños */
void sn_guia_abrir(bool en_disenos);
void sn_guia_iniciar(void);
void sn_guia_terminar(void);
/* formato del texto (ajustes globales) */
const char *sn_plugin_formato(void);
/* manda una orden al reproductor que se muestra */
bool sn_plugin_orden(int orden, int64_t arg);

extern struct obs_source_info sn_fuente_info;
