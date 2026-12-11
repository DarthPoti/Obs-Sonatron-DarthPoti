/*
 * Sonatron by DarthPoti - nucleo comun (sin OBS): reproductores vistos,
 * eleccion del que suena, historial del directo, aviso de derechos (DMCA),
 * patrones de titulo de ventana / archivo y formato del texto.
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Los lectores de cada sistema (SMTC, MediaRemote, MPRIS, ventanas, archivo)
 * llaman a sn_nucleo_actualizar()/sn_nucleo_quitar() desde sus hilos. El
 * nucleo elige el reproductor que se muestra y avisa al plugin con una
 * funcion que se llama SIEMPRE fuera del candado.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum sn_estado { SN_PARADO = 0, SN_SONANDO = 1, SN_PAUSA = 2 };

/* de donde viene la informacion (de mas fiable a menos) */
enum sn_origen { SN_OR_SISTEMA = 0, /* SMTC, MediaRemote o MPRIS */
		 SN_OR_VENTANA = 1, /* titulo de ventana (plan B, Windows) */
		 SN_OR_ARCHIVO = 2  /* archivo de texto (radio, otros programas) */
};

#define SN_MAX_SESIONES 24

typedef struct sn_sesion {
	char id[192];       /* unico por lector: bus MPRIS, AUMID de SMTC, "ventana:exe"... */
	char app[128];      /* nombre para mostrar: "Spotify", "VLC"... */
	char titulo[512];
	char artista[512];
	char album[256];
	int estado;         /* enum sn_estado */
	int origen;         /* enum sn_origen */
	int64_t pos_ms;     /* posicion en el instante pos_t_ns (-1 si no se sabe) */
	int64_t dur_ms;     /* duracion (0 si no se sabe) */
	uint64_t pos_t_ns;  /* reloj monotono del lector cuando se midio pos_ms */
	char portada_url[1024]; /* file://, http(s):// o "" */
	const uint8_t *portada;  /* datos de la imagen (se copian) o NULL */
	size_t portada_len;
	char portada_mime[32];
} sn_sesion;

/* Lo que el plugin recibe cuando cambia lo que hay que mostrar. */
typedef struct sn_pista {
	char id[192];
	char app[128];
	char titulo[512];
	char artista[512];
	char album[256];
	int estado;
	int origen;
	int64_t pos_ms, dur_ms;
	uint64_t pos_t_ns;
	char portada_url[1024];
	uint8_t *portada; /* copia propia del nucleo; valida solo durante la llamada */
	size_t portada_len;
	char portada_mime[32];
	uint32_t portada_hash; /* 0 sin portada */
	int dmca;              /* enum sn_dmca */
	bool hay;              /* false = no suena nada que mostrar */
} sn_pista;

enum sn_cambio { SN_CAMBIO_CANCION = 1, /* otra cancion (o empieza a sonar algo) */
		 SN_CAMBIO_ESTADO = 2,  /* pausa / sigue / posicion */
		 SN_CAMBIO_PORTADA = 4,
		 SN_CAMBIO_NADA = 8     /* ya no suena nada */
};

typedef void (*sn_aviso_fn)(void *data, const sn_pista *p, int cambios);

enum sn_dmca { SN_DMCA_SEGURA = 0, SN_DMCA_RIESGO = 1, SN_DMCA_DESCONOCIDA = 2 };

typedef struct sn_ajustes {
	/* lista de textos separados por comas o saltos de linea; se comparan sin
	 * mayusculas contra app e id. vacia = todas */
	char solo_apps[1024];
	char ignorar_apps[1024];
	char apps_seguras[1024]; /* musica sin derechos (para el aviso DMCA) */
	bool mostrar_en_pausa;   /* seguir mostrando la cancion en pausa */
	int segundos_pausa;      /* si mostrar_en_pausa=false, ocultar tras N s en pausa */
} sn_ajustes;

void sn_nucleo_iniciar(sn_aviso_fn fn, void *data);
void sn_nucleo_terminar(void);
void sn_nucleo_ajustes(const sn_ajustes *a);

/* desde los lectores (cualquier hilo) */
void sn_nucleo_actualizar(const sn_sesion *s);
void sn_nucleo_quitar(const char *id);
/* quita todas las sesiones cuyo id empieza por prefijo (al parar un lector) */
void sn_nucleo_quitar_prefijo(const char *prefijo);
/* revisar caducidades (pausas largas); llamarlo cada ~1 s */
void sn_nucleo_tic(void);

/* copia de lo que se muestra ahora (sin portada). false si no hay nada */
bool sn_nucleo_actual(sn_pista *out);
/* lista de reproductores vistos: escribe "app|estado|origen\n" por sesion */
size_t sn_nucleo_lista(char *buf, size_t n);

/* ---- historial del directo («setlist») ---- */
void sn_historial_empezar(int64_t epoch_s);  /* al empezar a emitir */
/* escribe el historial (texto) y lo vacia; devuelve canciones escritas */
int sn_historial_texto(char *buf, size_t n, bool ingles);
int sn_historial_cuantas(void);

/* ---- utilidades puras (tambien para las pruebas) ---- */
uint64_t sn_reloj_ns(void);
int sn_dmca_clasificar(const char *app, const char *id, const char *seguras);
bool sn_lista_contiene(const char *lista, const char *texto);
/* Patron: texto con {artista}, {titulo}, {album} y {*} (cualquier cosa).
 * true si casa con todo el texto; las partes salen recortadas. */
bool sn_patron_casar(const char *patron, const char *texto, char *artista, size_t na, char *titulo, size_t nt,
		     char *album, size_t nal);
/* Si no hay artista y el titulo es «Artista - Cancion.mp3», lo separa y quita
 * la extension. */
void sn_limpiar_titulo(char *artista, size_t na, char *titulo, size_t nt);
/* Apple Music para Windows manda «Artista — Álbum» en el campo artista y el
 * álbum vacío: lo separa (solo si app_id es de Apple Music o iTunes). */
bool sn_separar_apple(const char *app_id, char *artista, size_t na, char *album, size_t nal);
/* Formato del texto: {titulo} {artista} {album} {app}. Si un campo esta
 * vacio, quita el separador que lo acompaña (« - », « · », « | », « — »). */
void sn_formatear(const char *fmt, const sn_pista *p, char *out, size_t n);
/* nombre bonito para un id de SMTC/MPRIS/bundle de Mac */
void sn_nombre_app(const char *id, char *out, size_t n);
/* true si el id es de una app conocida (tabla propia) */
bool sn_nombre_conocido(const char *id, char *out, size_t n);
uint32_t sn_hash(const void *data, size_t len);
size_t sn_base64_decodificar(const char *in, uint8_t *out, size_t max);

/* registro (el plugin lo apunta a blog) */
typedef void (*sn_log_fn)(int nivel, const char *msg);
void sn_log_poner(sn_log_fn fn);
void sn_log(int nivel, const char *fmt, ...);
#define SN_LOG_ERROR 100
#define SN_LOG_AVISO 200
#define SN_LOG_INFO 300
#define SN_LOG_DEBUG 400

void sn_copiar(char *dst, size_t n, const char *src);

#ifdef __cplusplus
}
#endif
