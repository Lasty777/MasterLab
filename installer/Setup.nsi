Unicode true
RequestExecutionLevel user
ManifestDPIAware true
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"
!include "WinVer.nsh"

!define NAME "MasterLab"
!define VERSION "2.0.0"
!define REGKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\MasterLabStudio"
!define CLASS "Software\Classes\MasterLab.Studio.Project"
Name "MasterLab ${VERSION}"
OutFile "${RELEASE}\MasterLab-${VERSION}-Setup-x64.exe"
InstallDir "$LOCALAPPDATA\Programs\MasterLab"
InstallDirRegKey HKCU "${REGKEY}" "InstallLocation"
BrandingText "MasterLab  ·  2.0"
SetCompressor /SOLID lzma
SetCompressorDictSize 16
VIProductVersion "2.0.0.0"
VIAddVersionKey "ProductName" "MasterLab"
VIAddVersionKey "CompanyName" "MasterLab"
VIAddVersionKey "FileDescription" "MasterLab Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "MasterLab"
!define MUI_ICON "MasterLab.ico"
!define MUI_UNICON "MasterLab.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEFINISHPAGE_BITMAP_NOSTRETCH
!define MUI_WELCOMEPAGE_TITLE_3LINES
!define MUI_WELCOMEPAGE_TEXT "$(Welcome)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\MasterLab.exe"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Russian"
LangString Welcome ${LANG_RUSSIAN} "Монтаж, запись, сведение и мастеринг в одном приложении.$\r$\n$\r$\nПрограмма устанавливается для текущего пользователя. Перед обновлением сохраните проект и закройте MasterLab.$\r$\n$\r$\nВы сможете выбрать компоненты и папку установки."
LangString Welcome ${LANG_ENGLISH} "Record, arrange, mix and master in one application.$\r$\n$\r$\nSetup installs MasterLab for the current user. Before upgrading, save your work and close MasterLab.$\r$\n$\r$\nChoose components and a destination on the next two screens."
LangString Needs64 ${LANG_RUSSIAN} "Требуется 64-разрядная версия Windows 10 или новее."
LangString Needs64 ${LANG_ENGLISH} "Windows 10 or later (64-bit) is required."
LangString Studio ${LANG_RUSSIAN} "Студия и плагины VST"
LangString Studio ${LANG_ENGLISH} "Studio and VST host"
LangString Desktop ${LANG_RUSSIAN} "Ярлык на рабочем столе"
LangString Desktop ${LANG_ENGLISH} "Desktop shortcut"
LangString DescStudio ${LANG_RUSSIAN} "Основное приложение, драйверы хоста VST2/VST3, форматы аудио и извлечение звука из видео."
LangString DescStudio ${LANG_ENGLISH} "The application, VST2/VST3 plug-in hosts, audio codecs and audio extraction from video."
LangString Module ${LANG_RUSSIAN} "Разделение на партии с Demucs"
LangString Module ${LANG_ENGLISH} "Stem separation with Demucs"
LangString DescModule ${LANG_RUSSIAN} "Локальное разделение на 2, 4 или 6 партий. Модуль использует около 2 ГБ оперативной памяти только при обработке. Для него нужен пакет Microsoft Visual C++ x64."
LangString DescModule ${LANG_ENGLISH} "Local 2, 4 or 6 stem separation. Uses about 2 GB of RAM only while running. This module requires Microsoft Visual C++ Redistributable x64."
LangString DescDesktop ${LANG_RUSSIAN} "Добавить ярлык MasterLab на рабочий стол."
LangString DescDesktop ${LANG_ENGLISH} "Add a MasterLab shortcut on the desktop."
LangString NeedRuntime ${LANG_RUSSIAN} "Для разделения с Demucs нужен пакет Microsoft Visual C++ 2015–2022 x64. Остальные функции студии готовы к работе. Ссылка на загрузку с сайта Microsoft есть в справке."
LangString NeedRuntime ${LANG_ENGLISH} "Demucs requires Microsoft Visual C++ 2015–2022 Redistributable x64. The rest of the studio is ready. See the local user guide for Microsoft's download link."
Var Portable
Function .onInit
  StrCpy $LANGUAGE ${LANG_ENGLISH}
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "$(Needs64)" /SD IDOK
    Abort
  ${EndIf}
  StrCpy $Portable 0
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/PORTABLE" $R1
  ${IfNot} ${Errors}
    StrCpy $Portable 1
  ${EndIf}
  SetShellVarContext current
