param(
    [string]$CompilerPath = '',
    [string]$ExecutablePath = '',
    [switch]$SkipAppBuild,
    [switch]$UseCurrentToolchain
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$header = Get-Content -LiteralPath (Join-Path $root 'src\version.h') -Raw
$version = (@('MAJOR','MINOR','PATCH') | ForEach-Object {
    if ($header -notmatch "(?m)^#define EQ_${_}_VERSION ([0-9]+)\s*$") { throw 'Invalid version header' }
    $Matches[1]
}) -join '.'
$payload = Join-Path $root ".task-runs\installer\payload-$version"
New-Item -ItemType Directory -Force -Path $payload | Out-Null
if (!$CompilerPath) {
    $compiler = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($compiler) {
        $CompilerPath = $compiler.Source
    } else {
        $CompilerPath = @(
            (Join-Path $root '.task-runs\installer\inno\ISCC.exe')
            (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe')
            (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 7\ISCC.exe')
        ) | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    }
}
if (!$CompilerPath -or !(Test-Path -LiteralPath $CompilerPath -PathType Leaf)) { throw 'Provide -CompilerPath pointing to Inno Setup ISCC.exe' }
if (!$SkipAppBuild) { & (Join-Path $PSScriptRoot 'build.ps1') -ExecutableName 'EQ-Por-App.exe' }
$application = $ExecutablePath
if (!$application) { $application = Join-Path $root 'build\EQ-Por-App.exe' }
if ((Get-Item -LiteralPath $application).VersionInfo.ProductVersion -ne $version) { throw 'Build version mismatch' }
if ([IO.Path]::GetFullPath($application) -ne (Join-Path $payload 'EQ-Por-App.exe')) {
    Copy-Item -LiteralPath $application -Destination (Join-Path $payload 'EQ-Por-App.exe') -Force
}

Push-Location $root
try {
    $helper = Join-Path $payload 'eq-audio-state.exe'
    if ($UseCurrentToolchain) {
        & rc.exe /nologo /d EQ_BY_APP /fo .task-runs\installer\helper-version.res src\version.rc
        if ($LASTEXITCODE) { throw 'Audio state helper resource compilation failed' }
        & cl.exe /nologo /std:c++17 /MT /O2 /EHsc /utf-8 /W4 /DUNICODE /D_UNICODE /DNOMINMAX installer\audio-state.cpp .task-runs\installer\helper-version.res "/Fe:$helper" /Fo:.task-runs\installer\audio-state.obj /link ole32.lib uuid.lib advapi32.lib user32.lib shell32.lib version.lib oleacc.lib oleaut32.lib
    } else {
        $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if (!$vs) { throw 'MSVC x64 tools not found' }
        $vc = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
        $resourceCommand = 'call "' + $vc + '" >nul && rc /nologo /d EQ_BY_APP /fo .task-runs\installer\helper-version.res src\version.rc'
        & cmd.exe /d /s /c $resourceCommand
        if ($LASTEXITCODE) { throw 'Audio state helper resource compilation failed' }
        $command = 'call "' + $vc + '" >nul && cl /nologo /std:c++17 /MT /O2 /EHsc /utf-8 /W4 /DUNICODE /D_UNICODE /DNOMINMAX installer\audio-state.cpp .task-runs\installer\helper-version.res /Fe:"' + $helper + '" /Fo:.task-runs\installer\audio-state.obj /link ole32.lib uuid.lib advapi32.lib user32.lib shell32.lib version.lib oleacc.lib oleaut32.lib'
        & cmd.exe /d /s /c $command
    }
    if ($LASTEXITCODE) { throw 'Audio state helper compilation failed' }
    & $CompilerPath "/DAppVersion=$version" "/DPayloadDir=$payload" (Join-Path $root 'installer\eq-setup.iss')
    if ($LASTEXITCODE) { throw 'Inno Setup compilation failed' }
} finally { Pop-Location }

$setup = Join-Path $root "dist\EQ-Por-App-$version-Setup-x64.exe"
if ((Get-Item -LiteralPath $setup).VersionInfo.ProductVersion.Trim() -ne $version) { throw 'Installer version mismatch' }
$help = Join-Path $root 'dist\LEIA-ANTES-DE-INSTALAR.txt'
Copy-Item -LiteralPath (Join-Path $root 'installer\LEIA-ANTES-DE-INSTALAR.txt') -Destination $help -Force
$bundle = Join-Path $root "dist\EQ-Por-App-$version-Completo-x64.zip"
$license = Join-Path $root 'LICENSE'
Compress-Archive -LiteralPath $setup,$help,$license -DestinationPath $bundle -Force
Get-FileHash -LiteralPath $setup,$bundle -Algorithm SHA256 | Select-Object @{Name='File'; Expression={ Split-Path $_.Path -Leaf }}, Hash |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root "dist\EQ-Por-App-$version-SHA256.json") -Encoding utf8
Write-Output $setup
Write-Output $bundle
