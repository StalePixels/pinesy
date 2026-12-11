; license:BSD-3-Clause
; copyright-holders:D. Rimron-Soutter
;
; The Windows installer: one setup program that installs Pinesy for the
; user who runs it, with no administrator rights, and updates an
; installed copy in place. windows/package.sh builds it with NSIS:
;
;   makensis -DVERSION=<version> -DSOURCE=<app folder> -DOUTFILE=<setup.exe> pinesy.nsi
;
; It installs into %LOCALAPPDATA%\Programs\Pinesy, adds a Start menu
; shortcut, opens .pinesy files with Pinesy (Pinesy.exe --open "<file>"),
; puts the folder on the user's PATH, so that a shell finds Pinesy.com
; for "Pinesy", and registers an uninstaller in Settings > Apps. An
; update first waits for a Pinesy that runs from the folder to end, then
; replaces the folder's whole content, so no file of an older build stays.
;
; /S installs with no questions (WinSparkle's updates use it), and /RUN
; then starts the app.
;
; With -DSIGN=<command>, NSIS runs "<command> <file>" on the uninstaller
; and on the setup program before it writes them, to sign them.

Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma
RequestExecutionLevel user

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "WordFunc.nsh"
!include "LogicLib.nsh"
!include "WinMessages.nsh"

!ifndef VERSION
	!error "VERSION is not set"
!endif
!ifndef SOURCE
	!error "SOURCE is not set"
!endif
!ifndef OUTFILE
	!error "OUTFILE is not set"
!endif

!define NAME "Pi/Ne-Sy"
!define PUBLISHER "StalePixels"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Pinesy"
!define PROG_ID "Pinesy.Configuration"

Name "${NAME}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\Pinesy"
InstallDirRegKey HKCU "${UNINSTALL_KEY}" "InstallLocation"
BrandingText "${NAME} ${VERSION}"

VIProductVersion "0.0.0.0"
VIAddVersionKey "ProductName" "${NAME}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "${NAME} setup"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "LegalCopyright" "D. Rimron-Soutter and contributors"

!ifdef SIGN
	!uninstfinalize '${SIGN} "%1"'
	!finalize '${SIGN} "%1"'
!endif

!define MUI_ICON "${SOURCE}\Assets\Pinesy.ico"
!define MUI_UNICON "${SOURCE}\Assets\Pinesy.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\Pinesy.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start ${NAME}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; Waits up to 30 seconds for Pinesy.exe in the folder to be free: a
; running copy holds it, and an update starts while the app quits.
Function WaitForApp
	StrCpy $1 0
	${DoWhile} ${FileExists} "$INSTDIR\Pinesy.exe"
		ClearErrors
		Rename "$INSTDIR\Pinesy.exe" "$INSTDIR\Pinesy.exe.check"
		${IfNot} ${Errors}
			Rename "$INSTDIR\Pinesy.exe.check" "$INSTDIR\Pinesy.exe"
			${Break}
		${EndIf}
		IntOp $1 $1 + 1
		${If} $1 > 60
			MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Close ${NAME}, then choose Retry." /SD IDCANCEL IDRETRY retry
			Abort
			retry:
			StrCpy $1 0
		${EndIf}
		Sleep 500
	${Loop}
FunctionEnd

; The user's PATH, from the registry, as it is stored
Function ReadUserPath
	ClearErrors
	ReadRegStr $0 HKCU "Environment" "Path"
	${If} ${Errors}
		StrCpy $0 ""
	${EndIf}
FunctionEnd

Function TellEnvironment
	SendMessage ${HWND_BROADCAST} ${WM_WININICHANGE} 0 "STR:Environment" /TIMEOUT=5000
FunctionEnd

Section "Pinesy"
	Call WaitForApp
	; the folder's whole content goes, so no file of an older build stays
	RMDir /r "$INSTDIR"
	SetOutPath "$INSTDIR"
	File /r "${SOURCE}\*.*"
	WriteUninstaller "$INSTDIR\Uninstall.exe"

	CreateShortcut "$SMPROGRAMS\Pinesy.lnk" "$INSTDIR\Pinesy.exe" "" "$INSTDIR\Assets\Pinesy.ico"

	; .pinesy files
	WriteRegStr HKCU "Software\Classes\.pinesy" "" "${PROG_ID}"
	WriteRegStr HKCU "Software\Classes\${PROG_ID}" "" "${NAME} configuration"
	WriteRegStr HKCU "Software\Classes\${PROG_ID}\DefaultIcon" "" "$INSTDIR\Assets\PinesyDocument.ico"
	WriteRegStr HKCU "Software\Classes\${PROG_ID}\shell\open\command" "" '"$INSTDIR\Pinesy.exe" --open "%1"'
	System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'

	; the folder on the user's PATH, once
	Call ReadUserPath
	${WordFind} "$0" ";" "E/$INSTDIR" $2
	${If} ${Errors}
		${If} $0 == ""
			StrCpy $0 "$INSTDIR"
		${Else}
			StrCpy $0 "$0;$INSTDIR"
		${EndIf}
		WriteRegExpandStr HKCU "Environment" "Path" "$0"
		Call TellEnvironment
	${EndIf}

	; Settings > Apps
	${GetSize} "$INSTDIR" "/S=0K" $3 $4 $5
	WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${NAME}"
	WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
	WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "${PUBLISHER}"
	WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\Assets\Pinesy.ico"
	WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
	WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
	WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
	WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" $3
	WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
	WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1

	; /S /RUN: an update starts the app again
	${If} ${Silent}
		${GetParameters} $6
		ClearErrors
		${GetOptions} $6 "/RUN" $7
		${IfNot} ${Errors}
			Exec '"$INSTDIR\Pinesy.exe"'
		${EndIf}
	${EndIf}
SectionEnd

Section "Uninstall"
	Call un.WaitForApp
	Delete "$SMPROGRAMS\Pinesy.lnk"

	ReadRegStr $0 HKCU "Software\Classes\.pinesy" ""
	${If} $0 == "${PROG_ID}"
		DeleteRegKey HKCU "Software\Classes\.pinesy"
	${EndIf}
	DeleteRegKey HKCU "Software\Classes\${PROG_ID}"
	System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'

	Call un.ReadUserPath
	${un.WordReplace} "$0" ";$INSTDIR" "" "+" $0
	${un.WordReplace} "$0" "$INSTDIR;" "" "+" $0
	${If} $0 == "$INSTDIR"
		StrCpy $0 ""
	${EndIf}
	WriteRegExpandStr HKCU "Environment" "Path" "$0"
	Call un.TellEnvironment

	DeleteRegKey HKCU "${UNINSTALL_KEY}"
	RMDir /r "$INSTDIR"
SectionEnd

Function un.WaitForApp
	StrCpy $1 0
	${DoWhile} ${FileExists} "$INSTDIR\Pinesy.exe"
		ClearErrors
		Rename "$INSTDIR\Pinesy.exe" "$INSTDIR\Pinesy.exe.check"
		${IfNot} ${Errors}
			Rename "$INSTDIR\Pinesy.exe.check" "$INSTDIR\Pinesy.exe"
			${Break}
		${EndIf}
		IntOp $1 $1 + 1
		${If} $1 > 60
			MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Close ${NAME}, then choose Retry." /SD IDCANCEL IDRETRY retry
			Abort
			retry:
			StrCpy $1 0
		${EndIf}
		Sleep 500
	${Loop}
FunctionEnd

Function un.ReadUserPath
	ClearErrors
	ReadRegStr $0 HKCU "Environment" "Path"
	${If} ${Errors}
		StrCpy $0 ""
	${EndIf}
FunctionEnd

Function un.TellEnvironment
	SendMessage ${HWND_BROADCAST} ${WM_WININICHANGE} 0 "STR:Environment" /TIMEOUT=5000
FunctionEnd
