/*
 * Sonatron by DarthPoti - iTunes para Windows (interfaz COM de iTunes)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * iTunes para Windows no avisa a los controles multimedia de Windows (SMTC)
 * y el titulo de su ventana siempre es «iTunes», asi que se le pregunta por
 * su interfaz COM («iTunes.Application») cada 1,5 s, SOLO si su ventana
 * esta abierta (asi nunca se abre iTunes por culpa de Sonatron).
 *
 * El objeto se pide y se suelta en cada vuelta: si Sonatron se quedara con
 * el, iTunes avisaria al cerrarlo de que «hay programas usando su interfaz».
 * Todas las llamadas COM se hacen en el hilo propio; los botones se encolan.
 * La app nueva «Apple Music» para Windows SI usa SMTC (lector-smtc.c).
 */
#include "../lector.h"
#include "../nucleo.h"
#include <windows.h>
#include <ole2.h>
#include <oleauto.h>
#include <tlhelp32.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ID_ITUNES SN_ID_ITUNES "iTunes"

static pthread_t hilo;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static bool vivo = false, parar = false, acabado = false;
static bool visto = false; /* hay sesion de iTunes en el nucleo */

static struct {
	int orden;
	int64_t arg;
} cola[8];
static int ncola = 0;

/* ------------------------------------------------------------------ */
/* ayudas IDispatch (enlace tardio: no hace falta la typelib de iTunes) */

static HRESULT llamar(IDispatch *d, const wchar_t *nombre, WORD flags, VARIANT *args, UINT nargs, VARIANT *res)
{
	if (!d)
		return E_POINTER;
	DISPID id;
	LPOLESTR n = (LPOLESTR)nombre;
	HRESULT hr = d->lpVtbl->GetIDsOfNames(d, &IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id);
	if (FAILED(hr))
		return hr;
	DISPPARAMS dp = {args, NULL, nargs, 0};
	DISPID put = DISPID_PROPERTYPUT;
	if (flags == DISPATCH_PROPERTYPUT) {
		dp.rgdispidNamedArgs = &put;
		dp.cNamedArgs = 1;
	}
	if (res)
		VariantInit(res);
	return d->lpVtbl->Invoke(d, id, &IID_NULL, LOCALE_USER_DEFAULT, flags, &dp, res, NULL, NULL);
}

static bool leer(IDispatch *d, const wchar_t *nombre, VARIANT *v)
{
	return SUCCEEDED(llamar(d, nombre, DISPATCH_PROPERTYGET | DISPATCH_METHOD, NULL, 0, v));
}

static long long leer_num(IDispatch *d, const wchar_t *nombre, long long def)
{
	VARIANT v;
	if (!leer(d, nombre, &v))
		return def;
	VARIANT c;
	VariantInit(&c);
	long long r = def;
	if (SUCCEEDED(VariantChangeType(&c, &v, 0, VT_R8)))
		r = (long long)c.dblVal;
	VariantClear(&c);
	VariantClear(&v);
	return r;
}

static void leer_txt(IDispatch *d, const wchar_t *nombre, char *out, size_t n)
{
	*out = 0;
	VARIANT v;
	if (!leer(d, nombre, &v))
		return;
	VARIANT c;
	VariantInit(&c);
	if (SUCCEEDED(VariantChangeType(&c, &v, 0, VT_BSTR)) && c.bstrVal) {
		int k = WideCharToMultiByte(CP_UTF8, 0, c.bstrVal, -1, out, (int)n, NULL, NULL);
		if (k <= 0)
			*out = 0;
	}
	VariantClear(&c);
	VariantClear(&v);
}

static IDispatch *leer_obj(IDispatch *d, const wchar_t *nombre, VARIANT *args, UINT nargs)
{
	VARIANT v;
	if (FAILED(llamar(d, nombre, DISPATCH_PROPERTYGET | DISPATCH_METHOD, args, nargs, &v)))
		return NULL;
	IDispatch *r = NULL;
	if (v.vt == VT_DISPATCH && v.pdispVal) {
		r = v.pdispVal;
		r->lpVtbl->AddRef(r);
	}
	VariantClear(&v);
	return r;
}

