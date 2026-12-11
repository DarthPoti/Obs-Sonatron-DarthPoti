/*
 * Sonatron by DarthPoti - lector de Windows: SMTC nativo (C++/WinRT)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Lee lo mismo que el panel de volumen de Windows 10/11 (System Media
 * Transport Controls): Spotify, navegadores, Reproductor multimedia, iTunes,
 * TIDAL, Deezer, Amazon Music, AIMP, foobar2000 con su componente...
 *
 * Un hilo propio (MTA) hace todo el trabajo. Los eventos de Windows solo
 * marcan la sesion como «sucia» y despiertan al hilo, asi nunca se trabaja
 * dentro de un evento ni se bloquea a quien llama (OBS). Ninguna excepcion
 * sale de la DLL.
 *
 * Compilar (Developer Command Prompt, x64):
 *   cl /nologo /std:c++20 /EHsc /O2 /MT /LD /DUNICODE /D_UNICODE src\win\sonatron-smtc.cpp
 *      /link windowsapp.lib /OUT:sonatron-smtc.dll
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "smtc-api.h"

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;

namespace {

struct Ses {
	GlobalSystemMediaTransportControlsSession s{nullptr};
	event_token t_props{}, t_play{}, t_time{};
	std::string id, app_id;
	std::atomic<bool> sucia{true};
	std::wstring clave;  // titulo + artista de la ultima lectura
	std::vector<uint8_t> portada;
	std::string mime;
	IRandomAccessStreamReference ref_portada{nullptr};
	std::string titulo, artista, album;
	bool vista = false;
};

struct Orden {
	std::string id;
	int orden;
	long long arg;
};

std::mutex mtx;
std::vector<std::shared_ptr<Ses>> sesiones;
std::deque<Orden> ordenes;
std::atomic<bool> parar{false}, lista_sucia{true}, vivo{false};
HANDLE evento = nullptr;
std::thread hilo;
sn_smtc_cb cb = nullptr;
void *cb_data = nullptr;
sn_smtc_log registro_fn = nullptr;
unsigned contador = 0;

void log(int nivel, const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (registro_fn)
		registro_fn(nivel, buf);
}

std::string utf8(const std::wstring_view &w)
{
	if (w.empty())
		return {};
	int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string s((size_t)n, '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
	return s;
}

void despertar()
{
	if (evento)
		SetEvent(evento);
}

void avisar_quitada(const std::string &id)
{
	sn_smtc_info i{};
	i.id = id.c_str();
	if (cb)
		cb(cb_data, &i, 1);
}

void suscribir(const std::shared_ptr<Ses> &e)
{
	std::weak_ptr<Ses> w = e;
	auto marca = [w](auto &&, auto &&) {
		if (auto p = w.lock()) {
			p->sucia = true;
			despertar();
		}
	};
	try {
		e->t_props = e->s.MediaPropertiesChanged(marca);
		e->t_play = e->s.PlaybackInfoChanged(marca);
		e->t_time = e->s.TimelinePropertiesChanged(marca);
	} catch (...) {
	}
}

void desuscribir(const std::shared_ptr<Ses> &e)
{
	try {
		if (e->t_props)
			e->s.MediaPropertiesChanged(e->t_props);
		if (e->t_play)
			e->s.PlaybackInfoChanged(e->t_play);
		if (e->t_time)
			e->s.TimelinePropertiesChanged(e->t_time);
	} catch (...) {
	}
}

void sincronizar(GlobalSystemMediaTransportControlsSessionManager const &mgr)
{
	std::vector<GlobalSystemMediaTransportControlsSession> ahora;
	try {
		for (auto const &s : mgr.GetSessions())
			ahora.push_back(s);
	} catch (...) {
		return;
	}
	std::vector<std::string> quitadas;
	{
		std::lock_guard<std::mutex> l(mtx);
		for (auto &e : sesiones)
			e->vista = false;
		for (auto const &s : ahora) {
			std::shared_ptr<Ses> e;
			for (auto &x : sesiones)
				if (x->s == s)
					e = x;
			if (!e) {
				e = std::make_shared<Ses>();
				e->s = s;
				try {
					e->app_id = utf8(s.SourceAppUserModelId());
				} catch (...) {
					e->app_id = "desconocida";
				}
				e->id = e->app_id + "#" + std::to_string(++contador);
				suscribir(e);
				sesiones.push_back(e);
				log(300, "SMTC: sesion nueva: %s", e->app_id.c_str());
			}
			e->vista = true;
		}
		for (auto it = sesiones.begin(); it != sesiones.end();) {
			if (!(*it)->vista) {
				desuscribir(*it);
				quitadas.push_back((*it)->id);
				log(300, "SMTC: sesion cerrada: %s", (*it)->app_id.c_str());
				it = sesiones.erase(it);
			} else {
				++it;
			}
		}
	}
	for (auto &id : quitadas)
		avisar_quitada(id);
}

long long ms(TimeSpan t)
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(t).count();
}

void refrescar(const std::shared_ptr<Ses> &e, bool props)
{
	sn_smtc_info i{};
	int estado = 0;
	long long pos = -1, dur = 0;
	try {
		auto pb = e->s.GetPlaybackInfo();
		auto st = pb.PlaybackStatus();
		estado = st == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing  ? 1
			 : st == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Paused ? 2
												 : 0;
		auto tl = e->s.GetTimelineProperties();
		dur = ms(tl.EndTime() - tl.StartTime());
		if (dur > 0) {
			pos = ms(tl.Position() - tl.StartTime());
			if (estado == 1) {
				/* la posicion es la de LastUpdatedTime: sumar lo que ha pasado */
				auto pasado = clock::now() - tl.LastUpdatedTime();
				long long p = ms(std::chrono::duration_cast<TimeSpan>(pasado));
				if (p > 0 && p < 24ll * 3600 * 1000)
					pos += p;
			}
			if (pos > dur)
				pos = dur;
		}
		if (props) {
			auto mp = e->s.TryGetMediaPropertiesAsync().get();
			std::wstring clave = std::wstring(mp.Title()) + L"\x1f" + std::wstring(mp.Artist());
			e->titulo = utf8(mp.Title());
			e->artista = utf8(mp.Artist());
			e->album = utf8(mp.AlbumTitle());
			auto ref = mp.Thumbnail();
			bool otra = clave != e->clave;
			if (otra) {
				e->portada.clear();
				e->mime.clear();
				e->ref_portada = nullptr;
			}
			e->clave = clave;
			if (ref && (otra || e->portada.empty() || !(ref == e->ref_portada))) {
				try {
					auto stream = ref.OpenReadAsync().get();
					uint64_t tam = stream.Size();
					if (tam > 0 && tam < 8ull * 1024 * 1024) {
						Buffer buf((uint32_t)tam);
						auto leido = stream.ReadAsync(buf, (uint32_t)tam, InputStreamOptions::None).get();
						e->portada.assign(leido.data(), leido.data() + leido.Length());
						e->mime = utf8(stream.ContentType());
						e->ref_portada = ref;
					}
				} catch (...) {
					/* algunos navegadores dan una portada que no se puede abrir */
				}
			}
		}
	} catch (hresult_error const &err) {
		log(400, "SMTC: no se pudo leer %s: %s", e->app_id.c_str(), utf8(err.message()).c_str());
		return;
	} catch (...) {
		return;
	}
	i.id = e->id.c_str();
	i.app_id = e->app_id.c_str();
	i.titulo = e->titulo.c_str();
	i.artista = e->artista.c_str();
	i.album = e->album.c_str();
	i.estado = estado;
	i.pos_ms = pos;
	i.dur_ms = dur;
	i.portada = e->portada.empty() ? nullptr : e->portada.data();
	i.portada_len = e->portada.size();
	i.portada_mime = e->mime.c_str();
	if (cb)
		cb(cb_data, &i, 0);
}