FunctionEnd
Section "$(Studio)" Core
  SectionIn RO
  SetOutPath "$INSTDIR"
  File "${STAGE}\MasterLab.exe"
  File "${STAGE}\MasterLabHost.exe"
  File "${STAGE}\MasterLabIO.exe"
  File "${STAGE}\MasterLabCtl.exe"
  File "${STAGE}\MasterLabHost32.exe"
  File "${STAGE}\ffmpeg.exe"
  File "${STAGE}\libmp3lame.dll"
  SetOutPath "$INSTDIR\assets"
  File /r "${STAGE}\assets\*"
  SetOutPath "$INSTDIR\licenses"
  File /r "${STAGE}\licenses\*"
  SetOutPath "$INSTDIR"
  ${If} $Portable == 0
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    CreateDirectory "$SMPROGRAMS\MasterLab"
    CreateShortcut "$SMPROGRAMS\MasterLab\MasterLab.lnk" "$INSTDIR\MasterLab.exe"
    CreateShortcut "$SMPROGRAMS\MasterLab\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
    WriteRegStr HKCU "${REGKEY}" "DisplayName" "MasterLab"
    WriteRegStr HKCU "${REGKEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${REGKEY}" "Publisher" "MasterLab"
    WriteRegStr HKCU "${REGKEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${REGKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "${REGKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegStr HKCU "${REGKEY}" "DisplayIcon" "$INSTDIR\MasterLab.exe,0"
    WriteRegDWORD HKCU "${REGKEY}" "NoModify" 1
    WriteRegDWORD HKCU "${REGKEY}" "NoRepair" 1
    WriteRegStr HKCU "${CLASS}" "" "MasterLab Project"
    WriteRegStr HKCU "${CLASS}\DefaultIcon" "" "$INSTDIR\MasterLab.exe,0"
    WriteRegStr HKCU "${CLASS}\shell\open\command" "" '"$INSTDIR\MasterLab.exe" "%1"'
    WriteRegStr HKCU "Software\Classes\.mlab\OpenWithProgids" "MasterLab.Studio.Project" ""
  ${EndIf}
SectionEnd
Section "$(Module)" Demucs
  SetOutPath "$INSTDIR\modules"
  File "${STAGE}\modules\htdemucs6-fft.onnx"
  File "${STAGE}\modules\onnxruntime.dll"
  File "${STAGE}\modules\onnxruntime_providers_shared.dll"
  SetOutPath "$INSTDIR"
  ${If} $Portable == 0
    ${DisableX64FSRedirection}
    IfFileExists "$SYSDIR\msvcp140.dll" 0 missing
    IfFileExists "$SYSDIR\msvcp140_1.dll" 0 missing
    IfFileExists "$SYSDIR\vcruntime140.dll" 0 missing
    IfFileExists "$SYSDIR\vcruntime140_1.dll" good missing
    missing:
    MessageBox MB_OK|MB_ICONINFORMATION "$(NeedRuntime)" /SD IDOK
    good:
    ${EnableX64FSRedirection}
  ${EndIf}
SectionEnd
Section "$(Desktop)" Shortcut
  ${If} $Portable == 0
    SetOutPath "$INSTDIR"
    CreateShortcut "$DESKTOP\MasterLab.lnk" "$INSTDIR\MasterLab.exe"
  ${EndIf}
SectionEnd
Section -Size
  ${If} $Portable == 0
    ${GetSize} "$INSTDIR" "/S=0K" $R0 $R1 $R2
    WriteRegDWORD HKCU "${REGKEY}" "EstimatedSize" "$R0"
  ${EndIf}
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${Core} "$(DescStudio)"
  !insertmacro MUI_DESCRIPTION_TEXT ${Demucs} "$(DescModule)"
  !insertmacro MUI_DESCRIPTION_TEXT ${Shortcut} "$(DescDesktop)"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetShellVarContext current
  ReadRegStr $0 HKCU "${REGKEY}" "InstallLocation"
  ${If} $0 == "$INSTDIR"
    Delete "$SMPROGRAMS\MasterLab\MasterLab.lnk"
    Delete "$SMPROGRAMS\MasterLab\Uninstall.lnk"
    RMDir "$SMPROGRAMS\MasterLab"
    Delete "$DESKTOP\MasterLab.lnk"
    DeleteRegKey HKCU "${REGKEY}"
    DeleteRegKey HKCU "${CLASS}"
    DeleteRegValue HKCU "Software\Classes\.mlab\OpenWithProgids" "MasterLab.Studio.Project"
  ${EndIf}
  !include "${RELEASE}\uninstall-files.nsh"
  RMDir "$INSTDIR\modules"
  RMDir "$INSTDIR\assets"
  RMDir "$INSTDIR\licenses"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