/* ------------------------------------------------------------------ */

/* iTunes solo se toca si su ventana lleva un rato abierta. Al cerrarlo, la
 * ventana desaparece antes que el proceso y su servidor COM: si en ese
 * momento se pidiera el objeto con CoCreateInstance, Windows volveria a
 * abrir iTunes. Por eso: (1) si iTunes esta en la tabla de objetos activos
 * se usa eso, sin arrancar nada; (2) COM solo con una ventana visible de
 * iTunes.exe abierta desde hace 4 s, mirada otra vez justo antes de
 * CoCreateInstance; (3) tras cerrarse la ventana o fallar la conexion, nada
 * de COM durante 20 s. */
static bool ventana_vista = false;
static uint64_t ventana_desde = 0, bloqueo_hasta = 0;
static int diag_ant = -1;
static bool clase_vista = false; /* hay ventana de clase «iTunes» (aunque oculta) */

/* registro solo al cambiar de estado (para leer el log de OBS sin ruido):
 * 0 sin ventana, 1 conectado por la tabla, 2 conectado abriendo el objeto,
 * 3 fallo al conectar, 4 sin cancion, 5 leyendo cancion, 6 solo ocultas */
static void diag(int e, HRESULT hr)
{
	if (e == diag_ant)
		return;
	/* ya conectado y leyendo: la conexion de cada vuelta no se repite */
	if ((e == 1 || e == 2) && (diag_ant == 4 || diag_ant == 5 || diag_ant == 1 || diag_ant == 2))
		return;
	diag_ant = e;
	static const char *txt[] = {"no hay ventana de iTunes visible", "conectado (objeto activo)",
				    "conectado", "no se pudo conectar", "iTunes no tiene cancion",
				    "leyendo la cancion", "hay ventana de iTunes pero ninguna visible"};
	if (e == 3)
		sn_log(SN_LOG_INFO, "iTunes: %s (0x%08lx); reintento en 20 s", txt[e], (unsigned long)hr);
	else
		sn_log(SN_LOG_INFO, "iTunes: %s", txt[e]);
}

/* ¿hay alguna ventana visible de iTunes.exe? (la principal, el MiniPlayer...)
 * Ojo: FindWindow(«iTunes») puede dar una ventana oculta auxiliar. */
struct busca_itunes {
	DWORD pid_ok, pid_no; /* cache simple de la ultima consulta */
	bool hay;
};

static bool es_itunes(DWORD pid)
{
	HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!h)
		return false;
	wchar_t ruta[MAX_PATH];
	DWORD n = MAX_PATH;
	bool si = false;
	if (QueryFullProcessImageNameW(h, 0, ruta, &n)) {
		const wchar_t *b = wcsrchr(ruta, L'\\');
		si = _wcsicmp(b ? b + 1 : ruta, L"iTunes.exe") == 0;
	}
	CloseHandle(h);
	return si;
}

static BOOL CALLBACK mirar_ventana(HWND w, LPARAM lp)
{
	struct busca_itunes *b = (struct busca_itunes *)lp;
	if (!IsWindowVisible(w))
		return TRUE;
	DWORD pid = 0;
	GetWindowThreadProcessId(w, &pid);
	if (!pid || pid == b->pid_no)
		return TRUE;
	if (pid == b->pid_ok || es_itunes(pid)) {
		b->hay = true;
		return FALSE;
	}
	b->pid_no = pid;
	return TRUE;
}

static bool itunes_visible(void)
{
	const char *e = getenv("SN_ITUNES_SIN_VENTANA"); /* solo pruebas */
	if (e && *e == '1')
		return true;
	/* atajo barato: sin ninguna ventana de clase «iTunes» no hay iTunes */
	clase_vista = FindWindowW(L"iTunes", NULL) != NULL;
	if (!clase_vista)
		return false;
	struct busca_itunes b = {0, 0, false};
	EnumWindows(mirar_ventana, (LPARAM)&b);
	return b.hay;
}