void ejecutar(const Orden &o)
{
	std::shared_ptr<Ses> e;
	{
		std::lock_guard<std::mutex> l(mtx);
		for (auto &x : sesiones)
			if (x->id == o.id)
				e = x;
		if (!e && !sesiones.empty() && o.id.empty())
			e = sesiones.front();
	}
	if (!e)
		return;
	try {
		switch (o.orden) {
		case 1:
			e->s.TryTogglePlayPauseAsync().get();
			break;
		case 2:
			e->s.TrySkipNextAsync().get();
			break;
		case 3:
			e->s.TrySkipPreviousAsync().get();
			break;
		case 4:
			e->s.TryChangePlaybackPositionAsync(o.arg * 10000).get();
			break;
		case 5:
			e->s.TryPlayAsync().get();
			break;
		case 6:
			e->s.TryPauseAsync().get();
			break;
		}
	} catch (...) {
		log(200, "SMTC: %s no acepto la orden %d", e->app_id.c_str(), o.orden);
	}
	e->sucia = true;
}

void principal()
{
	try {
		init_apartment(apartment_type::multi_threaded);
	} catch (...) {
	}
	GlobalSystemMediaTransportControlsSessionManager mgr{nullptr};
	event_token tok{};
	try {
		mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
		tok = mgr.SessionsChanged([](auto &&, auto &&) {
			lista_sucia = true;
			despertar();
		});
		log(300, "SMTC: escuchando los controles multimedia de Windows");
	} catch (hresult_error const &err) {
		log(200, "SMTC: no disponible: %s", utf8(err.message()).c_str());
		mgr = nullptr;
	} catch (...) {
		mgr = nullptr;
	}
	ULONGLONG ult_tiempo = GetTickCount64();
	while (mgr && !parar) {
		WaitForSingleObject(evento, 1000);
		if (parar)
			break;
		if (lista_sucia.exchange(false))
			sincronizar(mgr);
		std::deque<Orden> pend;
		{
			std::lock_guard<std::mutex> l(mtx);
			pend.swap(ordenes);
		}
		for (auto &o : pend)
			ejecutar(o);
		std::vector<std::shared_ptr<Ses>> copia;
		{
			std::lock_guard<std::mutex> l(mtx);
			copia = sesiones;
		}
		bool tiempo = GetTickCount64() - ult_tiempo > 5000;
		for (auto &e : copia) {
			if (parar)
				break;
			if (e->sucia.exchange(false))
				refrescar(e, true);
			else if (tiempo)
				refrescar(e, false); /* corrige la posicion cada 5 s */
		}
		if (tiempo)
			ult_tiempo = GetTickCount64();
	}
	{
		std::lock_guard<std::mutex> l(mtx);
		for (auto &e : sesiones)
			desuscribir(e);
		sesiones.clear();
		ordenes.clear();
	}
	try {
		if (mgr && tok)
			mgr.SessionsChanged(tok);
	} catch (...) {
	}
	mgr = nullptr;
	vivo = false;
}

} // namespace

