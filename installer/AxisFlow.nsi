; ===========================================================================
;  AxisFlow -- NSIS installer for the prebuilt Windows workbench.
;
;  Per-user install (no admin): drops the runtime files into the user's FreeCAD
;  Mod folder, registers an uninstaller in "Apps & features" under HKCU.
;
;  Qt/Coin/Python DLLs are NOT installed -- they belong to the user's FreeCAD.
;  A compiled .pyd only loads in a FreeCAD whose Python/Qt/Coin ABI matches the
;  one it was built against (official FreeCAD 26.3, Windows x64, Python 3.13).
;
;  Run stage_dist.bat, then build_installer.bat. The latter runs
;  makensis with /NOCD from the repo root:
;  makensis otherwise chdirs to the directory holding this .nsi, and every
;  relative path below -- "LICENSE", ${SRCDIR}, OutFile -- would resolve against
;  installer\ instead of the repo root. Running makensis on this file by hand
;  without /NOCD fails on the licence page.
; ===========================================================================

Unicode true

; ---- identity (APPVERSION can be overridden: makensis /DAPPVERSION=x.y.z) ----
!ifndef APPVERSION
  !define APPVERSION "0.3.0"
!endif
!define APPNAME    "AxisFlow"
!define FCTARGET   "FC26.3"
!define PROFILE    "v26-3"
!define PUBLISHER  "Leonid Wiebe"
!define APPURL     "https://github.com/LeonidWiebe/AxisFlow"

!ifndef SRCDIR
  !define SRCDIR "dist\AxisFlow-${APPVERSION}-win64-${FCTARGET}-stage\AxisFlow"
!endif
!ifndef UNINSTALL_LIST
  !define UNINSTALL_LIST "dist\AxisFlow-${APPVERSION}-win64-${FCTARGET}-stage\uninstall.nsh"
!endif
!ifndef OUTFILE
  !define OUTFILE "AxisFlow-${APPVERSION}-win64-${FCTARGET}-setup.exe"
!endif

; Separate keys let either installer and uninstaller operate independently.
!define INSTALLKEY "Software\${APPNAME}-${FCTARGET}"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}-${FCTARGET}"

Name "${APPNAME} ${APPVERSION}"
OutFile "${OUTFILE}"
RequestExecutionLevel user               ; installs into %APPDATA% -- no elevation
SetCompressor /SOLID lzma
InstallDir "$APPDATA\FreeCAD\${PROFILE}\Mod\${APPNAME}"
InstallDirRegKey HKCU "${INSTALLKEY}" "InstallDir"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"

; ---- branding (optional) ----
; Generated from logotip.png / logotip2.png by installer\make_assets.py and
; committed, so building the installer needs only makensis -- no Python, no
; Pillow. NSIS reads neither PNG nor anything else modern: the page artwork has
; to be a 24-bit BMP at a fixed size and the icon a real .ico, which is what
; that script produces.
;
; Guarded with /FileExists on purpose. A define pointing at a missing image
; aborts the whole compile, exactly the way the LICENSE path did -- and someone
; building from a checkout without the artwork should get the stock NSIS look,
; not a broken build. Paths are relative to the REPO ROOT, which is what /NOCD
; in build_installer.bat guarantees.
!if /FileExists "installer\assets\AxisFlow.ico"
  !define MUI_ICON   "installer\assets\AxisFlow.ico"
  ; Same file for the uninstaller: NSIS is fussy about the two icons matching in
  ; structure, and there is no reason for them to differ.
  !define MUI_UNICON "installer\assets\AxisFlow.ico"
!endif

!if /FileExists "installer\assets\welcome.bmp"
  !define MUI_WELCOMEFINISHPAGE_BITMAP   "installer\assets\welcome.bmp"
  !define MUI_UNWELCOMEFINISHPAGE_BITMAP "installer\assets\welcome.bmp"
!endif

!if /FileExists "installer\assets\header.bmp"
  !define MUI_HEADERIMAGE
  !define MUI_HEADERIMAGE_BITMAP   "installer\assets\header.bmp"
  !define MUI_HEADERIMAGE_UNBITMAP "installer\assets\header.bmp"
!endif