static bool itunes_listo(void)
{
	const char *e = getenv("SN_ITUNES_SIN_VENTANA"); /* solo pruebas: sin esperas */
	if (e && *e == '1')
		return true;
	uint64_t ahora = sn_reloj_ns();
	if (!itunes_visible()) {
		diag(clase_vista ? 6 : 0, S_OK);
		if (ventana_vista)
			bloqueo_hasta = ahora + 20000000000ULL;
		ventana_vista = false;
		return false;
	}
	if (!ventana_vista) {
		ventana_vista = true;
		ventana_desde = ahora;
	}
	return ahora >= bloqueo_hasta && ahora - ventana_desde >= 4000000000ULL;
}

static IDispatch *conectar(void)
{
	if (!itunes_listo())
		return NULL;
	CLSID clsid;
	if (FAILED(CLSIDFromProgID(L"iTunes.Application", &clsid)))
		return NULL;
	IDispatch *d = NULL;
	IUnknown *u = NULL;
	/* si ya esta en la tabla de objetos activos, sin arrancar nada.
	 * Ojo: iTunes entra y sale de esa tabla segun tenga clientes, asi que
	 * no estar en ella NO significa que se este cerrando (eso lo dice la
	 * ventana, que se oculta antes de que el proceso termine). */
	if (SUCCEEDED(GetActiveObject(&clsid, NULL, &u)) && u) {
		u->lpVtbl->QueryInterface(u, &IID_IDispatch, (void **)&d);
		u->lpVtbl->Release(u);
		if (d) {
			diag(1, S_OK);
			return d;
		}
	}
	if (!itunes_visible()) /* justo ahora se ha ocultado */
		return NULL;
	HRESULT hr = CoCreateInstance(&clsid, NULL, CLSCTX_LOCAL_SERVER | CLSCTX_INPROC_SERVER, &IID_IDispatch,
				      (void **)&d);
	if (FAILED(hr)) {
		diag(3, hr);
		bloqueo_hasta = sn_reloj_ns() + 20000000000ULL;
		return NULL;
	}
	diag(2, S_OK);
	return d;
}

/* guarda la portada de la cancion en un temporal y la lee */
static uint8_t *portada_de(IDispatch *pista, size_t *len, char *mime, size_t nm)
{
	*len = 0;
	IDispatch *col = leer_obj(pista, L"Artwork", NULL, 0);
	if (!col)
		return NULL;
	uint8_t *datos = NULL;
	if (leer_num(col, L"Count", 0) > 0) {
		VARIANT uno;
		VariantInit(&uno);
		uno.vt = VT_I4;
		uno.lVal = 1;
		IDispatch *art = leer_obj(col, L"Item", &uno, 1);
		if (art) {
			long long fmt = leer_num(art, L"Format", 1); /* 1 JPEG, 2 PNG, 3 BMP */
			const wchar_t *ext = fmt == 2 ? L"png" : fmt == 3 ? L"bmp" : L"jpg";
			sn_copiar(mime, nm, fmt == 2 ? "image/png" : fmt == 3 ? "image/bmp" : "image/jpeg");
			wchar_t ruta[MAX_PATH + 64];
			DWORD k = GetTempPathW(MAX_PATH, ruta);
			if (k && k < MAX_PATH) {
				_snwprintf(ruta + k, 63, L"sonatron-itunes-%lu.%ls", GetCurrentProcessId(), ext);
				ruta[MAX_PATH + 63] = 0;
				VARIANT arg;
				VariantInit(&arg);
				arg.vt = VT_BSTR;
				arg.bstrVal = SysAllocString(ruta);
				VARIANT r;
				if (SUCCEEDED(llamar(art, L"SaveArtworkToFile", DISPATCH_METHOD, &arg, 1, &r))) {
					VariantClear(&r);
					HANDLE f = CreateFileW(ruta, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0,
							       NULL);
					if (f != INVALID_HANDLE_VALUE) {
						LARGE_INTEGER t;
						if (GetFileSizeEx(f, &t) && t.QuadPart > 0 && t.QuadPart < 8 * 1024 * 1024) {
							datos = malloc((size_t)t.QuadPart);
							DWORD leidos = 0;
							if (datos && ReadFile(f, datos, (DWORD)t.QuadPart, &leidos, NULL) &&
							    leidos == (DWORD)t.QuadPart) {
								*len = leidos;
							} else {
								free(datos);
								datos = NULL;
							}
						}
						CloseHandle(f);
					}
					DeleteFileW(ruta);
				}
				VariantClear(&arg);
			}
			art->lpVtbl->Release(art);
		}
	}
	col->lpVtbl->Release(col);
	return datos;
}

