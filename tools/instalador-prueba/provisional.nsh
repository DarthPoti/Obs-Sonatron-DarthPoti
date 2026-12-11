; Instalador PROVISIONAL de prueba · gama Tron by DarthPoti
; Defines: NOMBRE, ID, VERSION, ORIGEN (carpeta del paquete), MODO (pf = Program Files\obs-studio, pd = ProgramData\obs-studio\plugins)
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
Name "${NOMBRE} ${VERSION} (prueba) · by DarthPoti"
OutFile "${SALIDA}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "${NOMBRE} by DarthPoti · instalador provisional de prueba"
!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\${NOMBRE} (prueba)"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "${NOMBRE} ${VERSION} · by DarthPoti"
!define MUI_WELCOMEPAGE_TEXT "Instalador provisional para probar ${NOMBRE} (versión de prueba, sin publicar).$\r$\n$\r$\nCierra OBS Studio antes de seguir.$\r$\n$\r$\nSe copiará el plugin en la carpeta de OBS que le corresponde."
!insertmacro MUI_PAGE_WELCOME
!if "${MODO}" == "pf"
!define MUI_DIRECTORYPAGE_TEXT_TOP "Carpeta de OBS Studio (la que contiene bin, obs-plugins y data). Normalmente no hace falta cambiarla."
!insertmacro MUI_PAGE_DIRECTORY
!endif
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "${NOMBRE} instalado"
!define MUI_FINISHPAGE_TEXT "Ya puedes abrir OBS Studio y seguir el COMO-PROBAR.md.$\r$\n$\r$\nPara quitarlo: Configuración › Aplicaciones › «${NOMBRE} (prueba)»."
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Spanish"

Function EsperaOBS
  again:
  nsExec::ExecToStack 'cmd /c tasklist /FI "IMAGENAME eq obs64.exe" | find /I "obs64.exe"'
  Pop $0
  Pop $1
  ${If} $0 == 0
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "OBS Studio está abierto. Ciérralo y pulsa Reintentar." /SD IDCANCEL IDRETRY again
    Abort
  ${EndIf}
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${NOMBRE} necesita Windows de 64 bits."
    Abort
  ${EndIf}
  SetRegView 64
  SetShellVarContext all
!if "${MODO}" == "pf"
  ReadRegStr $INSTDIR HKLM "SOFTWARE\OBS Studio" ""
  ${If} $INSTDIR == ""
    StrCpy $INSTDIR "$PROGRAMFILES64\obs-studio"
  ${EndIf}
!else
  StrCpy $INSTDIR "$APPDATA\obs-studio\plugins\${ID}"
!endif
FunctionEnd

Section "Instalar"
  Call EsperaOBS
  SetRegView 64
  SetShellVarContext all
!if "${MODO}" == "pf"
  ${IfNot} ${FileExists} "$INSTDIR\bin\64bit\obs64.exe"
    MessageBox MB_YESNO|MB_ICONQUESTION "No encuentro obs64.exe en $INSTDIR\bin\64bit. ¿Instalar igualmente ahí?" /SD IDYES IDYES +2
    Abort
  ${EndIf}
  SetOutPath "$INSTDIR\obs-plugins\64bit"
  File /r "${ORIGEN}\obs-plugins\64bit\*.*"
  SetOutPath "$INSTDIR\data\obs-plugins\${ID}"
  File /r "${ORIGEN}\data\obs-plugins\${ID}\*.*"
  StrCpy $1 "$INSTDIR\data\obs-plugins\${ID}"
!else
  SetOutPath "$INSTDIR"
  File /r "${ORIGEN}\${ID}\*.*"
  StrCpy $1 "$INSTDIR"
!endif
  WriteUninstaller "$1\desinstalar-${ID}.exe"
  WriteRegStr HKLM "${UNINST}" "DisplayName" "${NOMBRE} (prueba)"
  WriteRegStr HKLM "${UNINST}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST}" "Publisher" "DarthPoti"
  WriteRegStr HKLM "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST}" "UninstallString" '"$1\desinstalar-${ID}.exe"'
  WriteRegDWORD HKLM "${UNINST}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST}" "NoRepair" 1
SectionEnd

Function un.onInit
  SetRegView 64
  SetShellVarContext all
  ReadRegStr $INSTDIR HKLM "${UNINST}" "InstallLocation"
FunctionEnd

Section "Uninstall"
!if "${MODO}" == "pf"
  ; solo lo propio: las librerías compartidas (libvosk, etc.) se quedan para Clipatron y los demás
  Delete "$INSTDIR\obs-plugins\64bit\${ID}.dll"
  RMDir /r "$INSTDIR\data\obs-plugins\${ID}"
!else
  RMDir /r "$INSTDIR"
!endif
  DeleteRegKey HKLM "${UNINST}"
SectionEnd
