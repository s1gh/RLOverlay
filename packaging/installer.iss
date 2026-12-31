[Setup]
AppId=RLOverlay
AppName=RLOverlay
AppVersion={#Version}
AppPublisher=s1gh
AppPublisherURL=https://github.com/s1gh/RLOverlay
DefaultDirName={localappdata}\Programs\RLOverlay
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\rloverlay.exe
SetupIconFile=rloverlay.ico
OutputDir={#Output}
OutputBaseFilename=RLOverlay-Setup-x64
Compression=lzma2
SolidCompression=yes
CloseApplications=yes
WizardStyle=modern

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\RLOverlay"; Filename: "{app}\rloverlay.exe"; WorkingDir: "{app}"

Name: "{autoprograms}\RLOverlay Updates"; Filename: "{app}\rloverlay.exe"; Parameters: "--updates"; WorkingDir: "{app}"

[Run]
Filename: "{app}\rloverlay.exe"; Description: "Launch RLOverlay"; Flags: nowait postinstall skipifsilent
Filename: "{app}\rloverlay.exe"; Flags: nowait skipifnotsilent; Check: RestartAfterUpdate

[Code]
function RestartAfterUpdate: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;