static void hacer_orden(IDispatch *app, int orden, int64_t arg)
{
	VARIANT r, a;
	VariantInit(&a);
	switch (orden) {
	case SN_ORDEN_PAUSA:
		llamar(app, L"PlayPause", DISPATCH_METHOD, NULL, 0, &r);
		break;
	case SN_ORDEN_PLAY:
		llamar(app, L"Play", DISPATCH_METHOD, NULL, 0, &r);
		break;
	case SN_ORDEN_PARAR_MUSICA:
		llamar(app, L"Pause", DISPATCH_METHOD, NULL, 0, &r);
		break;
	case SN_ORDEN_SIGUIENTE:
		llamar(app, L"NextTrack", DISPATCH_METHOD, NULL, 0, &r);
		break;
	case SN_ORDEN_ANTERIOR:
		/* como el boton de iTunes: al principio si va avanzada, si no la anterior */
		llamar(app, L"BackTrack", DISPATCH_METHOD, NULL, 0, &r);
		break;
	case SN_ORDEN_IR:
		a.vt = VT_I4;
		a.lVal = (LONG)(arg / 1000);
		llamar(app, L"PlayerPosition", DISPATCH_PROPERTYPUT, &a, 1, NULL);
		VariantInit(&r);
		break;
	default:
		VariantInit(&r);
		break;
	}
	VariantClear(&r);
}

static void quitar(void)
{
	if (visto) {
		sn_nucleo_quitar(ID_ITUNES);
		visto = false;
	}
}

