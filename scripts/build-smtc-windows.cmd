@echo off
rem Sonatron by DarthPoti - compila sonatron-smtc.dll (lector SMTC, C++/WinRT)
rem Copyright (C) 2026 DarthPoti
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Ejecutar en "x64 Native Tools Command Prompt for VS 2022" desde la raiz del repo.
if not exist build\smtc mkdir build\smtc
cl /nologo /std:c++20 /EHsc /O2 /MT /LD /W3 /DUNICODE /D_UNICODE /Fobuild\smtc\ src\win\sonatron-smtc.cpp /link windowsapp.lib /OUT:build\smtc\sonatron-smtc.dll || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 /MT /W3 /utf-8 /DUNICODE /D_UNICODE /Fobuild\smtc\ tests\win\reproductor_smtc.cpp /link windowsapp.lib user32.lib shell32.lib /OUT:build\smtc\reproductor_smtc.exe || exit /b 1
echo Listo: build\smtc\sonatron-smtc.dll
