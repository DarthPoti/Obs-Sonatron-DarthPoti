/* Sonatron by DarthPoti - prueba de un lector del sistema sin OBS
 *
 * Arranca el lector de este sistema (MPRIS, SMTC o MediaRemote), escribe
 * cada cambio que llega al nucleo, manda ordenes a la hora indicada y al
 * final mide la CPU usada por todo el proceso.
 *
 * uso: test_lector segundos ["espera1|espera2"] ["3:siguiente,6:pausa"]
 *   espera: titulos que tienen que verse (si falta alguno, sale con 1)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "../src/lector.h"
#include "../src/nucleo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

static char vistos[8192] = "";
static int cambios_n = 0;
static char id_actual[192] = "";
static uint64_t t0;

static double seg(void)
{
	return (double)(sn_reloj_ns() - t0) / 1e9;
}

static void aviso(void *d, const sn_pista *p, int cambios)
{
	cambios_n++;
	if (!p->hay) {
		printf("[%6.2f] NADA (no suena nada)\n", seg());
	} else {
		char txt[1200];
		sn_formatear("{artista} - {titulo}", p, txt, sizeof(txt));
		printf("[%6.2f] %s%s%s | %s | album=%s | %s | app=%s | pos=%lld/%lld ms | portada=%s%s | dmca=%d\n", seg(),
		       (cambios & SN_CAMBIO_CANCION) ? "CANCION " : "", (cambios & SN_CAMBIO_ESTADO) ? "ESTADO " : "",
		       (cambios & SN_CAMBIO_PORTADA) ? "PORTADA " : "", txt, p->album,
		       p->estado == SN_SONANDO ? "sonando" : p->estado == SN_PAUSA ? "pausa" : "parado", p->app,
		       (long long)p->pos_ms, (long long)p->dur_ms,
		       p->portada_len ? "datos " : (*p->portada_url ? "url " : "no"),
		       p->portada_len ? "" : p->portada_url, p->dmca);
		if (strlen(vistos) + strlen(p->titulo) + 2 < sizeof(vistos)) {
			strcat(vistos, p->titulo);
			strcat(vistos, "\n");
		}
		sn_copiar(id_actual, sizeof(id_actual), p->id);
	}
	fflush(stdout);
}

static void dormir_ms(int ms)
{
#ifdef _WIN32
	Sleep((DWORD)ms);
#else
	usleep((useconds_t)ms * 1000);
#endif
}

static double cpu_s(void)
{
#ifdef _WIN32
	FILETIME a, b, k, u;
	GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
	ULARGE_INTEGER kk = {.LowPart = k.dwLowDateTime, .HighPart = k.dwHighDateTime};
	ULARGE_INTEGER uu = {.LowPart = u.dwLowDateTime, .HighPart = u.dwHighDateTime};
	return (double)(kk.QuadPart + uu.QuadPart) / 1e7;
#else
	struct rusage r;
	getrusage(RUSAGE_SELF, &r);
	return r.ru_utime.tv_sec + r.ru_utime.tv_usec / 1e6 + r.ru_stime.tv_sec + r.ru_stime.tv_usec / 1e6;
#endif
}

static long memoria_kb(void)
{
#ifdef _WIN32
	return 0;
#else
	struct rusage r;
	getrusage(RUSAGE_SELF, &r);
	return r.ru_maxrss;
#endif
}

int main(int argc, char **argv)
{
	int total = argc > 1 ? atoi(argv[1]) : 20;
	const char *espera = argc > 2 ? argv[2] : "";
	const char *ordenes = argc > 3 ? argv[3] : "";
	setvbuf(stdout, NULL, _IOLBF, 0);
	t0 = sn_reloj_ns();
	sn_nucleo_iniciar(aviso, NULL);
	sn_ajustes a;
	memset(&a, 0, sizeof(a));
	a.mostrar_en_pausa = true;
	sn_nucleo_ajustes(&a);
	bool con_ventanas = getenv("SN_VENTANAS") != NULL;
	bool sin_sistema = getenv("SN_SIN_SISTEMA") != NULL;
	if (con_ventanas)
		sn_ventanas_iniciar(getenv("SN_PATRONES"));
	if (!sin_sistema && !sn_sistema_iniciar()) {
		printf("el lector no arranca: %s\n", sn_sistema_estado());
		return 1;
	}
	double cpu0 = cpu_s();
	bool hecha[32] = {0};
	for (int ms = 0; ms < total * 1000; ms += 100) {
		dormir_ms(100);
		if (ms % 1000 == 0)
			sn_nucleo_tic();
		/* ordenes «seg:orden» */
		const char *p = ordenes;
		int k = 0;
		while (*p && k < 32) {
			int s = atoi(p);
			const char *dp = strchr(p, ':');
			if (!dp)
				break;
			const char *fin = strchr(dp, ',');
			char nom[32];
			size_t l = fin ? (size_t)(fin - dp - 1) : strlen(dp + 1);
			if (l >= sizeof(nom))
				l = sizeof(nom) - 1;
			memcpy(nom, dp + 1, l);
			nom[l] = 0;
			if (!hecha[k] && ms >= s * 1000) {
				hecha[k] = true;
				int o = !strcmp(nom, "siguiente") ? SN_ORDEN_SIGUIENTE
					: !strcmp(nom, "anterior") ? SN_ORDEN_ANTERIOR
					: !strcmp(nom, "pausa")    ? SN_ORDEN_PAUSA
					: !strcmp(nom, "ir")       ? SN_ORDEN_IR
								   : 0;
				bool r = sn_sistema_orden(id_actual, o, 30000) || sn_ventanas_orden(id_actual, o, 30000);
				printf("[%6.2f] ORDEN %s a %s: %s\n", seg(), nom, id_actual, r ? "enviada" : "NO");
			}
			k++;
			p = fin ? fin + 1 : p + strlen(p);
		}
	}
	double cpu1 = cpu_s();
	char lista[2048];
	sn_nucleo_lista(lista, sizeof(lista));
	printf("reproductores vistos:\n%s", lista);
	printf("estado del lector: %s\n", sn_sistema_estado());
	uint64_t tp = sn_reloj_ns();
	sn_sistema_parar();
	sn_ventanas_parar();
	double tparar = (double)(sn_reloj_ns() - tp) / 1e6;
	sn_nucleo_terminar();
	printf("CPU: %.3f s en %d s (%.2f %% de un nucleo), memoria max %ld KB, cambios %d, parar %.0f ms\n",
	       cpu1 - cpu0, total, (cpu1 - cpu0) * 100.0 / total, memoria_kb(), cambios_n, tparar);
	int faltan = 0;
	const char *e = espera;
	while (*e) {
		const char *f = strchr(e, '|');
		char t[256];
		size_t l = f ? (size_t)(f - e) : strlen(e);
		if (l >= sizeof(t))
			l = sizeof(t) - 1;
		memcpy(t, e, l);
		t[l] = 0;
		if (*t && !strstr(vistos, t)) {
			printf("FALTA: %s\n", t);
			faltan++;
		}
		e = f ? f + 1 : e + l;
	}
	printf(faltan ? "RESULTADO: FALLO\n" : "RESULTADO: OK\n");
	return faltan ? 1 : 0;
}
