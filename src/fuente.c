/*
 * Sonatron by DarthPoti - fuente «Sonatron · Música sonando»
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Cada fuente tiene su hilo de dibujo: arma la tarjeta con Qt (7 diseños,
 * temas, letras y visualizador) en una imagen y el hilo grafico de OBS solo
 * la sube a la GPU. El visualizador escucha el audio de una fuente de OBS
 * (el audio del escritorio por defecto) y lo pasa por una FFT pequeña.
 * Nada de esto toca el disco ni la red.
 */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <media-io/audio-io.h>
#include <util/platform.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <pthread.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "plugin.h"
#include "qtbridge.h"

#define FFT_N 1024
#define AUDIO_DEFECTO "__escritorio__"

struct ajustes_fuente {
	int diseno, tema, letra, animacion, vis, vis_color, movimiento;
	float escala;
	uint32_t flags, c_fondo, c_acento, c_texto, vc1, vc2;
	bool ocultar, simular;
	char audio[256];
};

struct fuente {
	obs_source_t *src;
	pthread_mutex_t mtx; /* aj, listo, ancho/alto */
	struct ajustes_fuente aj;
	uint64_t aj_version;
	int ancho, alto;
	struct sn_raster_out listo; /* imagen lista para subir (de la DLL) */
	bool hay_listo, vacio;
	pthread_t hilo;
	bool hilo_ok;
	volatile bool salir;
	os_event_t *despertar;

	/* solo hilo grafico */
	gs_texture_t *tex;
	int tex_w, tex_h;
	bool tex_vacia;

	/* audio (hilo de audio de OBS -> hilo de dibujo) */
	pthread_mutex_t amtx;
	obs_weak_source_t *audio_src; /* solo hilo de dibujo */
	char audio_nombre[256];
	float muestras[FFT_N];
	int lleno;
	float bandas[SN_VIS_BANDAS]; /* ultimo analisis 0..100 */
	uint64_t audio_ns;           /* cuando llego audio con sonido */
	uint32_t frecuencia;
};

static const char *nombre(void *u)
{
	(void)u;
	return obs_module_text("Fuente.Nombre");
}

/* ------------------------------------------------------------------ */
/* FFT (radix 2) y bandas                                               */

