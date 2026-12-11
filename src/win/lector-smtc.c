/*
 * Sonatron by DarthPoti - lector de Windows: carga sonatron-smtc.dll
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * El plugin se compila con MinGW y SMTC necesita C++/WinRT (MSVC): la parte
 * de Windows va en una DLL aparte, junto al plugin, con interfaz C plana.
 * Si la DLL falta o no carga, Sonatron sigue con el plan B (ventanas) y el
 * archivo de texto.
 */
#include "../lector.h"
#include "../nucleo.h"
#include "smtc-api.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

static HMODULE dll = NULL;
static sn_smtc_iniciar_t f_iniciar;
static sn_smtc_parar_t f_parar;
static sn_smtc_orden_t f_orden;
static char estado[256] = "sin iniciar";
static bool activo = false;

const char *sn_sistema_estado(void)
{
	return estado;
}

static void cb_log(int nivel, const char *msg)
{
	sn_log(nivel, "%s", msg);
}

static void cb_info(void *data, const sn_smtc_info *i, int quitada)
{
	char id[192];
	snprintf(id, sizeof(id), SN_ID_SMTC "%s", i->id ? i->id : "");
	if (quitada) {
		sn_nucleo_quitar(id);
		return;
	}
	sn_sesion s;
	memset(&s, 0, sizeof(s));
	sn_copiar(s.id, sizeof(s.id), id);
	sn_nombre_app(i->app_id, s.app, sizeof(s.app));
	sn_copiar(s.titulo, sizeof(s.titulo), i->titulo);
	sn_copiar(s.artista, sizeof(s.artista), i->artista);
	sn_copiar(s.album, sizeof(s.album), i->album);
	sn_separar_apple(i->app_id, s.artista, sizeof(s.artista), s.album, sizeof(s.album));
	/* YouTube en el navegador: «Artista - Cancion» en el titulo y sin artista,
	 * o el canal como artista. Solo se separa si no hay artista. */
	if (!*s.artista)
		sn_limpiar_titulo(s.artista, sizeof(s.artista), s.titulo, sizeof(s.titulo));
	s.estado = i->estado == 1 ? SN_SONANDO : i->estado == 2 ? SN_PAUSA : SN_PARADO;
	s.origen = SN_OR_SISTEMA;
	s.pos_ms = i->pos_ms;
	s.dur_ms = i->dur_ms;
	s.pos_t_ns = sn_reloj_ns();
	s.portada = i->portada;
	s.portada_len = i->portada_len;
	sn_copiar(s.portada_mime, sizeof(s.portada_mime), i->portada_mime);
	sn_nucleo_actualizar(&s);
}

static HMODULE cargar_dll(void)
{
	/* junto a nuestra DLL (sonatron.dll), sea cual sea la carpeta de OBS */
	HMODULE yo = NULL;
	wchar_t ruta[MAX_PATH * 2];
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				(LPCWSTR)(void *)cargar_dll, &yo))
		return NULL;
	DWORD n = GetModuleFileNameW(yo, ruta, MAX_PATH * 2);
	if (!n || n >= MAX_PATH * 2)
		return NULL;
	wchar_t *barra = wcsrchr(ruta, L'\\');
	if (!barra)
		return NULL;
	wcscpy(barra + 1, L"sonatron-smtc.dll");
	return LoadLibraryExW(ruta, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

bool sn_sistema_iniciar(void)
{
	if (activo)
		return true;
	if (!dll) {
		dll = cargar_dll();
		if (!dll) {
			snprintf(estado, sizeof(estado), "falta sonatron-smtc.dll (error %lu)", GetLastError());
			sn_log(SN_LOG_AVISO, "SMTC: %s; solo se usara el plan B", estado);
			return false;
		}
		sn_smtc_version_t v = (sn_smtc_version_t)(void *)GetProcAddress(dll, "sn_smtc_version");
		f_iniciar = (sn_smtc_iniciar_t)(void *)GetProcAddress(dll, "sn_smtc_iniciar");
		f_parar = (sn_smtc_parar_t)(void *)GetProcAddress(dll, "sn_smtc_parar");
		f_orden = (sn_smtc_orden_t)(void *)GetProcAddress(dll, "sn_smtc_orden");
		if (!v || v() != SN_SMTC_VERSION || !f_iniciar || !f_parar || !f_orden) {
			snprintf(estado, sizeof(estado), "sonatron-smtc.dll de otra version");
			sn_log(SN_LOG_AVISO, "SMTC: %s", estado);
			f_iniciar = NULL;
			return false;
		}
	}
	if (!f_iniciar || !f_iniciar(cb_info, NULL, cb_log)) {
		snprintf(estado, sizeof(estado), "SMTC no arranca");
		return false;
	}
	activo = true;
	snprintf(estado, sizeof(estado), "SMTC (controles multimedia de Windows) activo");
	return true;
}

void sn_sistema_parar(void)
{
	if (!activo)
		return;
	f_parar();
	activo = false;
	sn_nucleo_quitar_prefijo(SN_ID_SMTC);
}

bool sn_sistema_orden(const char *id, int orden, int64_t arg)
{
	if (!activo || !id)
		return false;
	size_t lp = strlen(SN_ID_SMTC);
	if (strncmp(id, SN_ID_SMTC, lp))
		return false;
	return f_orden(id + lp, orden, (long long)arg) != 0;
}