; ---- version info on the setup .exe ----
VIProductVersion "${APPVERSION}.0"
VIAddVersionKey  "ProductName"    "${APPNAME}"
VIAddVersionKey  "ProductVersion" "${APPVERSION}"
VIAddVersionKey  "FileVersion"    "${APPVERSION}.0"
VIAddVersionKey  "CompanyName"    "${PUBLISHER}"
VIAddVersionKey  "LegalCopyright" "LGPL-2.1-or-later"
VIAddVersionKey  "FileDescription" "${APPNAME} FreeCAD workbench installer"

; ---- MUI pages ----
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "${APPNAME} ${APPVERSION} for FreeCAD 26.3"
!define MUI_WELCOMEPAGE_TEXT "This installs the ${APPNAME} workbench for official FreeCAD 26.3 (Windows x64, Python 3.13).$\r$\n$\r$\nClose FreeCAD before continuing. Qt, Coin and Python are provided by FreeCAD."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "LICENSE"

!define MUI_DIRECTORYPAGE_TEXT_TOP "Install AxisFlow into the FreeCAD 26.3 profile below. For a custom profile, check App.getUserAppDataDir() in your FreeCAD 26.3 Python console and append \Mod\AxisFlow."
; Checked on LEAVING the directory page: the earliest moment $INSTDIR is final,
; and still before the install page, so a locked module costs the user a Retry
; rather than a half-written folder.
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE EnsureWritable
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_TITLE "AxisFlow installed"
!define MUI_FINISHPAGE_TEXT "Restart FreeCAD, then pick 'AxisFlow' from the workbench selector.$\r$\n$\r$\nIf it does not appear, this build likely does not match your FreeCAD's ABI -- use a build made for your FreeCAD."
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; ---- is the installed module locked? ------------------------------------
; Testing for a LOCKED MODULE rather than for a running FreeCAD, because that
; is the condition that actually matters. FreeCAD running without AxisFlow
; loaded installs perfectly well -- the user just restarts afterwards -- so
; blocking on the process would refuse installs that would have succeeded.
; Conversely a FreeCAD with AxisFlow loaded holds AxisFlow.pyd mapped as an
; image section, and Windows denies write sharing on it. That is exactly what
; would make File fail halfway through, leaving a half-installed folder.
;
; The test is FileOpen in append mode: it asks for write access without
; truncating (mode "w" would empty the file it is testing). No plugin needed --
; nsProcess and FindProcDLL are third-party and would have to be dropped into
; every builder's NSIS installation.
;
; $0 = "1" if we cannot write to it.
!macro ModuleLockedInto DIR
  Push $1
  StrCpy $0 "0"
  ${If} ${FileExists} "${DIR}\AxisFlow.pyd"
    ClearErrors
    FileOpen $1 "${DIR}\AxisFlow.pyd" a
    ${If} ${Errors}
      StrCpy $0 "1"
    ${Else}
      FileClose $1
    ${EndIf}
  ${EndIf}
  Pop $1
!macroend

; Resolve a fresh destination before its directories have been created.
Function NormalizePath
  Exch $0
  Push $1
  System::Call 'kernel32::GetFullPathNameW(w r0, i ${NSIS_MAX_STRLEN}, w .r0, p 0) i .r1'
  ${If} $1 = 0
  ${OrIf} $1 >= ${NSIS_MAX_STRLEN}
    StrCpy $0 ""
  ${EndIf}
  Pop $1
  Exch $0
FunctionEnd

