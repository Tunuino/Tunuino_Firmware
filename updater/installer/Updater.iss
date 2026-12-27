#define MyAppName "Tunuino Firmware Updater"
#define MyAppVersion "0.1.1"
[Setup]
AppId={{BB81B958-3BBA-4C04-A755-6C9187B7D78F}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher=Tunuino
DefaultDirName={localappdata}\Programs\Tunuino Firmware Updater
DefaultGroupName=Tunuino Firmware Updater
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\out
OutputBaseFilename=Tunuino-Firmware-Updater-Setup-{#MyAppVersion}
SetupIconFile=..\assets\tunuino.ico
UninstallDisplayIcon={app}\TunuinoFirmwareUpdater.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
[Files]
Source: "..\dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{group}\Tunuino Firmware Updater"; Filename: "{app}\TunuinoFirmwareUpdater.exe"
Name: "{autodesktop}\Tunuino Firmware Updater"; Filename: "{app}\TunuinoFirmwareUpdater.exe"; Tasks: desktopicon
[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked
[Run]
Filename: "{app}\TunuinoFirmwareUpdater.exe"; Description: "Launch Firmware Updater"; Flags: nowait postinstall skipifsilent
