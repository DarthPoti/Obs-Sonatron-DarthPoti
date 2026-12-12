; Sonatron by DarthPoti - instalador para Windows (NSIS) con la plantilla común CodePoti
; Copyright (C) 2026 DarthPoti
; SPDX-License-Identifier: GPL-3.0-or-later
;
; makensis -DVERSION=1.0.0-beta.1 -DPKG=<carpeta del paquete> -DOUTFILE=<exe> sonatron.nsi
; sonatron.dll y sonatron-smtc.dll juntas; la parte Qt (sonatron-ui.dll) dentro de data\.

!define CP_ID     "sonatron"
!define CP_NOMBRE "Sonatron"
!define CP_FRASE  "el plugin de OBS que enseña la música que suena en tu PC, con su portada y un visualizador"

!include "${__FILEDIR__}\codepoti-instalador.nsh"