; Called from two places with two different meanings for Abort, both of them the
; one we want: on a page-leave callback it means "stay on this page", inside a
; section it means "stop the install". Nothing to special-case.
Function EnsureWritable
  ; Keep the 26.3 binary out of shared and older standard FreeCAD profiles.
  Push "$INSTDIR"
  Call NormalizePath
  Pop $R0
  Push "$APPDATA\FreeCAD"
  Call NormalizePath
  Pop $R1
  ReadEnvStr $R7 "APPDATA"
  ${If} $R7 != ""
    Push "$R7\FreeCAD"
    Call NormalizePath
    Pop $R7
  ${Else}
    StrCpy $R7 "$R1"
  ${EndIf}
  ${GetParent} "$R0" $R2
  ${GetParent} "$R2" $R3
  ${GetParent} "$R3" $R4
  ${GetFileName} "$R0" $R5
  ${GetFileName} "$R2" $R6
  ${If} $R5 != "${APPNAME}"
  ${OrIf} $R6 != "Mod"
    Goto invalid_profile
  ${EndIf}
  ${If} $R3 == $R1
  ${OrIf} $R4 == $R1
    ${If} $R3 != "$R1\${PROFILE}"
      Goto invalid_profile
    ${EndIf}
  ${EndIf}
  ${If} $R3 == $R7
  ${OrIf} $R4 == $R7
    ${If} $R3 != "$R7\${PROFILE}"
      Goto invalid_profile
    ${EndIf}
  ${EndIf}

  retry:
  !insertmacro ModuleLockedInto "$INSTDIR"
  ${If} $0 == "1"
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION \
      "$INSTDIR\AxisFlow.pyd cannot be written to.$\r$\n$\r$\nAlmost always this means FreeCAD is running with AxisFlow loaded -- Windows locks the module while it is in use. Close FreeCAD and press Retry.$\r$\n$\r$\n(If FreeCAD is already closed, check that the folder is not read-only.)" \
      /SD IDCANCEL IDRETRY retry
    SetErrorLevel 1
    Abort
  ${EndIf}
  Return
  invalid_profile:
  MessageBox MB_OK|MB_ICONEXCLAMATION "Choose the FreeCAD 26.3 profile's Mod\AxisFlow directory." /SD IDOK
  SetErrorLevel 1
  Abort
FunctionEnd

Function .onInit
  ; Keep an explicit /D destination or the saved 26.3 destination.
  ; Follow the process's APPDATA when selecting a fresh default profile.
  ReadEnvStr $0 "APPDATA"
  ${If} $0 != ""
  ${AndIf} $INSTDIR == "$APPDATA\FreeCAD\${PROFILE}\Mod\${APPNAME}"
    StrCpy $INSTDIR "$0\FreeCAD\${PROFILE}\Mod\${APPNAME}"
  ${EndIf}
FunctionEnd

Function un.EnsureWritable
  retry:
  !insertmacro ModuleLockedInto "$INSTDIR"
  ${If} $0 == "1"
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION \
      "$INSTDIR\AxisFlow.pyd cannot be removed -- FreeCAD is most likely running with AxisFlow loaded.$\r$\n$\r$\nClose FreeCAD and press Retry." \
      /SD IDCANCEL IDRETRY retry
    SetErrorLevel 1
    Abort
  ${EndIf}
FunctionEnd

; ---- install ----
Section "AxisFlow (required)" SecMain
  SectionIn RO
  SetOverwrite on

  ; Again: the directory page may have been left minutes ago, and FreeCAD is
  ; exactly the sort of thing a user reopens to check something first.
  Call EnsureWritable

  SetOutPath "$INSTDIR"

  ; Use the same verified payload as the ZIP. "*" includes LICENSE.
  File /r "${SRCDIR}\*"

  ; uninstaller + registration (all under HKCU -- per-user, no admin)
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  WriteRegStr HKCU "${INSTALLKEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${INSTALLKEY}" "Version"    "${APPVERSION}"

  WriteRegStr   HKCU "${UNINSTKEY}" "DisplayName"     "${APPNAME} (FreeCAD ${FCTARGET} workbench)"
  WriteRegStr   HKCU "${UNINSTKEY}" "DisplayVersion"  "${APPVERSION}"
  WriteRegStr   HKCU "${UNINSTKEY}" "Publisher"       "${PUBLISHER}"
  WriteRegStr   HKCU "${UNINSTKEY}" "URLInfoAbout"    "${APPURL}"
  WriteRegStr   HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr   HKCU "${UNINSTKEY}" "DisplayIcon"     "$INSTDIR\Uninstall.exe"
  WriteRegStr   HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr   HKCU "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1

  ; estimated size for Apps & features
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" "$0"
  SetErrorLevel 0
SectionEnd

; ---- uninstall ----
Section "Uninstall"
  ; RMDir /r silently skips what it cannot delete, so without this the
  ; uninstaller would report success and leave the .pyd (and the folder) behind.
  Call un.EnsureWritable

  ; The staging manifest supplies the files and directories we own.
  !include "${UNINSTALL_LIST}"
  Delete "$INSTDIR\Uninstall.exe"
  SetOutPath "$TEMP"
  RMDir "$INSTDIR"

  ReadRegStr $0 HKCU "${INSTALLKEY}" "InstallDir"
  ${If} $0 == $INSTDIR
    DeleteRegKey HKCU "${UNINSTKEY}"
    DeleteRegKey HKCU "${INSTALLKEY}"
  ${EndIf}
SectionEnd
