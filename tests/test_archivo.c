/* Sonatron by DarthPoti - pruebas del lector de archivo de texto
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "../src/lector.h"
#include "../src/nucleo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char *sn_texto_a_utf8(const unsigned char *b, size_t n);
bool sn_archivo_analizar(const char *texto, const char *pat, char *art, size_t na, char *tit, size_t nt);

static int ok = 0, mal = 0;
#define CHECK(c, ...) do { if (c) ok++; else { mal++; printf("FALLO %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char visto[1024] = "";
static void aviso(void *d, const sn_pista *p, int c)
{
	if (p->hay)
		snprintf(visto, sizeof(visto), "%s|%s|%s", p->app, p->artista, p->titulo);
	else
		strcpy(visto, "NADA");
}

int main(void)
{
	char a[256], t[256];
	/* UTF-16 LE con BOM: «Rosalía - Despechá» */
	const char *u8 = "Rosalía - Despechá";
	unsigned char u16[128];
	size_t n = 0;
	u16[n++] = 0xFF; u16[n++] = 0xFE;
	for (const unsigned char *p = (const unsigned char *)u8; *p;) {
		unsigned cp;
		if (*p < 0x80) cp = *p++;
		else { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
		u16[n++] = cp & 0xFF; u16[n++] = cp >> 8;
	}
	char *c = sn_texto_a_utf8(u16, n);
	CHECK(!strcmp(c, u8), "utf16 '%s'", c);
	free(c);
	/* Windows-1252: «Canción» con ó = 0xF3 y comillas tipograficas 0x93/0x94 */
	const unsigned char w[] = {'E','s','t','o','p','a',' ','-',' ',0x93,'C','a','n','c','i',0xF3,'n',0x94};
	c = sn_texto_a_utf8(w, sizeof(w));
	CHECK(!strcmp(c, "Estopa - \xe2\x80\x9c" "Canción\xe2\x80\x9d"), "1252 '%s'", c);
	free(c);
	CHECK(sn_archivo_analizar("\n  \r\nQueen - Bohemian Rhapsody\nsegunda", NULL, a, sizeof(a), t, sizeof(t)) &&
	      !strcmp(a, "Queen") && !strcmp(t, "Bohemian Rhapsody"), "linea '%s' '%s'", a, t);
	CHECK(sn_archivo_analizar("Bohemian Rhapsody / Queen", "{titulo} / {artista}", a, sizeof(a), t, sizeof(t)) &&
	      !strcmp(a, "Queen") && !strcmp(t, "Bohemian Rhapsody"), "patron '%s' '%s'", a, t);
	CHECK(sn_archivo_analizar("Cuña publicitaria", NULL, a, sizeof(a), t, sizeof(t)) && !*a &&
	      !strcmp(t, "Cuña publicitaria"), "sin separador '%s' '%s'", a, t);
	CHECK(sn_archivo_analizar("<?xml?><Song><Artist>Estopa</Artist><TITLE>Vino Tinto</TITLE></Song>", NULL, a,
				  sizeof(a), t, sizeof(t)) && !strcmp(a, "Estopa") && !strcmp(t, "Vino Tinto"),
	      "xml '%s' '%s'", a, t);
	CHECK(!sn_archivo_analizar("  \n \n", NULL, a, sizeof(a), t, sizeof(t)), "vacio");
	/* lector de verdad sobre un archivo */
	char ruta[] = "/tmp/sonatron-radioXXXXXX";
	int fd = mkstemp(ruta);
	close(fd);
	sn_nucleo_iniciar(aviso, NULL);
	sn_ajustes aj;
	memset(&aj, 0, sizeof(aj));
	sn_nucleo_ajustes(&aj);
	FILE *f = fopen(ruta, "w"); fputs("Estopa - Como Camarón\n", f); fclose(f);
	sn_archivo_iniciar(ruta, "", "Radio Tron", 0);
	sleep(2);
	CHECK(!strcmp(visto, "Radio Tron|Estopa|Como Camarón"), "archivo 1 '%s'", visto);
	f = fopen(ruta, "w"); fputs("Queen - Under Pressure (más largo)\n", f); fclose(f);
	sleep(2);
	CHECK(!strcmp(visto, "Radio Tron|Queen|Under Pressure (más largo)"), "archivo 2 '%s'", visto);
	f = fopen(ruta, "w"); fclose(f);
	sleep(2);
	CHECK(!strcmp(visto, "NADA"), "archivo vacio '%s'", visto);
	sn_archivo_parar();
	sn_nucleo_terminar();
	unlink(ruta);
	printf("archivo: %d de %d\n", ok, ok + mal);
	return mal ? 1 : 0;
}
