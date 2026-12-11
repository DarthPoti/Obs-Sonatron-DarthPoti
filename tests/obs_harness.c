/* Sonatron by DarthPoti - prueba con libobs real (Linux, Xvfb)
 *
 * Carga OBS sin interfaz con el texto freetype2 y Sonatron, crea la fuente,
 * deja que el lector MPRIS vea a los reproductores (falsos o VLC), saca
 * capturas de la fuente a PPM y mide la CPU de todo el proceso.
 *
 * uso: harness sonatron.so datos ft2.so ft2_datos carpeta_salida modo segundos
 *   modo con  : con Sonatron y su fuente
 *   modo base : solo OBS (para restar el consumo propio de OBS)
 *   modo texto: OBS con una fuente de texto normal (referencia justa)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

static int lineas_suena = 0, lineas_portada_mal = 0;

static void log_handler(int lvl, const char *fmt, va_list args, void *p)
{
	char buf[4096];
	vsnprintf(buf, sizeof(buf), fmt, args);
	if (strstr(buf, "Sonatron") || lvl <= LOG_WARNING) {
		printf("LOG %s\n", buf);
		fflush(stdout);
	}
	if (strstr(buf, "Ahora suena"))
		lineas_suena++;
	if (strstr(buf, "portada no se pudo"))
		lineas_portada_mal++;
}

static double cpu(void)
{
	struct rusage r;
	getrusage(RUSAGE_SELF, &r);
	return r.ru_utime.tv_sec + r.ru_utime.tv_usec / 1e6 + r.ru_stime.tv_sec + r.ru_stime.tv_usec / 1e6;
}

static bool cargar(const char *bin, const char *data)
{
	obs_module_t *m = NULL;
	int r = obs_open_module(&m, bin, data);
	if (r != MODULE_SUCCESS || !obs_init_module(m)) {
		printf("no carga %s (%d)\n", bin, r);
		return false;
	}
	return true;
}

static void captura(obs_source_t *s, const char *ruta)
{
	uint32_t w = obs_source_get_width(s), h = obs_source_get_height(s);
	obs_enter_graphics();
	gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_stagesurf_t *st = gs_stagesurface_create(w, h, GS_RGBA);
	if (gs_texrender_begin(tr, w, h)) {
		struct vec4 negro;
		vec4_zero(&negro);
		gs_clear(GS_CLEAR_COLOR, &negro, 0.0f, 0);
		gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);
		gs_blend_state_push();
		gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
		obs_source_video_render(s);
		gs_blend_state_pop();
		gs_texrender_end(tr);
		gs_stage_texture(st, gs_texrender_get_texture(tr));
		uint8_t *d;
		uint32_t ls;
		if (gs_stagesurface_map(st, &d, &ls)) {
			FILE *f = fopen(ruta, "wb");
			if (f) {
				fprintf(f, "P6\n%u %u\n255\n", w, h);
				for (uint32_t y = 0; y < h; y++)
					for (uint32_t x = 0; x < w; x++) {
						uint8_t *px = d + y * ls + x * 4;
						/* sobre el gris oscuro de la vista previa de OBS */
						float a = px[3] / 255.0f;
						uint8_t rgb[3];
						for (int k = 0; k < 3; k++)
							rgb[k] = (uint8_t)(px[k] + (1 - a) * 0x2b);
						fwrite(rgb, 1, 3, f);
					}
				fclose(f);
				printf("CAPTURA %s\n", ruta);
			}
			gs_stagesurface_unmap(st);
		}
	}
	gs_stagesurface_destroy(st);
	gs_texrender_destroy(tr);
	obs_leave_graphics();
}

int main(int argc, char **argv)
{
	if (argc < 8) {
		fprintf(stderr, "uso: harness sonatron.so datos ft2.so ft2_datos salida modo segundos\n");
		return 2;
	}
	const char *salida = argv[5];
	bool con = !strcmp(argv[6], "con");
	bool texto = !strcmp(argv[6], "texto");
	int segundos = atoi(argv[7]);
	setvbuf(stdout, NULL, _IOLBF, 0);
	base_set_log_handler(log_handler, NULL);
	if (!obs_startup("es-ES", getenv("SN_CONFIG"), NULL)) {
		printf("obs_startup fallo\n");
		return 1;
	}
	struct obs_video_info ovi = {0};
	ovi.graphics_module = "libobs-opengl.so.30";
	ovi.fps_num = 30;
	ovi.fps_den = 1;
	ovi.base_width = ovi.output_width = 1280;
	ovi.base_height = ovi.output_height = 720;
	ovi.output_format = VIDEO_FORMAT_NV12;
	ovi.colorspace = VIDEO_CS_709;
	ovi.range = VIDEO_RANGE_PARTIAL;
	ovi.adapter = 0;
	ovi.gpu_conversion = true;
	ovi.scale_type = OBS_SCALE_BICUBIC;
	int rv = obs_reset_video(&ovi);
	if (rv != OBS_VIDEO_SUCCESS) {
		ovi.graphics_module = "libobs-opengl";
		rv = obs_reset_video(&ovi);
	}
	if (rv != OBS_VIDEO_SUCCESS) {
		printf("obs_reset_video fallo (%d)\n", rv);
		return 1;
	}
	struct obs_audio_info ai = {48000, SPEAKERS_STEREO};
	obs_reset_audio(&ai);
	if (!cargar(argv[3], argv[4]))
		return 1;
	if (con && !cargar(argv[1], argv[2]))
		return 1;
	obs_post_load_modules();
	obs_source_t *s = NULL;
	if (con) {
		s = obs_source_create("sonatron_fuente", "Sonatron", NULL, NULL);
		if (!s) {
			printf("no se crea la fuente\n");
			return 1;
		}
		/* que se vea en la salida, como en una escena */
		obs_set_output_source(0, s);
	}
	if (texto) {
		/* referencia: una fuente de texto normal de OBS con portada (imagen) */
		obs_data_t *d = obs_data_create();
		obs_data_set_string(d, "text", "Bad Bunny - Tití Me Preguntó · referencia");
		s = obs_source_create("text_ft2_source_v2", "Texto", d, NULL);
		obs_data_release(d);
		obs_set_output_source(0, s);
	}
	double c0 = cpu();
	uint64_t t0 = os_gettime_ns();
	int capt = 0;
	while ((os_gettime_ns() - t0) / 1000000000ull < (uint64_t)segundos) {
		os_sleep_ms(100);
		double t = (os_gettime_ns() - t0) / 1e9;
		if (con && capt < 3 && t > 4.0 + capt * 5.0) {
			char r[1024];
			snprintf(r, sizeof(r), "%s/captura-%d.ppm", salida, ++capt);
			captura(s, r);
		}
	}
	double c1 = cpu();
	printf("CPU %s: %.3f s en %d s (%.2f %% de un nucleo)\n", con ? "con Sonatron" : texto ? "texto normal" : "OBS solo", c1 - c0, segundos,
	       (c1 - c0) * 100 / segundos);
	if (s) {
		obs_set_output_source(0, NULL);
		obs_source_release(s);
	}
	uint64_t tc = os_gettime_ns();
	obs_shutdown();
	printf("CIERRE de OBS: %.0f ms\n", (os_gettime_ns() - tc) / 1e6);
	printf("canciones anunciadas: %d, portadas ilegibles: %d\n", lineas_suena, lineas_portada_mal);
	return (con && lineas_suena == 0) ? 1 : 0;
}
