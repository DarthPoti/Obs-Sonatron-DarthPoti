/* Sonatron by DarthPoti - ventana con titulo de reproductor (plan B, Windows)
 *
 * Se copia como «vlc.exe» o «winamp.exe» y abre una ventana con el titulo
 * que tendria ese programa. Cambia el titulo a mitad y escribe los
 * WM_APPCOMMAND que recibe (botones de Sonatron).
 * uso: vlc.exe "titulo 1" "titulo 2" segundos
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_APPCOMMAND) {
		printf("ORDEN appcommand %d\n", GET_APPCOMMAND_LPARAM(l));
		fflush(stdout);
		return TRUE;
	}
	return DefWindowProcW(h, m, w, l);
}

int wmain(int argc, wchar_t **argv)
{
	if (argc < 4)
		return 2;
	int total = _wtoi(argv[3]);
	WNDCLASSW wc = {0};
	wc.lpfnWndProc = proc;
	wc.hInstance = GetModuleHandleW(NULL);
	/* SN_CLASE_VENTANA=iTunes: se hace pasar por la ventana de iTunes */
	const wchar_t *clase = _wgetenv(L"SN_CLASE_VENTANA");
	wc.lpszClassName = clase && *clase ? clase : L"SonatronVentanaFalsa";
	RegisterClassW(&wc);
	HWND h = CreateWindowExW(0, wc.lpszClassName, argv[1], WS_OVERLAPPEDWINDOW, 10, 10, 300, 100, NULL, NULL,
				 wc.hInstance, NULL);
	ShowWindow(h, SW_SHOWNOACTIVATE);
	printf("LISTO\n");
	fflush(stdout);
	ULONGLONG t0 = GetTickCount64();
	BOOL cambiado = FALSE;
	MSG m;
	while (GetTickCount64() - t0 < (ULONGLONG)total * 1000) {
		while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		if (!cambiado && GetTickCount64() - t0 > (ULONGLONG)total * 500) {
			SetWindowTextW(h, argv[2]);
			cambiado = TRUE;
			printf("TITULO 2\n");
			fflush(stdout);
		}
		Sleep(50);
	}
	return 0;
}
