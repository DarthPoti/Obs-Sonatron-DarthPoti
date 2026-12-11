/* Sonatron by DarthPoti - reproductor falso que se anuncia en SMTC (Windows)
 *
 * Se registra en los controles multimedia de Windows igual que Spotify o
 * cualquier app de escritorio (ISystemMediaTransportControlsInterop), cambia
 * de cancion cada N segundos, pone una portada PNG y escribe los botones que
 * recibe («ORDEN Next») para comprobar los controles de Sonatron.
 * No necesita tarjeta de sonido.
 * uso: reproductor_smtc segundos_por_cancion segundos_totales
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl_core.h>
#include <systemmediatransportcontrolsinterop.h>
#include <string>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>

using namespace winrt;
using namespace winrt::Windows::Media;
using namespace winrt::Windows::Storage::Streams;

static const unsigned char png[] = {
	0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
	0x08, 0x00, 0x00, 0x00, 0x08, 0x08, 0x02, 0x00, 0x00, 0x00, 0x4b, 0x6d, 0x29, 0xdc, 0x00, 0x00, 0x00, 0x09, 0x70,
	0x48, 0x59, 0x73, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x4f, 0x25, 0xc4, 0xd6, 0x00, 0x00, 0x00,
	0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x38, 0xe7, 0x1a, 0x8c, 0x15, 0x31, 0x0c, 0x2d, 0x09, 0x00, 0x17,
	0x95, 0x59, 0x81, 0x8c, 0xcd, 0xb3, 0x20, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

static const wchar_t *canciones[][2] = {
	{L"Rosalía", L"Despechá"},
	{L"Queen", L"Bohemian Rhapsody"},
	{L"Bad Bunny", L"Tití Me Preguntó"},
	{L"Estopa", L"Como Camarón"},
};
static int actual = 0;
/* modo «apple»: se presenta como Apple Music para Windows, que manda
 * «Artista — Album» en el campo artista y el album vacio */
static bool modo_apple = false;
static std::atomic<bool> sonando{true};
static SystemMediaTransportControls smtc{nullptr};
static RandomAccessStreamReference portada{nullptr};

static void poner_cancion()
{
	auto upd = smtc.DisplayUpdater();
	upd.ClearAll();
	upd.Type(MediaPlaybackType::Music);
	if (modo_apple) {
		upd.MusicProperties().Artist(std::wstring(canciones[actual][0]) + L" \u2014 Prueba gama Tron");
		upd.MusicProperties().AlbumTitle(L"");
	} else {
		upd.MusicProperties().Artist(canciones[actual][0]);
		upd.MusicProperties().AlbumTitle(L"Prueba gama Tron");
	}
	upd.MusicProperties().Title(canciones[actual][1]);
	if (portada)
		upd.Thumbnail(portada);
	upd.Update();
	SystemMediaTransportControlsTimelineProperties tl;
	tl.StartTime(std::chrono::seconds(0));
	tl.EndTime(std::chrono::seconds(200));
	tl.MinSeekTime(std::chrono::seconds(0));
	tl.MaxSeekTime(std::chrono::seconds(200));
	tl.Position(std::chrono::seconds(0));
	smtc.UpdateTimelineProperties(tl);
	smtc.PlaybackStatus(sonando ? MediaPlaybackStatus::Playing : MediaPlaybackStatus::Paused);
	wprintf(L"EMITE %s - %s\n", canciones[actual][0], canciones[actual][1]);
	fflush(stdout);
}

int wmain(int argc, wchar_t **argv)
{
	int cada = argc > 1 ? _wtoi(argv[1]) : 4;
	int total = argc > 2 ? _wtoi(argv[2]) : 30;
	modo_apple = argc > 3 && !wcscmp(argv[3], L"apple");
	if (modo_apple)
		SetCurrentProcessExplicitAppUserModelID(L"AppleInc.AppleMusicWin_nzyj5cx40ttqa!App");
	init_apartment(apartment_type::single_threaded);
	HWND hwnd = CreateWindowExW(0, L"STATIC", L"Reproductor de prueba Sonatron", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100,
				    nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	try {
		auto interop = get_activation_factory<SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
		check_hresult(interop->GetForWindow(hwnd, guid_of<SystemMediaTransportControls>(), put_abi(smtc)));
		smtc.IsEnabled(true);
		smtc.IsPlayEnabled(true);
		smtc.IsPauseEnabled(true);
		smtc.IsNextEnabled(true);
		smtc.IsPreviousEnabled(true);
		InMemoryRandomAccessStream ms;
		DataWriter w(ms);
		w.WriteBytes(array_view<const uint8_t>(png, png + sizeof(png)));
		w.StoreAsync().get();
		w.DetachStream();
		ms.Seek(0);
		portada = RandomAccessStreamReference::CreateFromStream(ms);
		smtc.ButtonPressed([](auto &&, SystemMediaTransportControlsButtonPressedEventArgs const &a) {
			auto b = a.Button();
			const char *n = b == SystemMediaTransportControlsButton::Play	   ? "Play"
					: b == SystemMediaTransportControlsButton::Pause    ? "Pause"
					: b == SystemMediaTransportControlsButton::Next     ? "Next"
					: b == SystemMediaTransportControlsButton::Previous ? "Previous"
											    : "otro";
			printf("ORDEN %s\n", n);
			fflush(stdout);
			if (b == SystemMediaTransportControlsButton::Play)
				sonando = true;
			if (b == SystemMediaTransportControlsButton::Pause)
				sonando = false;
			if (b == SystemMediaTransportControlsButton::Next)
				actual = (actual + 1) % 4;
			if (b == SystemMediaTransportControlsButton::Previous)
				actual = (actual + 3) % 4;
			poner_cancion();
		});
		poner_cancion();
	} catch (hresult_error const &e) {
		wprintf(L"ERROR SMTC: %s\n", e.message().c_str());
		return 1;
	}
	printf("LISTO\n");
	fflush(stdout);
	ULONGLONG t0 = GetTickCount64(), ult = t0;
	MSG m;
	while (GetTickCount64() - t0 < (ULONGLONG)total * 1000) {
		while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		if (cada > 0 && GetTickCount64() - ult >= (ULONGLONG)cada * 1000) {
			ult = GetTickCount64();
			actual = (actual + 1) % 4;
			poner_cancion();
		}
		Sleep(50);
	}
	return 0;
}
