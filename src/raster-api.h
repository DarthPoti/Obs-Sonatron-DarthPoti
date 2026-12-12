/* Sonatron by DarthPoti - dibujo de la tarjeta (interfaz en C)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * La tarjeta se dibuja con Qt (QPainter) en un hilo propio de cada fuente,
 * nunca en el hilo grafico de OBS. En macOS y Linux va dentro del plugin; en
 * Windows va en sonatron-ui.dll (MSVC, como el Qt de OBS) y el plugin
 * (MinGW) solo la llama en C. La memoria que reserva la DLL la libera la DLL
 * (sn_raster_free): son CRT distintos. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(SN_UI_DLL)
#define SN_UI_API __declspec(dllexport)
#else
#define SN_UI_API
#endif

#define SN_RASTER_ABI 1
#define SN_VIS_BANDAS 32

enum sn_diseno { SN_D_BARRA = 0, SN_D_TARJETA, SN_D_VINILO, SN_D_MINI, SN_D_VERTICAL, SN_D_HOLO, SN_D_TEXTO, SN_D_N };
enum sn_tema { SN_T_MARCA = 0, SN_T_CARATULA, SN_T_ROJO, SN_T_CLARO, SN_T_CRISTAL, SN_T_PROPIO, SN_T_N };
enum sn_letra { SN_L_OSWALD = 0, SN_L_INTER, SN_L_RAJDHANI, SN_L_AUDIOWIDE, SN_L_N };
enum sn_vis { SN_V_NADA = 0, SN_V_BARRAS, SN_V_ESPEJO, SN_V_PUNTOS, SN_V_ONDA, SN_V_N };
enum sn_vis_color { SN_VC_TARJETA = 0, SN_VC_AZULROJO, SN_VC_ARCOIRIS, SN_VC_CARATULA, SN_VC_BLANCO, SN_VC_PROPIO, SN_VC_N };

#define SN_R_PORTADA 1u
#define SN_R_BARRA 2u
#define SN_R_APP 4u
#define SN_R_ALBUM 8u
#define SN_R_PAUSA 16u   /* en pausa (el vinilo se para, el brazo sube) */
#define SN_R_BRILLO 32u  /* visualizador con brillo (movimiento intenso) */

struct sn_raster_in {
	int diseno, tema, letra;
	float escala;  /* 1 = tamaño base */
	uint32_t flags; /* SN_R_* */
	/* colores propios 0xRRGGBB (tema SN_T_PROPIO) */
	uint32_t c_fondo, c_acento, c_texto;
	const char *titulo, *artista, *album, *app;
	const char *t_ahora, *t_total; /* "1:04", "3:34" ("" si no se sabe) */
	float progreso;  /* 0..1, <0 sin barra */
	const uint8_t *portada; /* imagen (jpg/png...) o NULL */
	size_t portada_len;
	uint32_t portada_hash;
	float giro;      /* grados del vinilo */
	float aparicion; /* 0..1 (entrada/salida) */
	int animacion;   /* 0 deslizar, 1 fundido, 2 sin animacion */
	int vis, vis_color;
	uint32_t vc1, vc2; /* 0xRRGGBB (SN_VC_PROPIO) */
	const float *niveles, *picos; /* SN_VIS_BANDAS valores 0..100 */
	/* rotulos en el idioma de OBS (NULL = español): "Sonando en %s", "AHORA SUENA" */
	const char *rot_sonando, *rot_ahora;
};

struct sn_raster_out {
	int ancho, alto, paso; /* RGBA premultiplicado */
	uint8_t *rgba;
};

/* Tamaño de la tarjeta (depende del diseño y la escala, nunca del texto) */
SN_UI_API void sn_raster_medida(int abi, int diseno, float escala, int *ancho, int *alto);
typedef void (*sn_raster_medida_fn)(int abi, int diseno, float escala, int *ancho, int *alto);
/* Dibuja la tarjeta (cualquier hilo). Devuelve 1 si ha ido bien. */
SN_UI_API int sn_raster_tarjeta(int abi, const struct sn_raster_in *in, struct sn_raster_out *out);
typedef int (*sn_raster_tarjeta_fn)(int abi, const struct sn_raster_in *in, struct sn_raster_out *out);
SN_UI_API void sn_raster_liberar(struct sn_raster_out *out);
typedef void (*sn_raster_liberar_fn)(struct sn_raster_out *out);
/* Registra las letras .ttf/.otf de una carpeta (UTF-8). Devuelve cuantas. */
SN_UI_API int sn_raster_letras(int abi, const char *dir);
typedef int (*sn_raster_letras_fn)(int abi, const char *dir);

#ifdef __cplusplus
}
#endif
