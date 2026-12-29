; Instalador de Underlined para Inno Setup 6.
; Se compila con empaquetar.ps1, o abriéndolo en Inno Setup y pulsando Compile.
; Necesita en la carpeta del proyecto Underlined.exe, de donde toma la versión, y la carpeta "lector",
; que crea preparar_lector.py.

#define Name "Underlined"
#define Publisher "DreyProjects"
#define Url "https://github.com/DreyProjects/Underlined"
#define Exe "..\Underlined.exe"
#define Version GetStringFileInfo(Exe, "ProductVersion")

[Setup]
; No cambies AppId: es lo que permite que una versión nueva actualice a la anterior.
AppId={{6E0B4B0C-2C6B-4F0E-9A54-6D1C3B7E8F21}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
AppPublisher={#Publisher}
AppPublisherURL={#Url}
AppSupportURL={#Url}/issues
AppUpdatesURL={#Url}/releases
; Se instala solo para el usuario actual, sin pedir permisos de administrador.
PrivilegesRequired=lowest
DefaultDirName={autopf}\{#Name}
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir=..\publicar
OutputBaseFilename={#Name}-{#Version}-instalador
UninstallDisplayIcon={app}\{#Name}.exe
VersionInfoVersion={#Version}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
es.DeleteData=¿Quieres borrar también tus preferencias y la lista de libros recientes?%n%nTus PDF no se tocan.
en.DeleteData=Do you also want to delete your preferences and the recent books list?%n%nYour PDFs are not touched.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; Al actualizar, quita el lector anterior para no mezclar archivos de dos versiones.
Type: filesandordirs; Name: "{app}\lector"

[Files]
Source: "{#Exe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\lector\*"; DestDir: "{app}\lector"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Name}.exe"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Name}.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\{#Name}.exe"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; La app puede haber actualizado pdfannots, con archivos que el instalador no conoce.
Type: filesandordirs; Name: "{app}\lector"

[Code]
{ Las preferencias solo se borran si el usuario lo confirma. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Folder: String;
begin
  Folder := ExpandConstant('{localappdata}\{#Name}');
  if (CurUninstallStep = usPostUninstall) and DirExists(Folder) then
    if SuppressibleMsgBox(CustomMessage('DeleteData'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES then
    begin
      DeleteFile(Folder + '\settings.ini');
      DeleteFile(Folder + '\recents.txt');
      RemoveDir(Folder);
    end;
end;
