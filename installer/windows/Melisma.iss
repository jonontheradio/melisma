; Inno Setup script for the Windows installer.
;
;   iscc /DAppVersion=0.1.0 /DBuildDir=<build>\plugin\Melisma_artefacts\Release /DOutputDir=dist installer\windows\Melisma.iss
;
; Installs the VST3 into the standard folder (C:\Program Files\Common Files\VST3)
; and, optionally, the standalone app.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\..\build\plugin\Melisma_artefacts\Release"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

[Setup]
AppId={{6B2F7A4E-3C1D-4E8B-9A57-0D9E2C4B1F63}
AppName=Melisma
AppVersion={#AppVersion}
AppPublisher=Melisma
AppPublisherURL=https://github.com/jonontheradio/melisma
DefaultDirName={autopf}\Melisma
DefaultGroupName=Melisma
DisableProgramGroupPage=yes
LicenseFile=..\..\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=Melisma-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern

[Types]
Name: "full"; Description: "VST3 plug-in and standalone app"
Name: "plugin"; Description: "VST3 plug-in only"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in (Ableton Live, Reaper, Cubase...)"; Types: full plugin custom
Name: "app"; Description: "Standalone app"; Types: full

[Files]
Source: "{#BuildDir}\VST3\Melisma.vst3\*"; DestDir: "{commoncf64}\VST3\Melisma.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BuildDir}\Standalone\Melisma.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion

[Icons]
Name: "{group}\Melisma"; Filename: "{app}\Melisma.exe"; Components: app

[Run]
Filename: "{app}\Melisma.exe"; Description: "Open Melisma"; Components: app; Flags: nowait postinstall skipifsilent unchecked
