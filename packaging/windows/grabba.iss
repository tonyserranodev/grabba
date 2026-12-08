#define AppName "Grabba"
#define AppVersion GetEnv("GRABBA_VERSION")
#if AppVersion == ""
  #error GRABBA_VERSION is not set
#endif

[Setup]
AppId={{4417084E-E290-46FA-B72D-A595814AAEDB}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
VersionInfoVersion={#AppVersion}
AppPublisher=Grabba
AppPublisherURL=https://github.com/tonyserranodev/grabba
AppSupportURL=https://github.com/tonyserranodev/grabba/issues
DefaultDirName={localappdata}\Programs\Grabba
DefaultGroupName=Grabba
DisableProgramGroupPage=yes
DisableDirPage=yes
PrivilegesRequired=lowest
OutputDir=..\..\dist\installer
OutputBaseFilename=Grabba-Setup-{#AppVersion}
SetupIconFile=grabba.ico
UninstallDisplayIcon={app}\grabba.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
CloseApplicationsFilter=grabba.exe
LicenseFile=..\..\LICENSE

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "..\..\dist\grabba\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\Grabba"; Filename: "{app}\grabba.exe"; WorkingDir: "{app}"
Name: "{userdesktop}\Grabba"; Filename: "{app}\grabba.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\grabba.exe"; Description: "Run Grabba"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
