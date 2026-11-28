; Inno Setup script for Timbra on Windows. Built by .github/workflows/windows-release.yml:
;   ISCC.exe /DAppVersion=1.2.3 /DSourceDir=<folder with Timbra.exe> windows\installer\Timbra.iss
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build\Timbra_artefacts\Release"
#endif

[Setup]
AppId={{7B5E2C1A-6F0D-4D8E-9B3A-1C2D3E4F5A6B}
AppName=Timbra
AppVersion={#AppVersion}
AppPublisher=Timbra
AppPublisherURL=https://github.com/Popefhysx/Timbra
DefaultDirName={autopf}\Timbra
DefaultGroupName=Timbra
UninstallDisplayIcon={app}\Timbra.exe
OutputDir=..\..\dist
OutputBaseFilename=Timbra-Setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
LicenseFile=..\..\LICENSE
PrivilegesRequiredOverridesAllowed=dialog

[Files]
Source: "{#SourceDir}\Timbra.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\deep-filter.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#SourceDir}\recorder-stems.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#SourceDir}\htdemucs-4s.bin"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "..\..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; DestName: "THIRD_PARTY_NOTICES.txt"; Flags: ignoreversion

[Icons]
Name: "{group}\Timbra"; Filename: "{app}\Timbra.exe"
Name: "{autodesktop}\Timbra"; Filename: "{app}\Timbra.exe"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"

[Run]
Filename: "{app}\Timbra.exe"; Description: "Open Timbra"; Flags: nowait postinstall skipifsilent
