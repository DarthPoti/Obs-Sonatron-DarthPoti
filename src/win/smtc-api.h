/*
 * Sonatron by DarthPoti - interfaz C de sonatron-smtc.dll (Windows)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * La DLL se compila con MSVC (C++/WinRT) y el plugin con MinGW: entre los
 * dos solo pasan tipos C sencillos. Nada de memoria que libere el otro: los
 * textos y la portada valen solo durante la llamada.
 */
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sn_smtc_info {
	const char *id;      /* unico por sesion: "Spotify.exe#1" */
	const char *app_id;  /* AUMID tal cual: "Spotify.exe", "308046B0AF4A39CB"... */
	const char *titulo;
	const char *artista;
	const char *album;
	int estado;          /* 0 parado, 1 sonando, 2 pausa */
	long long pos_ms;    /* -1 si no se sabe */
	long long dur_ms;
	const unsigned char *portada;
	size_t portada_len;
	const char *portada_mime;
} sn_smtc_info;

/* quitada=1: la sesion se ha cerrado (solo id es valido) */
typedef void (*sn_smtc_cb)(void *data, const sn_smtc_info *info, int quitada);
typedef void (*sn_smtc_log)(int nivel, const char *msg);

#define SN_SMTC_VERSION 1

typedef int (*sn_smtc_version_t)(void);
typedef int (*sn_smtc_iniciar_t)(sn_smtc_cb cb, void *data, sn_smtc_log log);
typedef void (*sn_smtc_parar_t)(void);
typedef int (*sn_smtc_orden_t)(const char *id, int orden, long long arg);

#ifdef __cplusplus
}
#endif
