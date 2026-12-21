; KLANG! for Windows: the installer (Inno Setup 6; phase WINEXE). Built by build_windows.ps1 / .github/workflows/windows.yml:
;   iscc /DAppVersion=0.1 /DDistDir=<PyInstaller's dist\KLANG> /DOutDir=<where the setup goes> KLANG.iss
; Per-user: no administrator rights (PrivilegesRequired=lowest puts it in %LOCALAPPDATA%\Programs\KLANG), a Start menu entry, an uninstaller
; in Apps & features. Not code-signed: Windows SmartScreen warns on an unsigned installer ("More info", then "Run anyway").
#ifndef AppVersion
  #define AppVersion "0.1"
#endif
#ifndef DistDir
  #define DistDir "..\..\..\..\dist\KLANG"
#endif
#ifndef OutDir
  #define OutDir "..\..\..\..\dist"
#endif

[Setup]
AppId={{7C0B6B7E-2D4E-4C61-9F4B-4B1B0F5A1D01}
AppName=KLANG!
AppVersion={#AppVersion}
AppVerName=KLANG! {#AppVersion}
AppPublisher=KLANG!
AppPublisherURL=https://github.com/itsajebby/klang_dc
AppSupportURL=https://github.com/itsajebby/klang_dc/issues
DefaultDirName={autopf}\KLANG
DefaultGroupName=KLANG!
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutDir}
OutputBaseFilename=KLANG-{#AppVersion}-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=KLANG! {#AppVersion}
UninstallDisplayIcon={app}\KLANG.exe
CloseApplications=yes
; (the file times of the installed files are the build's, in UTC: without this the installer reads them as the builder's local time, and a PC east
; of it gets files dated hours ahead, which made the converter ask for a compiler, 2026-12-20)
TimeStampsInUTC=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
Source: "{#DistDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\KLANG!"; Filename: "{app}\KLANG.exe"
Name: "{group}\Uninstall KLANG!"; Filename: "{uninstallexe}"
Name: "{autodesktop}\KLANG!"; Filename: "{app}\KLANG.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\KLANG.exe"; Description: "Open KLANG!"; Flags: nowait postinstall skipifsilent

; (the player's settings (%APPDATA%\KLANG) and the discs they built are left alone by the uninstaller)
