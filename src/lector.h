/*
 * Sonatron by DarthPoti - lectores de "que suena" de cada sistema
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Todos mandan lo que ven al nucleo (sn_nucleo_actualizar/quitar) desde su
 * propio hilo. iniciar() nunca bloquea mas de un momento y parar() espera
 * como mucho ~1 s: si el hilo no acaba, se suelta (el modulo esta fijado en
 * memoria) para que OBS nunca se quede colgado al cerrar.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum sn_orden { SN_ORDEN_PAUSA = 1, /* pausa / sigue */
		SN_ORDEN_SIGUIENTE = 2,
		SN_ORDEN_ANTERIOR = 3,
		SN_ORDEN_IR = 4,  /* arg = posicion en ms */
		SN_ORDEN_PLAY = 5,
		SN_ORDEN_PARAR_MUSICA = 6 };

/* Lector del sistema: SMTC (Windows), MediaRemote (Mac), MPRIS (Linux) */
bool sn_sistema_iniciar(void);
void sn_sistema_parar(void);
bool sn_sistema_orden(const char *id, int orden, int64_t arg);
/* texto corto con el estado del lector (para el registro y el panel) */
const char *sn_sistema_estado(void);

/* Plan B: titulos de ventana (solo Windows; en el resto no hace nada) */
bool sn_ventanas_iniciar(const char *patrones_extra);
void sn_ventanas_parar(void);
bool sn_ventanas_orden(const char *id, int orden, int64_t arg);

/* iTunes para Windows (COM); lo arrancan y paran las funciones de ventanas */
bool sn_itunes_iniciar(void);
void sn_itunes_parar(void);
bool sn_itunes_orden(const char *id, int orden, int64_t arg);

/* Archivo de texto (radio, programas que exportan la cancion) */
bool sn_archivo_iniciar(const char *ruta, const char *patron, const char *nombre, int minutos_inactivo);
void sn_archivo_parar(void);

#define SN_ID_MPRIS "mpris:"
#define SN_ID_SMTC "smtc:"
#define SN_ID_MAC "mac:"
#define SN_ID_VENTANA "ventana:"
#define SN_ID_ARCHIVO "archivo:"
#define SN_ID_ITUNES "itunes:"

#ifdef __cplusplus
}
#endif
