/*
 * Sonatron by DarthPoti - fuente «Sonatron · Música sonando» (prueba, fase 0)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Tarjeta sencilla: portada, titulo, artista (y app) y barra de progreso.
 * Los diseños gama Tron de verdad llegan en la fase 1. Todo se dibuja en el
 * hilo grafico con lo que ya preparo el trabajador: aqui no se lee nada del
 * disco ni de la red.
 */
#include <obs-module.h>
#include <graphics/vec4.h>
#include <util/platform.h>
#include <string.h>
#include "plugin.h"

struct fuente {
	obs_source_t *src;
	obs_source_t *txt_titulo, *txt_artista;
	uint32_t ancho, alto;
	bool con_portada, mostrar_app, ocultar;
	uint32_t c_fondo, c_texto, c_texto2, c_barra;
	uint64_t version;
	sn_pista p;
	float alfa; /* aparece/desaparece suave */
};

static const char *nombre(void *u)
{
	return obs_module_text("Fuente.Nombre");
}

static obs_source_t *crear_texto(const char *nombre_hijo)
{
	static const char *ids[] = {"text_gdiplus_v3", "text_gdiplus_v2", "text_ft2_source_v2", "text_ft2_source"};
	for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		/* OBS crea una fuente «perdida» si el tipo no existe: comprobarlo antes */
		if (!obs_source_get_display_name(ids[i]))
			continue;
		obs_source_t *s = obs_source_create_private(ids[i], nombre_hijo, NULL);
		if (s)
			return s;
	}
	return NULL;
}

static const char *fuente_letra(void)
{
#if defined(_WIN32)
	return "Segoe UI";
#elif defined(__APPLE__)
	return "Helvetica Neue";
#else
	return "Sans Serif";
#endif
}

static void poner_texto(obs_source_t *t, const char *texto, int tam, bool negrita, uint32_t color, uint32_t ancho)
{
	if (!t)
		return;
	obs_data_t *d = obs_data_create();
	obs_data_t *f = obs_data_create();
	obs_data_set_string(f, "face", fuente_letra());
	obs_data_set_int(f, "size", tam);
	obs_data_set_string(f, "style", negrita ? "Bold" : "Regular");
	obs_data_set_int(f, "flags", negrita ? 1 : 0);
	obs_data_set_obj(d, "font", f);
	obs_data_set_string(d, "text", texto && *texto ? texto : " ");
	/* freetype2 */
	obs_data_set_int(d, "color1", color);
	obs_data_set_int(d, "color2", color);
	obs_data_set_int(d, "custom_width", ancho);
	obs_data_set_bool(d, "word_wrap", false);
	/* gdiplus (Windows) */
	obs_data_set_int(d, "color", color & 0xFFFFFF);
	obs_data_set_int(d, "opacity", 100);
	obs_data_set_bool(d, "extents", true);
	obs_data_set_int(d, "extents_cx", ancho);
	obs_data_set_int(d, "extents_cy", (int)(tam * 1.45));
	obs_data_set_bool(d, "extents_wrap", false);
	obs_source_update(t, d);
	obs_data_release(f);
	obs_data_release(d);
}

static void actualizar_textos(struct fuente *f)
{
	uint32_t margen = f->alto / 8;
	uint32_t x0 = f->con_portada ? f->alto : margen;
	uint32_t ancho_txt = f->ancho > x0 + margen ? f->ancho - x0 - margen : 10;
	char titulo[1100], linea2[1100];
	if (f->p.hay) {
		sn_copiar(titulo, sizeof(titulo), *f->p.titulo ? f->p.titulo : f->p.artista);
		sn_pista q = f->p;
		sn_formatear(f->mostrar_app ? "{artista} · {app}" : "{artista}", &q, linea2, sizeof(linea2));
		if (!*f->p.titulo)
			linea2[0] = 0;
	} else {
		titulo[0] = linea2[0] = 0;
	}
	poner_texto(f->txt_titulo, titulo, (int)(f->alto * 0.27), true, f->c_texto, ancho_txt);
	poner_texto(f->txt_artista, linea2, (int)(f->alto * 0.20), false, f->c_texto2, ancho_txt);
}

