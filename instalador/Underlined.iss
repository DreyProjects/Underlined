; Instalador de Underlined para Inno Setup 6.
; Se compila con empaquetar.ps1, o abriéndolo en Inno Setup y pulsando Compile.
; La versión se toma del propio Underlined.exe, que debe estar en la carpeta del proyecto.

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
es.ReaderGroup=Lector de subrayados:
en.ReaderGroup=Highlight reader:
es.InstallReader=Instalar pdfannots, necesario para leer los PDF (usa internet)
en.InstallReader=Install pdfannots, required to read PDFs (uses the internet)
es.InstallingReader=Instalando pdfannots…
en.InstallingReader=Installing pdfannots…
es.ReaderMissing=Falta pdfannots, que Underlined necesita para leer los PDF:%n%n1. Instala Python desde python.org.%n2. En PowerShell, escribe: pip install pdfannots
en.ReaderMissing=pdfannots is missing, and Underlined needs it to read PDFs:%n%n1. Install Python from python.org.%n2. In PowerShell, type: pip install pdfannots
es.DeleteData=¿Quieres borrar también tus preferencias y la lista de libros recientes?%n%nTus PDF no se tocan.
en.DeleteData=Do you also want to delete your preferences and the recent books list?%n%nYour PDFs are not touched.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "reader"; Description: "{cm:InstallReader}"; GroupDescription: "{cm:ReaderGroup}"; Check: CanInstallReader

[Files]
Source: "{#Exe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Name}.exe"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Name}.exe"; Tasks: desktopicon

[Run]
Filename: "{code:PythonPath}"; Parameters: "-m pip install --no-input --disable-pip-version-check pdfannots"; StatusMsg: "{cm:InstallingReader}"; Flags: runhidden; Tasks: reader
Filename: "{app}\{#Name}.exe"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent

[Code]
{ Busca Archivo dentro de cada subcarpeta de Raiz, como hace la propia app. }
function FindInSubfolders(const Root, FileName: String): String;
var
  Rec: TFindRec;
begin
  Result := '';
  if FindFirst(Root + '\*', Rec) then
  try
    repeat
      if (Rec.Name <> '.') and (Rec.Name <> '..') and FileExists(Root + '\' + Rec.Name + '\' + FileName) then
        Result := Root + '\' + Rec.Name + '\' + FileName;
    until (Result <> '') or not FindNext(Rec);
  finally
    FindClose(Rec);
  end;
end;

function FindUserFile(const FileName: String): String;
begin
  Result := FindInSubfolders(ExpandConstant('{localappdata}\Python'), FileName);
  if Result = '' then
    Result := FindInSubfolders(ExpandConstant('{localappdata}\Programs\Python'), FileName);
end;

function ReaderInstalled: Boolean;
begin
  Result := (FileSearch('pdfannots.exe', GetEnv('PATH')) <> '') or (FindUserFile('Scripts\pdfannots.exe') <> '');
end;

function PythonPath(Param: String): String;
begin
  Result := FindUserFile('python.exe');
  if Result = '' then
  begin
    Result := FileSearch('python.exe', GetEnv('PATH'));
    { El python.exe de WindowsApps puede ser solo un acceso a la Microsoft Store. }
    if Pos('\windowsapps\', Lowercase(Result)) > 0 then
      Result := '';
  end;
end;

function CanInstallReader: Boolean;
begin
  Result := not ReaderInstalled and (PythonPath('') <> '');
end;

{ Si al terminar sigue faltando pdfannots, explica cómo instalarlo. }
procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and not ReaderInstalled then
    WizardForm.FinishedLabel.Caption := CustomMessage('ReaderMissing');
end;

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
