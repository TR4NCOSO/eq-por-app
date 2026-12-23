param([string]$ExecutableName='EQ.exe')
$ErrorActionPreference='Stop'
if($ExecutableName -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]*\.exe$'){throw 'ExecutableName must be a simple .exe filename'}
$root=Split-Path $PSScriptRoot -Parent
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$vs){throw 'MSVC C++ tools not installed'}
$vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
Push-Location $root
try {
 New-Item -ItemType Directory -Force build | Out-Null
 $editionFlag=''
 if($ExecutableName -ieq 'EQ-Por-App.exe'){$editionFlag='/d EQ_BY_APP'}
 $resource='call "'+$vc+'" >nul && rc /nologo '+$editionFlag+' /fo build\version.res src\version.rc'
 & cmd.exe /d /s /c $resource
 if($LASTEXITCODE){throw 'Version resource build failed'}
 $command='call "'+$vc+'" >nul && cl /nologo /std:c++17 /O2 /EHsc /utf-8 /W4 /DUNICODE /D_UNICODE /DNOMINMAX src\main.cpp src\audio.cpp src\telemetry.cpp src\profiles.cpp build\version.res /Fe:build\'+$ExecutableName+' /Fo:build\ /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib ole32.lib uuid.lib propsys.lib cfgmgr32.lib avrt.lib d2d1.lib dwrite.lib comdlg32.lib comctl32.lib setupapi.lib hid.lib wlanapi.lib shell32.lib version.lib taskschd.lib oleaut32.lib'
 $applicationCommand=$command
 if($ExecutableName -ieq 'EQ-Por-App.exe'){$command=$command.Replace('/DUNICODE','/DEQ_BY_APP /DUNICODE')}
 & cmd.exe /d /s /c $command
 if($LASTEXITCODE){throw 'Application build failed'}
 $command='call "'+$vc+'" >nul && cl /nologo /std:c++17 /O2 /EHsc /utf-8 /W4 /DNOMINMAX tests\dsp_test.cpp /Fe:build\dsp_test.exe /Fo:build\'
 & cmd.exe /d /s /c $command
 if($LASTEXITCODE){throw 'DSP test build failed'}
 & .\build\dsp_test.exe
 if($LASTEXITCODE){throw 'DSP test failed'}
 $command='call "'+$vc+'" >nul && cl /nologo /std:c++17 /O2 /EHsc /utf-8 /W4 tests\native_cable_test.cpp /Fe:build\native_cable_test.exe /Fo:build\'
 & cmd.exe /d /s /c $command
 if($LASTEXITCODE){throw 'Native cable PCM test build failed'}
 & .\build\native_cable_test.exe
 if($LASTEXITCODE){throw 'Native cable PCM test failed'}
 $command='call "'+$vc+'" >nul && cl /nologo /std:c++17 /O2 /EHsc /utf-8 /W4 /DNOMINMAX tests\mic_fx_test.cpp /Fe:build\mic_fx_test.exe /Fo:build\'
 & cmd.exe /d /s /c $command
 if($LASTEXITCODE){throw 'Microphone effects test build failed'}
 & .\build\mic_fx_test.exe
 if($LASTEXITCODE){throw 'Microphone effects test failed'}
 $command='call "'+$vc+'" >nul && cl /nologo /std:c++17 /O2 /EHsc /utf-8 /W4 /DNOMINMAX tests\telemetry_test.cpp src\telemetry.cpp /Fe:build\telemetry_test.exe /Fo:build\ setupapi.lib hid.lib wlanapi.lib'
 & cmd.exe /d /s /c $command
 if($LASTEXITCODE){throw 'Telemetry test build failed'}
 & .\build\telemetry_test.exe
 if($LASTEXITCODE){throw 'Telemetry test failed'}
 $command='call "'+$vc+'" >nul && cl /nologo /std:c++17 /O2 /EHsc /utf-8 /W4 /DNOMINMAX tests\profiles_test.cpp src\profiles.cpp /Fe:build\profiles_test.exe /Fo:build\'
 & cmd.exe /d /s /c $command
 if($LASTEXITCODE){throw 'Preset test build failed'}
 & .\build\profiles_test.exe
 if($LASTEXITCODE){throw 'Preset test failed'}
 Start-Process -FilePath (Join-Path $root ('build\'+$ExecutableName)) -ArgumentList '--selftest-scenes' -Wait -WindowStyle Hidden -PassThru | ForEach-Object {if($_.ExitCode){throw 'Scene self-test failed'}}
 $editorCommand=$applicationCommand.Replace('/Fe:build\'+$ExecutableName,'/Fe:build\editor_test.exe').Replace('/DUNICODE','/DEQ_EDITOR_SELFTEST /DUNICODE')
 & cmd.exe /d /s /c $editorCommand
 if($LASTEXITCODE){throw 'Editor test build failed'}
 $editorTest=Start-Process -FilePath (Join-Path $root 'build\editor_test.exe') -ArgumentList '--selftest-editor' -WindowStyle Hidden -PassThru
 if(!$editorTest.WaitForExit(20000)){
  $expectedImage=[System.IO.Path]::GetFullPath((Join-Path $root 'build\editor_test.exe'))
  if($editorTest.MainModule.FileName -eq $expectedImage){$editorTest.Kill()}
  throw 'Editor self-test timed out after 20 seconds'
 }
 if($editorTest.ExitCode){throw 'Editor self-test failed; see validation/editor-selftest.txt'}
} finally {Pop-Location}