static void update(void *data, obs_data_t *s)
{
	struct fuente *f = data;
	f->ancho = (uint32_t)obs_data_get_int(s, "ancho");
	f->alto = (uint32_t)obs_data_get_int(s, "alto");
	if (f->ancho < 100)
		f->ancho = 100;
	if (f->alto < 40)
		f->alto = 40;
	f->con_portada = obs_data_get_bool(s, "portada");
	f->mostrar_app = obs_data_get_bool(s, "mostrar_app");
	f->ocultar = obs_data_get_bool(s, "ocultar");
	f->c_fondo = (uint32_t)obs_data_get_int(s, "color_fondo");
	f->c_texto = (uint32_t)obs_data_get_int(s, "color_texto");
	f->c_texto2 = (uint32_t)obs_data_get_int(s, "color_texto2");
	f->c_barra = (uint32_t)obs_data_get_int(s, "color_barra");
	f->version = (uint64_t)-1; /* rehacer textos en el siguiente tic */
}

static void defaults(obs_data_t *s)
{
	obs_data_set_default_int(s, "ancho", 640);
	obs_data_set_default_int(s, "alto", 128);
	obs_data_set_default_bool(s, "portada", true);
	obs_data_set_default_bool(s, "mostrar_app", true);
	obs_data_set_default_bool(s, "ocultar", true);
	/* colores de OBS: 0xAABBGGRR. Fondo #11161d, textos claros, barra #3e8fd6 */
	obs_data_set_default_int(s, "color_fondo", 0xE61D1611);
	obs_data_set_default_int(s, "color_texto", 0xFFF0EBE6);
	obs_data_set_default_int(s, "color_texto2", 0xFFB4A89C);
	obs_data_set_default_int(s, "color_barra", 0xFFD68F3E);
}

static obs_properties_t *propiedades(void *data)
{
	obs_properties_t *p = obs_properties_create();
	obs_properties_add_text(p, "info", obs_module_text("Fuente.Info"), OBS_TEXT_INFO);
	obs_properties_add_int(p, "ancho", obs_module_text("Fuente.Ancho"), 100, 3840, 1);
	obs_properties_add_int(p, "alto", obs_module_text("Fuente.Alto"), 40, 1080, 1);
	obs_properties_add_bool(p, "portada", obs_module_text("Fuente.Portada"));
	obs_properties_add_bool(p, "mostrar_app", obs_module_text("Fuente.MostrarApp"));
	obs_properties_add_bool(p, "ocultar", obs_module_text("Fuente.Ocultar"));
	obs_properties_add_color_alpha(p, "color_fondo", obs_module_text("Fuente.ColorFondo"));
	obs_properties_add_color_alpha(p, "color_texto", obs_module_text("Fuente.ColorTexto"));
	obs_properties_add_color_alpha(p, "color_texto2", obs_module_text("Fuente.ColorTexto2"));
	obs_properties_add_color_alpha(p, "color_barra", obs_module_text("Fuente.ColorBarra"));
	return p;
}

static void *crear(obs_data_t *s, obs_source_t *src)
{
	struct fuente *f = bzalloc(sizeof(*f));
	f->src = src;
	f->txt_titulo = crear_texto("sonatron-titulo");
	f->txt_artista = crear_texto("sonatron-artista");
	if (!f->txt_titulo)
		blog(LOG_WARNING, "[Sonatron] no hay fuente de texto en este OBS: solo se vera la portada");
	update(f, s);
	return f;
}

static void destruir(void *data)
{
	struct fuente *f = data;
	obs_source_release(f->txt_titulo);
	obs_source_release(f->txt_artista);
	bfree(f);
}

static uint32_t ancho(void *data)
{
	return ((struct fuente *)data)->ancho;
}

static uint32_t alto(void *data)
{
	return ((struct fuente *)data)->alto;
}

static void tick(void *data, float seconds)
{
	struct fuente *f = data;
	uint64_t v;
	sn_pista p;
	sn_plugin_pista(&p, &v);
	if (v != f->version) {
		f->version = v;
		/* al desaparecer se queda el texto anterior mientras se funde */
		if (p.hay || !f->ocultar)
			f->p = p;
		else
			f->p.hay = false;
		if (p.hay || !f->ocultar)
			actualizar_textos(f);
	}
	float objetivo = (f->p.hay || !f->ocultar) ? 1.0f : 0.0f;
	float paso = seconds * 4.0f; /* 250 ms */
	if (f->alfa < objetivo)
		f->alfa = f->alfa + paso > objetivo ? objetivo : f->alfa + paso;
	else if (f->alfa > objetivo)
		f->alfa = f->alfa - paso < objetivo ? objetivo : f->alfa - paso;
}

