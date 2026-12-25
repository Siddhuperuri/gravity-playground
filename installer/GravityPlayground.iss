; Builds GravityPlayground-Setup-win64.exe with Inno Setup 6.3 or newer:
;   cmake --install build --config Release --prefix dist/GravityPlayground
;   ISCC installer\GravityPlayground.iss /DAppVersion=3.0.0

#ifndef AppVersion
  #error Give the version from CMakeLists.txt with /DAppVersion=1.2.3
#endif
#ifndef SourceFolder
  #define SourceFolder "..\dist\GravityPlayground"
#endif

[Setup]
; Never change the id: updates find the installed version by it.
AppId={{8B0C2C62-5B0E-4C39-9D0B-6E2C7A1F4D53}
AppName=Gravity Playground
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\Gravity Playground
DefaultGroupName=Gravity Playground
DisableProgramGroupPage=yes
; For this user only, so that no administrator is needed. The first page offers to install for everyone.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\assets\icon.ico
WizardSmallImageFile=logo-small.bmp
ChangesAssociations=yes
CloseApplications=yes
UninstallDisplayIcon={app}\GravityPlayground.exe
OutputDir=..
OutputBaseFilename=GravityPlayground-Setup-win64

[Tasks]
Name: desktopicon; Description: "Create a &desktop shortcut"
Name: associate; Description: "&Open Gravity Playground scenes with this program"
Name: ffmpeg; Description: "Show the &download page of ffmpeg, a free program that is needed only to make videos"; Flags: unchecked

[Files]
; The uninstaller removes just these, so models that a user has added stay.
Source: "{#SourceFolder}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Gravity Playground"; Filename: "{app}\GravityPlayground.exe"
Name: "{autodesktop}\Gravity Playground"; Filename: "{app}\GravityPlayground.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\GravityPlayground.Scene"; ValueType: string; ValueData: "Gravity Playground scene"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\GravityPlayground.Scene\DefaultIcon"; ValueType: string; ValueData: "{app}\GravityPlayground.exe,0"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\GravityPlayground.Scene\shell\open\command"; ValueType: string; ValueData: """{app}\GravityPlayground.exe"" ""%1"""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.gplay"; ValueType: string; ValueData: "GravityPlayground.Scene"; Flags: uninsdeletevalue uninsdeletekeyifempty; Tasks: associate
; Windows only looks at the last part of a name, so to it scene.gplay.json is a .json file. Taking over every .json
; would be rude: offer the program under Open with, and give files that end in .gplay.json a menu entry of their own.
Root: HKA; Subkey: "Software\Classes\.json\OpenWithProgids"; ValueType: string; ValueName: "GravityPlayground.Scene"; ValueData: ""; Flags: uninsdeletevalue; Tasks: associate
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.json\shell\GravityPlayground"; ValueType: string; ValueData: "Open in Gravity Playground"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.json\shell\GravityPlayground"; ValueType: string; ValueName: "AppliesTo"; ValueData: "System.FileName:~>"".gplay.json"""; Tasks: associate
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.json\shell\GravityPlayground\command"; ValueType: string; ValueData: """{app}\GravityPlayground.exe"" ""%1"""; Tasks: associate

[Run]
Filename: "https://ffmpeg.org/download.html#build-windows"; Flags: shellexec nowait skipifsilent; Tasks: ffmpeg
Filename: "{app}\GravityPlayground.exe"; Description: "Start Gravity Playground"; Flags: nowait postinstall skipifsilent