static void *principal(void *p)
{
	(void)p;
	HRESULT hc = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	uint32_t clave_ant = 0;
	int estado_ant = -1;
	uint64_t ult_envio = 0;
	pthread_mutex_lock(&mtx);
	while (!parar) {
		int ordenes[8];
		int64_t args[8];
		int no = ncola;
		for (int k = 0; k < no; k++) {
			ordenes[k] = cola[k].orden;
			args[k] = cola[k].arg;
		}
		ncola = 0;
		pthread_mutex_unlock(&mtx);

		IDispatch *app = conectar();
		if (!app) {
			quitar();
			clave_ant = 0;
			estado_ant = -1;
		} else {
			for (int k = 0; k < no; k++)
				hacer_orden(app, ordenes[k], args[k]);
			if (no)
				Sleep(150); /* que iTunes cambie antes de leer */
			sn_sesion s;
			memset(&s, 0, sizeof(s));
			IDispatch *pista = leer_obj(app, L"CurrentTrack", NULL, 0);
			diag(pista ? 5 : 4, S_OK);
			if (!pista) {
				quitar();
				clave_ant = 0;
				estado_ant = -1;
			} else {
				leer_txt(pista, L"Name", s.titulo, sizeof(s.titulo));
				leer_txt(pista, L"Artist", s.artista, sizeof(s.artista));
				leer_txt(pista, L"Album", s.album, sizeof(s.album));
				if (!*s.titulo) /* radio */
					leer_txt(app, L"CurrentStreamTitle", s.titulo, sizeof(s.titulo));
				if (!*s.artista)
					sn_limpiar_titulo(s.artista, sizeof(s.artista), s.titulo, sizeof(s.titulo));
				/* iTunes dice «parado» tambien en pausa: con cancion cargada es pausa */
				long long st = leer_num(app, L"PlayerState", 0);
				s.estado = st >= 1 ? SN_SONANDO : SN_PAUSA;
				long long pms = leer_num(app, L"PlayerPositionMS", -1);
				if (pms < 0) {
					long long ps = leer_num(app, L"PlayerPosition", -1);
					pms = ps >= 0 ? ps * 1000 : -1;
				}
				s.pos_ms = pms;
				s.dur_ms = leer_num(pista, L"Duration", 0) * 1000;
				s.pos_t_ns = sn_reloj_ns();
				sn_copiar(s.id, sizeof(s.id), ID_ITUNES);
				sn_copiar(s.app, sizeof(s.app), "iTunes");
				s.origen = SN_OR_SISTEMA;
				char tmp[1400];
				snprintf(tmp, sizeof(tmp), "%s\n%s\n%s", s.titulo, s.artista, s.album);
				uint32_t clave = sn_hash(tmp, strlen(tmp)) | 1u;
				uint64_t ahora = sn_reloj_ns();
				uint8_t *art = NULL;
				size_t art_len = 0;
				if (clave != clave_ant) {
					art = portada_de(pista, &art_len, s.portada_mime, sizeof(s.portada_mime));
					s.portada = art;
					s.portada_len = art_len;
				}
				/* se avisa al cambiar algo y cada 10 s (para la posicion) */
				if (clave != clave_ant || s.estado != estado_ant || ahora - ult_envio > 10000000000ULL) {
					if (*s.titulo) {
						sn_nucleo_actualizar(&s);
						visto = true;
					} else {
						quitar();
					}
					ult_envio = ahora;
				}
				free(art);
				clave_ant = clave;
				estado_ant = s.estado;
				pista->lpVtbl->Release(pista);
			}
			app->lpVtbl->Release(app);
		}

		pthread_mutex_lock(&mtx);
		if (parar)
			break;
		if (ncola)
			continue;
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		ts.tv_nsec += 500000000L;
		ts.tv_sec += 1 + ts.tv_nsec / 1000000000L;
		ts.tv_nsec %= 1000000000L;
		pthread_cond_timedwait(&cond, &mtx, &ts);
	}
	acabado = true;
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&mtx);
	if (SUCCEEDED(hc))
		CoUninitialize();
	return NULL;
}

bool sn_itunes_iniciar(void)
{
	if (vivo)
		return true;
	parar = false;
	acabado = false;
	ncola = 0;
	if (pthread_create(&hilo, NULL, principal, NULL) != 0)
		return false;
	vivo = true;
	sn_log(SN_LOG_INFO, "iTunes: lector activo (solo si iTunes esta abierto)");
	return true;
}

void sn_itunes_parar(void)
{
	if (!vivo)
		return;
	pthread_mutex_lock(&mtx);
	parar = true;
	pthread_cond_broadcast(&cond);
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 1;
	while (!acabado)
		if (pthread_cond_timedwait(&cond, &mtx, &ts) != 0)
			break;
	bool fin = acabado;
	pthread_mutex_unlock(&mtx);
	/* una llamada COM atascada (iTunes con un dialogo abierto) no frena a OBS */
	if (fin)
		pthread_join(hilo, NULL);
	else
		pthread_detach(hilo);
	vivo = false;
	sn_nucleo_quitar_prefijo(SN_ID_ITUNES);
	visto = false;
}

bool sn_itunes_orden(const char *id, int orden, int64_t arg)
{
	if (!vivo || !id || strncmp(id, SN_ID_ITUNES, strlen(SN_ID_ITUNES)))
		return false;
	pthread_mutex_lock(&mtx);
	bool ok = ncola < 8;
	if (ok) {
		cola[ncola].orden = orden;
		cola[ncola].arg = arg;
		ncola++;
		pthread_cond_broadcast(&cond);
	}
	pthread_mutex_unlock(&mtx);
	return ok;
}
