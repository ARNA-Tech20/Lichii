; Arnix Windows installer (Inno Setup 6). Built by release-binaries.yml from the release bin folder.
; Installs per user (no admin), so the built-in updater can replace files in place. Saves, keys,
; settings and shader caches live in %APPDATA%\arnix (moved there from %APPDATA%\lichii on first start)
; and are never touched, so they survive
; updates and uninstalling.

#ifndef SourceDir
  #error Pass /DSourceDir=<folder with arnix.exe>
#endif
#ifndef RepoDir
  #error Pass /DRepoDir=<repository root>
#endif
#ifndef AppVersion
  #define AppVersion "0"
#endif

[Setup]
AppId={{EFC3962E-CB52-44C8-9546-CC4C7957C830}
AppName=Arnix
AppVersion={#AppVersion}
AppVerName=Arnix build {#AppVersion}
AppPublisher=ARNA-Tech20
AppPublisherURL=https://github.com/ARNA-Tech20/Lichii
AppSupportURL=https://github.com/ARNA-Tech20/Lichii/issues
AppUpdatesURL=https://github.com/ARNA-Tech20/Lichii/releases
DefaultDirName={localappdata}\Programs\Arnix
DefaultGroupName=Arnix
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=arnix-setup-windows-x86_64
SetupIconFile={#RepoDir}\dist\lichii.ico
UninstallDisplayIcon={app}\arnix.exe
LicenseFile={#RepoDir}\LICENSE.txt
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; Programs from builds before the rename to arnix.exe.
Type: files; Name: "{app}\lichii.exe"
Type: files; Name: "{app}\lichii-updater.exe"

[Icons]
Name: "{autoprograms}\Arnix"; Filename: "{app}\arnix.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Arnix"; Filename: "{app}\arnix.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; The Visual C++ runtime needs admin rights: Windows asks only when it is missing.
Filename: "{app}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; \
  StatusMsg: "Installing the Microsoft Visual C++ runtime..."; Flags: shellexec waituntilterminated skipifdoesntexist; \
  Check: NeedsVCRuntime; Verb: runas
Filename: "{app}\arnix.exe"; Description: "{cm:LaunchProgram,Arnix}"; Flags: nowait postinstall skipifsilent

[Code]
function NeedsVCRuntime: Boolean;
var
  Installed: Cardinal;
begin
  Result := not (RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64',
                                    'Installed', Installed) and (Installed = 1));
end;
