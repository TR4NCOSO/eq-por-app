const
  RecoveryTaskName = 'EQPorApp.AudioRecovery';

function ConfigureRecoveryTask(Install: Boolean; const Sid: String): Boolean;
var
  I, Code: Integer;
  PowerShell, Command: String;
  Output: TExecOutput;
begin
  Result := False;
  PowerShell := ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe');
  if not FileExists(PowerShell) then exit;
  Command := '$ErrorActionPreference=''Stop'';' +
    '$scheduler=New-Object -ComObject ''Schedule.Service''; $scheduler.Connect();' +
    '$folder=$scheduler.GetFolder(''\''); $name=''' + RecoveryTaskName + ''';';
  if Install then begin
    if (Length(Sid) > 100) or ((Pos('S-1-5-21-', Sid) <> 1) and (Pos('S-1-12-1-', Sid) <> 1)) then exit;
    for I := 3 to Length(Sid) do
      if Pos(Sid[I], '0123456789-') = 0 then exit;
    { Only the fixed service restart runs as SYSTEM, with a machine-wide cooldown. }
    Command := Command +
      '$sid=''' + Sid + ''';' +
      '$repair={ $ErrorActionPreference=''Stop''; try {' +
      '$key=[Microsoft.Win32.Registry]::LocalMachine.CreateSubKey(''SOFTWARE\EQPorApp\AudioRecovery'');' +
      '$now=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds(); $last=[long]$key.GetValue(''LastAttempt'',0);' +
      'if($now -ge $last -and $now -lt ($last + 600)){ $key.Dispose(); exit 2 };' +
      '$key.SetValue(''LastAttempt'',$now,[Microsoft.Win32.RegistryValueKind]::QWord); $key.Dispose();' +
      'Restart-Service -Name ''Audiosrv'' -ErrorAction Stop;' +
      'if((Get-Service -Name ''Audiosrv'').Status -ne ''Running''){exit 1}; exit 0;' +
      '} catch { exit 1 }};' +
      '$job=$scheduler.NewTask(0); $job.RegistrationInfo.Description=''EQ Por App: Windows Audio recovery'';' +
      '$job.Settings.Enabled=$false; $job.Settings.AllowDemandStart=$true;' +
      '$job.Settings.DisallowStartIfOnBatteries=$false; $job.Settings.StopIfGoingOnBatteries=$false;' +
      '$job.Settings.MultipleInstances=2; $action=$job.Actions.Create(0);' +
      '$action.WorkingDirectory=[Environment]::SystemDirectory;' +
      '$action.Path=[IO.Path]::Combine($action.WorkingDirectory,''WindowsPowerShell\v1.0\powershell.exe'');' +
      '$action.Arguments=''-NoProfile -NonInteractive -NoLogo -WindowStyle Hidden -Command ''+[char]34+''& {''+$repair.ToString()+''}''+[char]34;' +
      '$acl=''O:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFX;;;''+$sid+'')'';' +
      '$task=$folder.RegisterTaskDefinition($name,$job,54,''SYSTEM'',$null,5,$acl);' +
      '$sd=[System.Security.AccessControl.RawSecurityDescriptor]::new($task.GetSecurityDescriptor(5));' +
      '$ok=$sd.Owner.Value -in @(''S-1-5-18'',''S-1-5-32-544''); $seen=@();' +
      'foreach($ace in $sd.DiscretionaryAcl){' +
      ' $id=$ace.SecurityIdentifier.Value; $seen+=$id;' +
      ' $ok=$ok -and $ace.AceQualifier -eq ''AccessAllowed'' -and ($id -in @(''S-1-5-18'',''S-1-5-32-544'',$sid));' +
      ' if($id -eq $sid){$ok=$ok -and !(($ace.AccessMask -band 0x500D0116)) -and ($ace.AccessMask -band 0x20000020)}' +
      '};' +
      'if(!$ok -or $seen.Count -ne 3 -or $sid -notin $seen -or ''S-1-5-18'' -notin $seen -or ''S-1-5-32-544'' -notin $seen){' +
      ' $folder.DeleteTask($name,0); exit 41 }; $task.Enabled=$true;'
  end else Command := Command +
    'foreach($task in $folder.GetTasks(1)){if($task.Name -eq $name){$folder.DeleteTask($name,0);break}};';
  if not ExecAndCaptureOutput(PowerShell, '-NoProfile -NonInteractive -NoLogo -Command "& {' + Command + '}"', '', SW_SHOWNORMAL,
    ewWaitUntilTerminated, Code, Output) then Code := -1;
  for I := 0 to GetArrayLength(Output.StdErr) - 1 do Log(Output.StdErr[I]);
  Log('Configurar tarefa de recuperação: ' + IntToStr(Code));
  Result := Code = 0;
end;
