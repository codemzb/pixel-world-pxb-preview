; package.iss - Inno Setup 6 installer script for PXB Preview.
; Invoked via scripts\package_windows.ps1 with absolute /D defines.
; Version comes from src\app\i18n.h (kAppVersion); file-association contract
; values come from src\core\pxb_reg_contract.h.

#ifndef AppVersion
  #define AppVersion "0.0.1"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\windows\pxb-preview-0.0.1-win64"
#endif
#ifndef AssetsDir
  #define AssetsDir "..\..\assets"
#endif
#ifndef ProjectRoot
  #define ProjectRoot "..\.."
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist\windows"
#endif
#ifndef OutputBaseFilename
  #define OutputBaseFilename "pxb-preview-" + AppVersion + "-win64-setup"
#endif

; File-association contract defaults (must match src\core\pxb_reg_contract.h).
#ifndef PxbProgId
  #define PxbProgId "PxbPreview.pxbfile"
#endif
#ifndef PxbClsid
  #define PxbClsid "{A1B2C3D4-0001-4E5F-8A9B-112233445566}"
#endif
#ifndef PxbShellexKey
  #define PxbShellexKey "{E357FCCD-A995-4576-B01F-234630154E96}"
#endif

; Inno Setup doubles opening '{' to emit literal braces inside [Registry].
#define PxbClsidEsc StringChange(PxbClsid, "{", "{{")
#define PxbShellexKeyEsc StringChange(PxbShellexKey, "{", "{{")

[Setup]
AppId={{9F6E8B42-3C14-4A7D-8E51-6D2F1C8A0B39}
AppName=PXB Preview
AppVersion={#AppVersion}
AppPublisher=pxb
AppPublisherURL=https://px.mzb.one
AppSupportURL=https://px.mzb.one
VersionInfoVersion={#AppVersion}.0
VersionInfoDescription=PXB pixel-art previewer
VersionInfoCopyright=(c) mzb.one
VersionInfoCompany=pxb
DefaultDirName={autopf}\PxbPreview
DefaultGroupName=PXB Preview
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
ChangesAssociations=yes
CloseApplications=yes
; Intentionally deletes stale per-user .pxb UserChoice override on install.
UsedUserAreasWarning=no
WizardStyle=modern
ShowLanguageDialog=auto
SetupIconFile={#AssetsDir}\icon.ico
UninstallDisplayIcon={app}\pxb-preview.exe
Compression=lzma2/ultra64
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}

[Languages]
Name: "zh_CN"; MessagesFile: "compiler:Default.isl,ChineseSimplified.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
zh_CN.AdditionalIcons=附加图标：
zh_CN.CreateDesktopIcon=创建桌面快捷方式(&D)
zh_CN.LaunchApp=运行 PXB Preview
en.AdditionalIcons=Additional shortcuts:
en.CreateDesktopIcon=Create a &desktop shortcut
en.LaunchApp=Launch PXB Preview

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\pxb-preview.exe"; DestDir: "{app}"; Flags: ignoreversion
#if FileExists(SourceDir + "\SDL3.dll")
Source: "{#SourceDir}\SDL3.dll"; DestDir: "{app}"; Flags: ignoreversion
#endif
#if FileExists(SourceDir + "\libwinpthread-1.dll")
Source: "{#SourceDir}\libwinpthread-1.dll"; DestDir: "{app}"; Flags: ignoreversion
#endif
Source: "{#SourceDir}\PxbThumbnailHandler.dll"; DestDir: "{app}"; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete
#if FileExists(ProjectRoot + "\README.md")
Source: "{#ProjectRoot}\README.md"; DestDir: "{app}"; Flags: ignoreversion
#endif

[Icons]
Name: "{autoprograms}\PXB Preview"; Filename: "{app}\pxb-preview.exe"
Name: "{autodesktop}\PXB Preview"; Filename: "{app}\pxb-preview.exe"; Tasks: desktopicon

[Registry]
; Double-click association (64-bit HKLM). .pxb itself is cleaned up in [Code]
; only if it still points at our ProgID.
Root: HKLM; Subkey: "Software\Classes\.pxb"; ValueType: string; ValueName: ""; ValueData: "{#PxbProgId}"
Root: HKLM; Subkey: "Software\Classes\{#PxbProgId}"; ValueType: string; ValueName: ""; ValueData: "PXB Pixel Art"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\{#PxbProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\pxb-preview.exe,0"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\{#PxbProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\pxb-preview.exe"" ""%1"""; Flags: uninsdeletekey

; Thumbnail handler shellex hooks (CLSID registered via regserver 64bit above).
Root: HKLM; Subkey: "Software\Classes\SystemFileAssociations\.pxb\shellex\{#PxbShellexKeyEsc}"; ValueType: string; ValueName: ""; ValueData: "{#PxbClsidEsc}"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\{#PxbProgId}\shellex\{#PxbShellexKeyEsc}"; ValueType: string; ValueName: ""; ValueData: "{#PxbClsidEsc}"; Flags: uninsdeletekey

; Clear stale per-user UserChoice override (would silently beat ProgID).
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.pxb\UserChoice"; Flags: deletekey dontcreatekey

[Run]
Filename: "{app}\pxb-preview.exe"; Description: "{cm:LaunchApp}"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  CurProgId: string;
begin
  if CurUninstallStep = usUninstall then
  begin
    if RegQueryStringValue(HKLM64, 'Software\Classes\.pxb', '', CurProgId) and
       (CurProgId = '{#PxbProgId}') then
      RegDeleteKeyIncludingSubkeys(HKLM64, 'Software\Classes\.pxb');
    RegDeleteKeyIncludingSubkeys(HKCU,
      'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.pxb\UserChoice');
  end;
end;