static void rect(uint32_t color, float alfa, float x, float y, float w, float h)
{
	if (w < 1.0f || h < 1.0f)
		return;
	gs_effect_t *e = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *c = gs_effect_get_param_by_name(e, "color");
	struct vec4 v;
	vec4_from_rgba(&v, color);
	v.w *= alfa;
	gs_effect_set_vec4(c, &v);
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0);
	while (gs_effect_loop(e, "Solid"))
		gs_draw_sprite(NULL, 0, (uint32_t)w, (uint32_t)h);
	gs_matrix_pop();
}

static void render(void *data, gs_effect_t *effect)
{
	struct fuente *f = data;
	if (f->alfa <= 0.001f)
		return;
	const float a = f->alfa;
	const float W = (float)f->ancho, H = (float)f->alto;
	const float m = H / 8.0f;
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);
	rect(f->c_fondo, a, 0, 0, W, H);
	/* franja de marca a la izquierda: rojo y azul gama Tron */
	rect(0xFF5546CF, a, 0, 0, 4, H / 2);
	rect(f->c_barra, a, 0, H / 2, 4, H / 2);
	float x0 = m;
	if (f->con_portada) {
		float lado = H - 2 * m;
		uint32_t cx = 0, cy = 0;
		gs_texture_t *t = sn_plugin_portada(&cx, &cy);
		if (t && f->p.hay && f->p.portada_hash) {
			gs_effect_t *e = obs_get_base_effect(OBS_EFFECT_DEFAULT);
			gs_eparam_t *img = gs_effect_get_param_by_name(e, "image");
			gs_effect_set_texture(img, t);
			gs_matrix_push();
			gs_matrix_translate3f(m, m, 0);
			while (gs_effect_loop(e, "Draw"))
				gs_draw_sprite(t, 0, (uint32_t)lado, (uint32_t)lado);
			gs_matrix_pop();
		} else {
			/* sin portada: cuadro con los colores de marca */
			rect(0xFF2B211A, a, m, m, lado, lado);
			rect(f->c_barra, a, m + lado * 0.42f, m + lado * 0.2f, lado * 0.08f, lado * 0.5f);
			rect(f->c_barra, a, m + lado * 0.3f, m + lado * 0.62f, lado * 0.2f, lado * 0.12f);
		}
		x0 = H;
	}
	gs_blend_state_pop();
	if (f->txt_titulo) {
		gs_matrix_push();
		gs_matrix_translate3f(x0, m * 0.9f, 0);
		obs_source_video_render(f->txt_titulo);
		gs_matrix_pop();
	}
	if (f->txt_artista) {
		gs_matrix_push();
		gs_matrix_translate3f(x0, H * 0.5f, 0);
		obs_source_video_render(f->txt_artista);
		gs_matrix_pop();
	}
	/* barra de progreso (se calcula sola entre avisos) */
	if (f->p.hay && f->p.dur_ms > 0 && f->p.pos_ms >= 0) {
		double pos = (double)f->p.pos_ms;
		if (f->p.estado == SN_SONANDO)
			pos += (double)(sn_reloj_ns() - f->p.pos_t_ns) / 1e6;
		double frac = pos / (double)f->p.dur_ms;
		if (frac < 0)
			frac = 0;
		if (frac > 1)
			frac = 1;
		float bw = W - x0 - m;
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA);
		rect(0x40FFFFFF, a, x0, H - m * 1.1f, bw, m * 0.28f);
		rect(f->c_barra, a, x0, H - m * 1.1f, (float)(bw * frac), m * 0.28f);
		gs_blend_state_pop();
	}
}

static void enumerar(void *data, obs_source_enum_proc_t cb, void *param)
{
	struct fuente *f = data;
	if (f->txt_titulo)
		cb(f->src, f->txt_titulo, param);
	if (f->txt_artista)
		cb(f->src, f->txt_artista, param);
}

struct obs_source_info sn_fuente_info = {
	.id = "sonatron_fuente",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW,
	.get_name = nombre,
	.create = crear,
	.destroy = destruir,
	.update = update,
	.get_defaults = defaults,
	.get_properties = propiedades,
	.get_width = ancho,
	.get_height = alto,
	.video_tick = tick,
	.video_render = render,
	.enum_active_sources = enumerar,
	.icon_type = OBS_ICON_TYPE_TEXT,
};