static void fft(float *re, float *im, int n)
{
	for (int i = 1, j = 0; i < n; i++) {
		int bit = n >> 1;
		for (; j & bit; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if (i < j) {
			float t = re[i];
			re[i] = re[j];
			re[j] = t;
			t = im[i];
			im[i] = im[j];
			im[j] = t;
		}
	}
	for (int len = 2; len <= n; len <<= 1) {
		double ang = -2 * M_PI / len;
		float wr = (float)cos(ang), wi = (float)sin(ang);
		for (int i = 0; i < n; i += len) {
			float cr = 1, ci = 0;
			for (int k = 0; k < len / 2; k++) {
				float ur = re[i + k], ui = im[i + k];
				float vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
				float vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
				re[i + k] = ur + vr;
				im[i + k] = ui + vi;
				re[i + k + len / 2] = ur - vr;
				im[i + k + len / 2] = ui - vi;
				float nr = cr * wr - ci * wi;
				ci = cr * wi + ci * wr;
				cr = nr;
			}
		}
	}
}

/* 32 bandas logaritmicas de 40 Hz a 16 kHz, en 0..100 */
static void analizar(const float *x, uint32_t hz, float *out)
{
	static float ventana[FFT_N];
	static bool hecha = false;
	if (!hecha) {
		for (int i = 0; i < FFT_N; i++)
			ventana[i] = 0.5f - 0.5f * (float)cos(2 * M_PI * i / (FFT_N - 1));
		hecha = true;
	}
	float re[FFT_N], im[FFT_N];
	for (int i = 0; i < FFT_N; i++) {
		re[i] = x[i] * ventana[i];
		im[i] = 0;
	}
	fft(re, im, FFT_N);
	if (!hz)
		hz = 48000;
	const double fmin = 40, fmax = 16000;
	for (int b = 0; b < SN_VIS_BANDAS; b++) {
		double f0 = fmin * pow(fmax / fmin, (double)b / SN_VIS_BANDAS);
		double f1 = fmin * pow(fmax / fmin, (double)(b + 1) / SN_VIS_BANDAS);
		int k0 = (int)(f0 * FFT_N / hz), k1 = (int)(f1 * FFT_N / hz);
		if (k0 < 1)
			k0 = 1;
		if (k1 <= k0)
			k1 = k0 + 1;
		if (k1 > FFT_N / 2)
			k1 = FFT_N / 2;
		float m = 0;
		for (int k = k0; k < k1; k++) {
			float v = sqrtf(re[k] * re[k] + im[k] * im[k]);
			if (v > m)
				m = v;
		}
		/* seno a tope ~ N/4 con ventana Hann; +3 dB por octava para que
		 * los agudos no se queden planos */
		double db = 20 * log10(m * 4.0 / FFT_N + 1e-9) + 3.0 * log2(f0 / 200.0 > 0.25 ? f0 / 200.0 : 0.25);
		double v = (db + 62) / 56 * 100;
		out[b] = (float)(v < 0 ? 0 : v > 100 ? 100 : v);
	}
}

static void al_audio(void *param, obs_source_t *source, const struct audio_data *a, bool muted)
{
	(void)source;
	struct fuente *f = param;
	if (!a || !a->frames)
		return;
	struct obs_audio_info oai;
	uint32_t hz = obs_get_audio_info(&oai) ? oai.samples_per_sec : 48000;
	size_t canales = audio_output_get_channels(obs_get_audio());
	if (canales > 2)
		canales = 2;
	pthread_mutex_lock(&f->amtx);
	f->frecuencia = hz;
	for (uint32_t i = 0; i < a->frames; i++) {
		float s = 0;
		if (!muted) {
			for (size_t c = 0; c < canales; c++)
				if (a->data[c])
					s += ((const float *)a->data[c])[i];
			s /= (float)(canales ? canales : 1);
		}
		f->muestras[f->lleno++] = s;
		if (f->lleno == FFT_N) {
			float b[SN_VIS_BANDAS];
			analizar(f->muestras, hz, b);
			float maxb = 0;
			for (int k = 0; k < SN_VIS_BANDAS; k++)
				if (b[k] > maxb)
					maxb = b[k];
			memcpy(f->bandas, b, sizeof(b));
			if (maxb > 2)
				f->audio_ns = os_gettime_ns();
			/* solape de media ventana */
			memmove(f->muestras, f->muestras + FFT_N / 2, sizeof(float) * FFT_N / 2);
			f->lleno = FFT_N / 2;
		}
	}
	pthread_mutex_unlock(&f->amtx);
}

static void soltar_audio(struct fuente *f)
{
	if (!f->audio_src)
		return;
	obs_source_t *s = obs_weak_source_get_source(f->audio_src);
	if (s) {
		obs_source_remove_audio_capture_callback(s, al_audio, f);
		obs_source_release(s);
	}
	obs_weak_source_release(f->audio_src);
	f->audio_src = NULL;
	f->audio_nombre[0] = 0;
}

/* busca la fuente de audio elegida y se engancha (hilo de dibujo) */
static void revisar_audio(struct fuente *f, const char *elegida, bool quiere)
{
	obs_source_t *nueva = NULL;
	if (quiere) {
		if (!*elegida || !strcmp(elegida, AUDIO_DEFECTO)) {
			nueva = obs_get_output_source(1); /* Audio del escritorio */
			if (!nueva)
				nueva = obs_get_output_source(2);
		} else {
			nueva = obs_get_source_by_name(elegida);
		}
	}
	obs_source_t *vieja = f->audio_src ? obs_weak_source_get_source(f->audio_src) : NULL;
	if (nueva != vieja || (vieja == NULL && f->audio_src)) {
		soltar_audio(f);
		if (nueva) {
			obs_source_add_audio_capture_callback(nueva, al_audio, f);
			f->audio_src = obs_source_get_weak_source(nueva);
			snprintf(f->audio_nombre, sizeof(f->audio_nombre), "%s", obs_source_get_name(nueva));
			blog(LOG_INFO, "[Sonatron] visualizador escuchando «%s»", f->audio_nombre);
		}
	}
	obs_source_release(vieja);
	obs_source_release(nueva);
}

/* ------------------------------------------------------------------ */
/* hilo de dibujo                                                        */

static void tiempo(int64_t ms, char *out, size_t n)
{
	if (ms < 0) {
		out[0] = 0;
		return;
	}
	int64_t s = ms / 1000;
	if (s >= 3600)
		snprintf(out, n, "%d:%02d:%02d", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
	else
		snprintf(out, n, "%d:%02d", (int)(s / 60), (int)(s % 60));
}

static float acercar(float v, float objetivo, float paso)
{
	if (v < objetivo)
		return v + paso > objetivo ? objetivo : v + paso;
	return v - paso < objetivo ? objetivo : v - paso;
}

static void *dibujar(void *param)
{
	struct fuente *f = param;
	os_set_thread_name("sonatron: tarjeta");
	const struct sn_qt_fns *qt = sn_qt();
	sn_pista p;
	memset(&p, 0, sizeof(p));
	uint64_t pista_v = (uint64_t)-1, aj_v = (uint64_t)-1;
	uint8_t *portada = NULL;
	size_t portada_len = 0;
	uint32_t portada_hash = 0;
	float niveles[SN_VIS_BANDAS] = {0}, picos[SN_VIS_BANDAS] = {0};
	float aparicion = 0, giro = 0, fase = 0;
	uint64_t antes = os_gettime_ns(), ultimo_dibujo = 0, ultimo_audio_check = 0;
	struct ajustes_fuente aj;
	memset(&aj, 0, sizeof(aj));
	bool forzar = true;

	while (!f->salir) {
		uint64_t ahora = os_gettime_ns();
		float dt = (float)((ahora - antes) / 1e9);
		if (dt > 0.25f)
			dt = 0.25f;
		antes = ahora;

		pthread_mutex_lock(&f->mtx);
		if (f->aj_version != aj_v) {
			aj = f->aj;
			aj_v = f->aj_version;
			forzar = true;
			ultimo_audio_check = 0;
		}
		pthread_mutex_unlock(&f->mtx);

		uint64_t v;
		sn_plugin_pista(&p, &v);
		if (v != pista_v) {
			pista_v = v;
			forzar = true;
		}
		uint8_t *nd = NULL;
		size_t nl = 0;
		if (sn_plugin_portada_datos(&portada_hash, &nd, &nl)) {
			bfree(portada);
			portada = nd;
			portada_len = nl;
			forzar = true;
		}

		/* el visualizador solo escucha si se ve */
		bool quiere_audio = aj.vis != SN_V_NADA;
		if (ahora - ultimo_audio_check > 2000000000ULL) {
			revisar_audio(f, aj.audio, quiere_audio);
			ultimo_audio_check = ahora;
		}

		bool sonando = p.hay && p.estado == SN_SONANDO;
		bool mostrar = p.hay || !aj.ocultar;
		float objetivo = mostrar ? 1.f : 0.f;
		float antes_ap = aparicion;
		aparicion = aj.animacion == 2 ? objetivo : acercar(aparicion, objetivo, dt / 0.45f);
		bool animando = antes_ap != aparicion;

		/* niveles: subida rapida, caida lenta, picos que caen */
		bool vis_activo = aj.vis != SN_V_NADA && aparicion > 0;
		bool moviendo = false;
		if (vis_activo) {
			float bandas[SN_VIS_BANDAS];
			uint64_t audio_ns;
			pthread_mutex_lock(&f->amtx);
			memcpy(bandas, f->bandas, sizeof(bandas));
			audio_ns = f->audio_ns;
			pthread_mutex_unlock(&f->amtx);
			bool oye = audio_ns && ahora - audio_ns < 400000000ULL;
			if (!oye) {
				if (sonando && aj.simular) {
					/* OBS no oye la musica: movimiento simulado */
					fase += dt;
					for (int b = 0; b < SN_VIS_BANDAS; b++) {
						float base = 62 - b * 1.1f;
						float o = sinf(fase * (2.1f + b * 0.17f) + b * 0.9f) * 0.5f +
							  sinf(fase * (5.3f + b * 0.07f) + b * 2.3f) * 0.35f;
						bandas[b] = base + o * 30;
						if (bandas[b] < 4)
							bandas[b] = 4;
					}
				} else {
					memset(bandas, 0, sizeof(bandas));
				}
			}
			static const float sube[3] = {6, 14, 30}, baja[3] = {1.6f, 3.2f, 5.5f};
			int m = aj.movimiento < 0 ? 0 : aj.movimiento > 2 ? 2 : aj.movimiento;
			float k_sube = 1 - expf(-sube[m] * dt), k_baja = 1 - expf(-baja[m] * dt);
			for (int b = 0; b < SN_VIS_BANDAS; b++) {
				float o = bandas[b];
				float n0 = niveles[b];
				niveles[b] += (o - niveles[b]) * (o > niveles[b] ? k_sube : k_baja);
				if (niveles[b] > picos[b])
					picos[b] = niveles[b];
				else
					picos[b] = acercar(picos[b], niveles[b], 38 * dt);
				if (fabsf(niveles[b] - n0) > 0.05f || picos[b] > niveles[b] + 0.05f)
					moviendo = true;
			}
		}

		bool gira = aj.diseno == SN_D_VINILO && sonando;
		if (gira)
			giro = fmodf(giro + 200 * dt, 360); /* 33 rpm */

		/* posicion */
		float prog = -1;
		char t_ahora[16] = "", t_total[16] = "";
		if (p.hay && p.dur_ms > 0 && p.pos_ms >= 0) {
			int64_t pos = p.pos_ms;
			if (p.estado == SN_SONANDO && p.pos_t_ns)
				pos += (int64_t)((sn_reloj_ns() - p.pos_t_ns) / 1000000);
			if (pos > p.dur_ms)
				pos = p.dur_ms;
			prog = (float)pos / (float)p.dur_ms;
			tiempo(pos, t_ahora, sizeof(t_ahora));
			tiempo(p.dur_ms, t_total, sizeof(t_total));
		}

		/* cuantas veces por segundo hace falta dibujar */
		bool rapido = animando || moviendo || gira;
		uint64_t cada = rapido ? 33000000ULL : (sonando && prog >= 0 ? 500000000ULL : 0);
		bool toca = forzar || (cada && ahora - ultimo_dibujo >= cada);

		if (toca && qt->tarjeta && qt->liberar) {
			forzar = false;
			ultimo_dibujo = ahora;
			struct sn_raster_out out = {0};
			bool vacio = aparicion <= 0;
			if (!vacio) {
				struct sn_raster_in in;
				memset(&in, 0, sizeof(in));
				in.diseno = aj.diseno;
				in.tema = aj.tema;
				in.letra = aj.letra;
				in.escala = aj.escala;
				in.flags = aj.flags | (p.estado == SN_PAUSA ? SN_R_PAUSA : 0) |
					   (aj.movimiento == 2 ? SN_R_BRILLO : 0);
				in.c_fondo = aj.c_fondo;
				in.c_acento = aj.c_acento;
				in.c_texto = aj.c_texto;
				in.titulo = p.hay ? p.titulo : obs_module_text("Fuente.NadaSuena");
				in.artista = p.hay ? p.artista : "Sonatron";
				in.album = p.hay ? p.album : "";
				in.app = p.hay ? p.app : "";
				in.t_ahora = t_ahora;
				in.t_total = t_total;
				in.progreso = prog;
				in.portada = p.hay ? portada : NULL;
				in.portada_len = p.hay ? portada_len : 0;
				in.portada_hash = p.hay ? portada_hash : 0;
				in.giro = giro;
				in.aparicion = aparicion;
				in.animacion = aj.animacion;
				in.vis = aj.vis;
				in.vis_color = aj.vis_color;
				in.vc1 = aj.vc1;
				in.vc2 = aj.vc2;
				in.niveles = niveles;
				in.picos = picos;
				in.rot_sonando = obs_module_text("Rotulo.SonandoEn");
				in.rot_ahora = obs_module_text("Rotulo.AhoraSuena");
				if (!qt->tarjeta(SN_RASTER_ABI, &in, &out))
					memset(&out, 0, sizeof(out));
			}
			pthread_mutex_lock(&f->mtx);
			if (f->hay_listo)
				qt->liberar(&f->listo);
			f->listo = out;
			f->hay_listo = true;
			f->vacio = vacio || !out.rgba;
			pthread_mutex_unlock(&f->mtx);
		}

		/* espera: 33 ms si hay movimiento, si no hasta 100 ms o un aviso */
		os_event_timedwait(f->despertar, rapido ? 15 : 100);
	}
	soltar_audio(f);
	bfree(portada);
	return NULL;
}

/* ------------------------------------------------------------------ */
/* ajustes                                                               */

static uint32_t rgb(obs_data_t *s, const char *k)
{
	uint32_t c = (uint32_t)obs_data_get_int(s, k); /* 0xAABBGGRR */
	return ((c & 0xff) << 16) | (c & 0xff00) | ((c >> 16) & 0xff);
}

static void actualizar(void *data, obs_data_t *s)
{
	struct fuente *f = data;
	struct ajustes_fuente a;
	memset(&a, 0, sizeof(a));
	a.diseno = (int)obs_data_get_int(s, "diseno");
	a.tema = (int)obs_data_get_int(s, "tema");
	a.letra = (int)obs_data_get_int(s, "letra");
	a.animacion = (int)obs_data_get_int(s, "animacion");
	a.escala = (float)obs_data_get_int(s, "tamano") / 100.f;
	if (a.escala < 0.3f)
		a.escala = 0.3f;
	if (a.escala > 4.f)
		a.escala = 4.f;
	a.flags = (obs_data_get_bool(s, "portada") ? SN_R_PORTADA : 0) | (obs_data_get_bool(s, "barra") ? SN_R_BARRA : 0) |
		  (obs_data_get_bool(s, "mostrar_app") ? SN_R_APP : 0) | (obs_data_get_bool(s, "album") ? SN_R_ALBUM : 0);
	a.c_fondo = rgb(s, "c_fondo");
	a.c_acento = rgb(s, "c_acento");
	a.c_texto = rgb(s, "c_texto");
	a.vis = (int)obs_data_get_int(s, "vis");
	a.vis_color = (int)obs_data_get_int(s, "vis_color");
	a.vc1 = rgb(s, "vc1");
	a.vc2 = rgb(s, "vc2");
	a.movimiento = (int)obs_data_get_int(s, "movimiento");
	a.ocultar = obs_data_get_bool(s, "ocultar");
	a.simular = obs_data_get_bool(s, "simular");
	snprintf(a.audio, sizeof(a.audio), "%s", obs_data_get_string(s, "audio"));
	if (a.diseno < 0 || a.diseno >= SN_D_N)
		a.diseno = SN_D_TARJETA;

	int w = 0, h = 0;
	const struct sn_qt_fns *qt = sn_qt();
	if (qt->medida)
		qt->medida(SN_RASTER_ABI, a.diseno, a.escala, &w, &h);
	pthread_mutex_lock(&f->mtx);
	f->aj = a;
	f->aj_version++;
	f->ancho = w;
	f->alto = h;
	pthread_mutex_unlock(&f->mtx);
	os_event_signal(f->despertar);
}

static void defectos(obs_data_t *s)
{
	obs_data_set_default_int(s, "diseno", SN_D_TARJETA);
	obs_data_set_default_int(s, "tema", SN_T_MARCA);
	obs_data_set_default_int(s, "letra", SN_L_OSWALD);
	obs_data_set_default_int(s, "tamano", 100);
	obs_data_set_default_int(s, "animacion", 0);
	obs_data_set_default_bool(s, "portada", true);
	obs_data_set_default_bool(s, "barra", true);
	obs_data_set_default_bool(s, "mostrar_app", true);
	obs_data_set_default_bool(s, "album", false);
	obs_data_set_default_bool(s, "ocultar", true);
	/* 0xAABBGGRR */
	obs_data_set_default_int(s, "c_fondo", 0xff1d1611);
	obs_data_set_default_int(s, "c_acento", 0xffd68f3e);
	obs_data_set_default_int(s, "c_texto", 0xfff0ebe6);
	obs_data_set_default_int(s, "vis", SN_V_BARRAS);
	obs_data_set_default_int(s, "vis_color", SN_VC_TARJETA);
	obs_data_set_default_int(s, "vc1", 0xffd68f3e);
	obs_data_set_default_int(s, "vc2", 0xff4b3cd6);
	obs_data_set_default_int(s, "movimiento", 1);
	obs_data_set_default_string(s, "audio", AUDIO_DEFECTO);
	obs_data_set_default_bool(s, "simular", true);
}

static bool al_cambiar_tema(obs_properties_t *props, obs_property_t *p, obs_data_t *s)
{
	(void)p;
	bool propio = obs_data_get_int(s, "tema") == SN_T_PROPIO;
	obs_property_set_visible(obs_properties_get(props, "c_fondo"), propio);
	obs_property_set_visible(obs_properties_get(props, "c_acento"), propio);
	obs_property_set_visible(obs_properties_get(props, "c_texto"), propio);
	return true;
}

static bool al_cambiar_vis(obs_properties_t *props, obs_property_t *p, obs_data_t *s)
{
	(void)p;
	bool hay = obs_data_get_int(s, "vis") != SN_V_NADA;
	bool propio = obs_data_get_int(s, "vis_color") == SN_VC_PROPIO;
	obs_property_set_visible(obs_properties_get(props, "vis_color"), hay);
	obs_property_set_visible(obs_properties_get(props, "vc1"), hay && propio);
	obs_property_set_visible(obs_properties_get(props, "vc2"), hay && propio);
	obs_property_set_visible(obs_properties_get(props, "movimiento"), hay);
	obs_property_set_visible(obs_properties_get(props, "audio"), hay);
	obs_property_set_visible(obs_properties_get(props, "simular"), hay);
	return true;
}

struct lista_audio {
	obs_property_t *p;
	const char *actual;
	bool visto;
};

static bool enum_audio(void *data, obs_source_t *s)
{
	struct lista_audio *l = data;
	uint32_t fl = obs_source_get_output_flags(s);
	const char *n = obs_source_get_name(s);
	if ((fl & OBS_SOURCE_AUDIO) && n && *n) {
		obs_property_list_add_string(l->p, n, n);
		if (l->actual && !strcmp(l->actual, n))
			l->visto = true;
	}
	return true;
}

static bool boton_guia(obs_properties_t *props, obs_property_t *p, void *data)
{
	(void)props;
	(void)p;
	(void)data;
	sn_guia_abrir(true);
	return false;
}

static obs_properties_t *propiedades(void *data)
{
	struct fuente *f = data;
	obs_properties_t *pr = obs_properties_create();
	obs_property_t *p;

	p = obs_properties_add_text(pr, "info", obs_module_text("Fuente.Ayuda"), OBS_TEXT_INFO);
	obs_property_text_set_info_word_wrap(p, true);

	/* Diseño */
	obs_properties_t *g = obs_properties_create();
	p = obs_properties_add_list(g, "diseno", obs_module_text("Diseno"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	static const char *disenos[SN_D_N] = {"Diseno.Barra", "Diseno.Tarjeta", "Diseno.Vinilo", "Diseno.Mini",
					      "Diseno.Vertical", "Diseno.Holo", "Diseno.Texto"};
	/* en el orden de la vista previa */
	static const int orden[SN_D_N] = {SN_D_TARJETA, SN_D_BARRA, SN_D_VINILO, SN_D_MINI, SN_D_VERTICAL, SN_D_HOLO, SN_D_TEXTO};
	for (int i = 0; i < SN_D_N; i++)
		obs_property_list_add_int(p, obs_module_text(disenos[orden[i]]), orden[i]);
	p = obs_properties_add_int_slider(g, "tamano", obs_module_text("Tamano"), 40, 300, 5);
	obs_property_int_set_suffix(p, " %");
	p = obs_properties_add_list(g, "letra", obs_module_text("Letra"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Letra.Oswald"), SN_L_OSWALD);
	obs_property_list_add_int(p, obs_module_text("Letra.Inter"), SN_L_INTER);
	obs_property_list_add_int(p, obs_module_text("Letra.Rajdhani"), SN_L_RAJDHANI);
	obs_property_list_add_int(p, obs_module_text("Letra.Audiowide"), SN_L_AUDIOWIDE);
	p = obs_properties_add_list(g, "animacion", obs_module_text("Animacion"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Animacion.Deslizar"), 0);
	obs_property_list_add_int(p, obs_module_text("Animacion.Fundido"), 1);
	obs_property_list_add_int(p, obs_module_text("Animacion.Nada"), 2);
	obs_properties_add_group(pr, "g_diseno", obs_module_text("Grupo.Diseno"), OBS_GROUP_NORMAL, g);

	/* Colores */
	g = obs_properties_create();
	p = obs_properties_add_list(g, "tema", obs_module_text("Tema"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Tema.Marca"), SN_T_MARCA);
	obs_property_list_add_int(p, obs_module_text("Tema.Caratula"), SN_T_CARATULA);
	obs_property_list_add_int(p, obs_module_text("Tema.Rojo"), SN_T_ROJO);
	obs_property_list_add_int(p, obs_module_text("Tema.Claro"), SN_T_CLARO);
	obs_property_list_add_int(p, obs_module_text("Tema.Cristal"), SN_T_CRISTAL);
	obs_property_list_add_int(p, obs_module_text("Tema.Propio"), SN_T_PROPIO);
	obs_property_set_modified_callback(p, al_cambiar_tema);
	obs_properties_add_color(g, "c_fondo", obs_module_text("Color.Fondo"));
	obs_properties_add_color(g, "c_acento", obs_module_text("Color.Acento"));
	obs_properties_add_color(g, "c_texto", obs_module_text("Color.Texto"));
	obs_properties_add_group(pr, "g_colores", obs_module_text("Grupo.Colores"), OBS_GROUP_NORMAL, g);

	/* Visualizador */
	g = obs_properties_create();
	p = obs_properties_add_list(g, "vis", obs_module_text("Vis.Forma"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Vis.Barras"), SN_V_BARRAS);
	obs_property_list_add_int(p, obs_module_text("Vis.Espejo"), SN_V_ESPEJO);
	obs_property_list_add_int(p, obs_module_text("Vis.Puntos"), SN_V_PUNTOS);
	obs_property_list_add_int(p, obs_module_text("Vis.Onda"), SN_V_ONDA);
	obs_property_list_add_int(p, obs_module_text("Vis.Nada"), SN_V_NADA);
	obs_property_set_modified_callback(p, al_cambiar_vis);
	p = obs_properties_add_list(g, "vis_color", obs_module_text("Vis.Color"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("VisColor.Tarjeta"), SN_VC_TARJETA);
	obs_property_list_add_int(p, obs_module_text("VisColor.AzulRojo"), SN_VC_AZULROJO);
	obs_property_list_add_int(p, obs_module_text("VisColor.Arcoiris"), SN_VC_ARCOIRIS);
	obs_property_list_add_int(p, obs_module_text("VisColor.Caratula"), SN_VC_CARATULA);
	obs_property_list_add_int(p, obs_module_text("VisColor.Blanco"), SN_VC_BLANCO);
	obs_property_list_add_int(p, obs_module_text("VisColor.Propio"), SN_VC_PROPIO);
	obs_property_set_modified_callback(p, al_cambiar_vis);
	obs_properties_add_color(g, "vc1", obs_module_text("Vis.Color1"));
	obs_properties_add_color(g, "vc2", obs_module_text("Vis.Color2"));
	p = obs_properties_add_list(g, "movimiento", obs_module_text("Vis.Movimiento"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Mov.Suave"), 0);
	obs_property_list_add_int(p, obs_module_text("Mov.Normal"), 1);
	obs_property_list_add_int(p, obs_module_text("Mov.Intenso"), 2);
	p = obs_properties_add_list(g, "audio", obs_module_text("Vis.Audio"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, obs_module_text("Vis.AudioEscritorio"), AUDIO_DEFECTO);
	{
		obs_data_t *s = f ? obs_source_get_settings(f->src) : NULL;
		struct lista_audio l = {p, s ? obs_data_get_string(s, "audio") : NULL, false};
		obs_enum_sources(enum_audio, &l);
		if (l.actual && *l.actual && strcmp(l.actual, AUDIO_DEFECTO) && !l.visto)
			obs_property_list_add_string(p, l.actual, l.actual);
		obs_data_release(s);
	}
	obs_property_set_long_description(p, obs_module_text("Vis.AudioAyuda"));
	p = obs_properties_add_bool(g, "simular", obs_module_text("Vis.Simular"));
	obs_property_set_long_description(p, obs_module_text("Vis.SimularAyuda"));
	obs_properties_add_group(pr, "g_vis", obs_module_text("Grupo.Vis"), OBS_GROUP_NORMAL, g);

	/* Qué se ve */
	g = obs_properties_create();
	obs_properties_add_bool(g, "portada", obs_module_text("Ver.Portada"));
	obs_properties_add_bool(g, "barra", obs_module_text("Ver.Barra"));
	obs_properties_add_bool(g, "mostrar_app", obs_module_text("Ver.App"));
	obs_properties_add_bool(g, "album", obs_module_text("Ver.Album"));
	obs_properties_add_bool(g, "ocultar", obs_module_text("Ver.Ocultar"));
	obs_properties_add_group(pr, "g_ver", obs_module_text("Grupo.Ver"), OBS_GROUP_NORMAL, g);

	obs_properties_add_button(pr, "guia", obs_module_text("Boton.Guia"), boton_guia);
	return pr;
}

/* ------------------------------------------------------------------ */
/* ciclo de vida y dibujo en OBS                                         */

static void *crear(obs_data_t *s, obs_source_t *src)
{
	struct fuente *f = bzalloc(sizeof(*f));
	f->src = src;
	pthread_mutex_init(&f->mtx, NULL);
	pthread_mutex_init(&f->amtx, NULL);
	os_event_init(&f->despertar, OS_EVENT_TYPE_AUTO);
	actualizar(f, s);
	f->hilo_ok = pthread_create(&f->hilo, NULL, dibujar, f) == 0;
	return f;
}

static void destruir(void *data)
{
	struct fuente *f = data;
	f->salir = true;
	os_event_signal(f->despertar);
	if (f->hilo_ok)
		pthread_join(f->hilo, NULL); /* el hilo no espera a nadie: sale en <100 ms */
	const struct sn_qt_fns *qt = sn_qt();
	if (f->hay_listo && qt->liberar)
		qt->liberar(&f->listo);
	if (f->tex) {
		obs_enter_graphics();
		gs_texture_destroy(f->tex);
		obs_leave_graphics();
	}
	os_event_destroy(f->despertar);
	pthread_mutex_destroy(&f->amtx);
	pthread_mutex_destroy(&f->mtx);
	bfree(f);
}

static uint32_t ancho(void *data)
{
	struct fuente *f = data;
	return (uint32_t)(f->ancho > 0 ? f->ancho : 0);
}

static uint32_t alto(void *data)
{
	struct fuente *f = data;
	return (uint32_t)(f->alto > 0 ? f->alto : 0);
}

static void render(void *data, gs_effect_t *effect)
{
	(void)effect;
	struct fuente *f = data;
	struct sn_raster_out out = {0};
	bool hay = false, vacio = false;
	pthread_mutex_lock(&f->mtx);
	if (f->hay_listo) {
		out = f->listo;
		vacio = f->vacio;
		f->hay_listo = false;
		memset(&f->listo, 0, sizeof(f->listo));
		hay = true;
	}
	pthread_mutex_unlock(&f->mtx);

	if (hay) {
		if (vacio || !out.rgba) {
			f->tex_vacia = true;
		} else {
			f->tex_vacia = false;
			if (!f->tex || f->tex_w != out.ancho || f->tex_h != out.alto) {
				if (f->tex)
					gs_texture_destroy(f->tex);
				f->tex = gs_texture_create((uint32_t)out.ancho, (uint32_t)out.alto, GS_RGBA, 1, NULL,
							   GS_DYNAMIC);
				f->tex_w = out.ancho;
				f->tex_h = out.alto;
			}
			if (f->tex)
				gs_texture_set_image(f->tex, out.rgba, (uint32_t)out.paso, false);
		}
		sn_qt()->liberar(&out);
	}
	if (!f->tex || f->tex_vacia)
		return;

	gs_effect_t *eff = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_eparam_t *img = gs_effect_get_param_by_name(eff, "image");
	const bool previous = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(false);
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA); /* premultiplicado */
	gs_effect_set_texture(img, f->tex);
	while (gs_effect_loop(eff, "Draw"))
		gs_draw_sprite(f->tex, 0, (uint32_t)f->tex_w, (uint32_t)f->tex_h);
	gs_blend_state_pop();
	gs_enable_framebuffer_srgb(previous);
}

struct obs_source_info sn_fuente_info = {
	.id = "sonatron_fuente",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW,
	.get_name = nombre,
	.create = crear,
	.destroy = destruir,
	.update = actualizar,
	.get_defaults = defectos,
	.get_properties = propiedades,
	.get_width = ancho,
	.get_height = alto,
	.video_render = render,
	.icon_type = OBS_ICON_TYPE_TEXT,
};
