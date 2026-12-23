#ifndef AppVersion
  #error AppVersion deve ser fornecida pelo script de empacotamento.
#endif
#ifndef PayloadDir
  #error PayloadDir deve ser fornecido pelo script de empacotamento.
#endif

[Setup]
AppId={{75B7F234-E23C-4BD8-BF72-BD759376C2CC}
AppName=EQ Por App
AppVersion={#AppVersion}
AppPublisher=EQ Por App
VersionInfoVersion={#AppVersion}.0
DefaultDirName={autopf}\EQ Por App
UsePreviousAppDir=yes
DefaultGroupName=EQ Por App
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.20348
WizardStyle=modern
OutputDir=..\dist
OutputBaseFilename=EQ-Por-App-{#AppVersion}-Setup-x64
Compression=lzma2
SolidCompression=yes
SetupLogging=yes
SetupMutex=EQPorAppInstaller
UninstallLogging=yes
UninstallDisplayIcon={app}\EQ-Por-App.exe
CloseApplications=yes
RestartApplications=no
InfoBeforeFile=LEIA-ANTES-DE-INSTALAR.txt

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "Criar atalho na Área de Trabalho"; Flags: unchecked

[Files]
Source: "{#PayloadDir}\eq-audio-state.exe"; Flags: dontcopy
Source: "{#PayloadDir}\EQ-Por-App.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\eq-audio-state.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "LEIA-ANTES-DE-INSTALAR.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\EQ Por App"; Filename: "{app}\EQ-Por-App.exe"; WorkingDir: "{app}"
Name: "{group}\Ajuda de instalação e Controle Inteligente"; Filename: "{app}\LEIA-ANTES-DE-INSTALAR.txt"
Name: "{group}\Restaurar áudio anterior ao EQ"; Filename: "{app}\eq-audio-state.exe"; Parameters: "--restore-dialog ""{app}\state\audio-before.ini"""
Name: "{group}\Remover EQ Por App"; Filename: "{uninstallexe}"
Name: "{autodesktop}\EQ Por App"; Filename: "{app}\EQ-Por-App.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\EQ-Por-App.exe"; Description: "Abrir EQ Por App"; Flags: nowait postinstall skipifsilent runasoriginaluser; Check: CanLaunch

[Code]
#include "recovery-task.iss"

var
  InstallFailed, RecoveryFailed, RestoreOnUninstall, PreserveBackup: Boolean;
  SecurityPage: TOutputMsgMemoWizardPage;

function StatePath: String;
begin
  Result := ExpandConstant('{app}\state\audio-before.ini');
end;

function AudioCommand(const Operation: String; Temporary: Boolean): Integer;
var
  Helper, Arguments: String;
begin
  if Temporary then Helper := ExpandConstant('{tmp}\eq-audio-state.exe')
  else Helper := ExpandConstant('{app}\eq-audio-state.exe');
  Arguments := Operation + ' "' + StatePath + '"';
  if not Exec(Helper, Arguments, '', SW_HIDE, ewWaitUntilTerminated, Result) then Result := -1;
  Log('Audio ' + Operation + ' resultado=' + IntToStr(Result));
end;

function SessionCommand(const Operation: String; Temporary: Boolean): Integer;
var
  Helper: String;
begin
  if Temporary then Helper := ExpandConstant('{tmp}\eq-audio-state.exe')
  else Helper := ExpandConstant('{app}\eq-audio-state.exe');
  if not ExecAsOriginalUser(Helper, Operation + ' "' + ExpandConstant('{app}\EQ-Por-App.exe') + '"',
      '', SW_HIDE, ewWaitUntilTerminated, Result) then Result := -1;
  Log('Sessão ' + Operation + ' resultado=' + IntToStr(Result));
end;

function CheckRecoveryAccess: Integer;
begin
  if not ExecAsOriginalUser(ExpandConstant('{app}\EQ-Por-App.exe'), '--check-recovery', '', SW_HIDE, ewWaitUntilTerminated, Result) then Result := -1;
  Log('Recuperação: acesso da conta confirmado com código ' + IntToStr(Result));
end;

procedure InitializeWizard;
var
  Status: Cardinal;
  Description: String;
begin
  Description := 'Esta versão do EQ e seu instalador ainda não têm assinatura digital de editor reconhecido. O Controle Inteligente pode bloquear a execução por falta de confiança no arquivo.'#13#10#13#10 +
    'Para enviar a mixagem a outro aplicativo, instale o VB-CABLE separadamente pelo site oficial https://vb-audio.com/Cable/ e consulte o guia de configuração.'#13#10#13#10 +
    'A instalação salva uma cópia da última sessão do EQ e preserva as cenas e os presets. A versão nova abre essa sessão. Os padrões de reprodução e microfone desta conta serão salvos para restauração na remoção.'#13#10#13#10 +
    'O EQ autoriza sua conta a acionar uma tarefa do Windows que reinicia o serviço Áudio do Windows quando vários dispositivos falham ao mesmo tempo. A tarefa é removida ao desinstalar o EQ.';
  if RegQueryDWordValue(HKLM64, 'SYSTEM\CurrentControlSet\Control\CI\Policy', 'VerifiedAndReputablePolicyState', Status) and (Status = 1) then
    Description := 'O Windows informa que o Controle Inteligente está ATIVADO.'#13#10#13#10 + Description;
  SecurityPage := CreateOutputMsgMemoPage(wpWelcome, 'Controle Inteligente e cabo virtual',
    'Leia as instruções antes de prosseguir', '', Description);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Code: Integer;
  StartupValue, PreviousDir: String;
begin
  Result := '';
  if RegQueryStringValue(HKA, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{75B7F234-E23C-4BD8-BF72-BD759376C2CC}_is1', 'InstallLocation', PreviousDir) and
    (PreviousDir <> '') and FileExists(AddBackslash(PreviousDir) + 'EQ-Por-App.exe') and
    (CompareText(RemoveBackslashUnlessRoot(PreviousDir), RemoveBackslashUnlessRoot(ExpandConstant('{app}'))) <> 0) then begin
    Result := 'Atualize o EQ na pasta da instalação anterior: ' + PreviousDir;
    exit;
  end;
  ExtractTemporaryFile('eq-audio-state.exe');
  Code := SessionCommand('--prepare-upgrade', True);
  if Code <> 0 then begin
    if Code = 41 then Result := 'Não foi possível encerrar o EQ e confirmar o backup. Feche eventuais janelas de edição ou carregamento no EQ e execute o instalador novamente.'
    else Result := 'Não foi possível fazer a cópia da sessão do EQ (código ' + IntToStr(Code) + '). Inicie o instalador pela conta que usa o EQ.';
    exit;
  end;
  if not ForceDirectories(ExpandConstant('{app}\state')) then begin
    Result := 'Não foi possível criar a pasta do backup de áudio.';
    exit;
  end;
  Code := AudioCommand('--snapshot', True);
  if Code <> 0 then
    Result := 'Não foi possível salvar os padrões de áudio (código ' + IntToStr(Code) + '). Use a mesma conta da instalação anterior. Se o Controle Inteligente bloqueou o auxiliar, leia LEIA-ANTES-DE-INSTALAR.txt.';
  if (Result = '') and (GetIniString('installer', 'startupCaptured', '0', StatePath) <> '1') then begin
    StartupValue := '';
    RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'EQPorApp', StartupValue);
    if (not SetIniString('installer', 'startupValue', 'command=' + StartupValue, StatePath)) or
       (not SetIniString('installer', 'startupCaptured', '1', StatePath)) then
      Result := 'Não foi possível registrar a configuração anterior de inicialização do EQ.';
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  if CurStep <> ssPostInstall then exit;
  Code := SessionCommand('--finish-upgrade', False);
  if Code <> 0 then begin
    InstallFailed := True;
    SuppressibleMsgBox('A versão nova foi copiada, mas a troca da cópia portátil anterior ficou incompleta (código ' + IntToStr(Code) + '). Feche as cópias do EQ e execute o instalador novamente. O backup da sessão foi preservado.', mbError, MB_OK, IDOK);
  end;
  if (not InstallFailed) and IsAdminInstallMode then begin
    Code := 1;
    if ConfigureRecoveryTask(True, GetIniString('snapshot', 'sid', '', StatePath)) then Code := CheckRecoveryAccess;
    if Code <> 0 then begin
      RecoveryFailed := True;
      SuppressibleMsgBox('O EQ foi instalado. A recuperação automática do serviço de áudio ficou indisponível (código ' + IntToStr(Code) + '). Verifique o Agendador de Tarefas do Windows e execute o instalador novamente na conta que usa o EQ.', mbError, MB_OK, IDOK);
    end;
  end;
end;

function CanLaunch: Boolean;
begin
  Result := not InstallFailed;
end;

function GetCustomSetupExitCode: Integer;
begin
  if InstallFailed or RecoveryFailed then Result := 1 else Result := 0;
end;

function InitializeUninstall: Boolean;
var
  Answer: Integer;
begin
  Result := False;
  RestoreOnUninstall := False;
  PreserveBackup := True;
  if not UninstallSilent then begin
    Answer := MsgBox('Remover o EQ e restaurar os dispositivos padrão de reprodução e microfone salvos antes da primeira instalação?'#13#10#13#10 +
      'Feche o EQ e reconecte os dispositivos anteriores. Sim restaura os padrões. Não preserva os padrões atuais e mantém o backup. Cenas, presets, rotas por aplicativo e configurações de segurança são preservados.', mbConfirmation, MB_YESNOCANCEL);
    if Answer = IDCANCEL then exit;
    RestoreOnUninstall := Answer = IDYES;
  end else
    RestoreOnUninstall := ExpandConstant('{param:RESTOREAUDIO|0}') = '1';
  Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
  StartupValue: String;
begin
  if (CurUninstallStep = usUninstall) and RestoreOnUninstall then begin
    Code := AudioCommand('--restore', False);
    if Code <> 0 then begin
      SuppressibleMsgBox('A restauração de áudio ficou incompleta (código ' + IntToStr(Code) + '). Reconecte os dispositivos anteriores e execute com a mesma conta que instalou. A remoção foi interrompida para permitir nova tentativa.', mbError, MB_OK, IDOK);
      Abort;
    end;
    PreserveBackup := False;
  end;
  if CurUninstallStep = usUninstall then begin
    if IsAdminInstallMode then begin
      if not ConfigureRecoveryTask(False, '') then begin
        SuppressibleMsgBox('Não foi possível remover a tarefa de recuperação do áudio. A desinstalação foi interrompida para permitir nova tentativa.', mbError, MB_OK, IDOK);
        Abort;
      end;
    end;
    if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'EQPorApp', StartupValue) then
      if CompareText(StartupValue, '"' + ExpandConstant('{app}\EQ-Por-App.exe') + '"') = 0 then begin
        StartupValue := GetIniString('installer', 'startupValue', '', StatePath);
        if Pos('command=', StartupValue) = 1 then
          StartupValue := Copy(StartupValue, 9, Length(StartupValue))
        else StartupValue := '';
        if (Length(StartupValue) >= 2) and (StartupValue[1] = '"') and (StartupValue[Length(StartupValue)] = '"') then
          if not FileExists(Copy(StartupValue, 2, Length(StartupValue) - 2)) then StartupValue := '';
        if StartupValue <> '' then
          RegWriteStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'EQPorApp', StartupValue)
        else
          RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'EQPorApp');
      end;
  end;
  if (CurUninstallStep = usPostUninstall) and (not PreserveBackup) then begin
    DeleteFile(StatePath);
    RemoveDir(ExpandConstant('{app}\state'));
    RemoveDir(ExpandConstant('{app}'));
  end;
end;