extern "C" __declspec(dllexport) int sn_smtc_version(void)
{
	return SN_SMTC_VERSION;
}

extern "C" __declspec(dllexport) int sn_smtc_iniciar(sn_smtc_cb f, void *data, sn_smtc_log lf)
{
	try {
		if (vivo)
			return 1;
		cb = f;
		cb_data = data;
		registro_fn = lf;
		parar = false;
		lista_sucia = true;
		if (!evento)
			evento = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		vivo = true;
		hilo = std::thread(principal);
		return 1;
	} catch (...) {
		vivo = false;
		return 0;
	}
}

extern "C" __declspec(dllexport) void sn_smtc_parar(void)
{
	try {
		if (!hilo.joinable())
			return;
		parar = true;
		despertar();
		/* esperar como mucho 1,5 s; si Windows se queda colgado en una
		 * llamada, se suelta el hilo (la DLL no se descarga nunca) */
		for (int i = 0; i < 30 && vivo; i++)
			Sleep(50);
		if (!vivo)
			hilo.join();
		else
			hilo.detach();
		cb = nullptr;
	} catch (...) {
	}
}

extern "C" __declspec(dllexport) int sn_smtc_orden(const char *id, int orden, long long arg)
{
	try {
		if (!vivo)
			return 0;
		{
			std::lock_guard<std::mutex> l(mtx);
			ordenes.push_back({id ? id : "", orden, arg});
		}
		despertar();
		return 1;
	} catch (...) {
		return 0;
	}
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD motivo, LPVOID)
{
	if (motivo == DLL_PROCESS_ATTACH) {
		DisableThreadLibraryCalls(h);
		/* fijar la DLL: si alguien la descargara con el hilo vivo, OBS
		 * se cerraria */
		HMODULE yo = nullptr;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
				   reinterpret_cast<LPCWSTR>(&sn_smtc_version), &yo);
	}
	return TRUE;
}
