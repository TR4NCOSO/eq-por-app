# Compilação e testes

## Compilar o mixer

Para desenvolver, use Windows x64, CMake 3.20 ou posterior, Visual Studio 2022 ou Build Tools com **Desenvolvimento para desktop com C++**, compilador MSVC x64 e Windows SDK. A validação da 0.12.5 usou MSVC 19.44 e Windows SDK 10.0.26100.0.

Em PowerShell, na raiz do código:

```powershell
cmake -S . -B build-cmake -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build-cmake --config Release
ctest --test-dir build-cmake -C Release --output-on-failure
```

O aplicativo está em `build-cmake/Release/EQ-Por-App.exe`. O CMake compila também alvos de comparação e bancada usados nos testes. Use um diretório de build diferente ao trocar o gerador ou a arquitetura.

Para usar Ninja, abra um Developer PowerShell x64 com MSVC, Windows SDK e Ninja disponíveis. Configure `cmake -S . -B build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`. Execute `cmake --build build-ninja` e `ctest --test-dir build-ninja --output-on-failure`. O executável fica em `build-ninja/EQ-Por-App.exe`.

O aplicativo usa bibliotecas do Windows. Compilar o EQ e rodar a suíte automatizada dispensa cabos virtuais.

## O que os testes cobrem

| Teste CTest | Cobertura |
| --- | --- |
| `dsp` | Filtros, matriz de mixagem, limitação e monitoramento com sinais gerados. |
| `native_cable_pcm` | FIFO de PCM em memória, sem carregar driver. |
| `microphone_fx` | Processamento de microfone com sinal sintético. |
| `telemetry` | Interpretação de respostas HID. Os arquivos JSON desta árvore são amostras sintéticas. |
| `scenes` e `app_scenes` | Gravação e releitura de cenas, compatibilidade com formatos anteriores, rotas e associações simuladas. |
| `profiles` | Presets, gravação e preservação de configuração diante de entradas inválidas. |
| `editor` | Controles do editor e aplicação das mudanças no estado da mesa. |

O workflow [Build e testes Windows](../.github/workflows/windows.yml) usa a imagem `windows-2022`. Ele compila e executa os testes em pushes para `main`, pull requests e disparos manuais. A bancada de hardware fica fora da execução padrão. Veja as [validações abertas](PROBLEMAS-CONHECIDOS.md#validações-ainda-abertas-para-a-0125).

## Gerar e verificar o instalador

Instale o [Inno Setup](https://jrsoftware.org/isinfo.php). Depois do build CMake com o gerador Visual Studio, execute:

```powershell
.\tools\build-installer.ps1 -SkipAppBuild `
  -ExecutablePath (Resolve-Path .\build-cmake\Release\EQ-Por-App.exe).Path
```

Se necessário, acrescente `-CompilerPath` com o caminho do `ISCC.exe`. Para o build Ninja, aponte `-ExecutablePath` para o EXE em `build-ninja`. O script compila o auxiliar de áudio e o instalador, lê a versão de `src/version.h` e verifica a versão do executável. O pacote é construído sem baixar o VB-CABLE.

Em `dist/`, ficam `EQ-Por-App-<versão>-Setup-x64.exe`, o ZIP com o instalador, o guia e a licença, e um manifesto `EQ-Por-App-<versão>-SHA256.json`. Para calcular o hash do instalador baixado:

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath .\EQ-Por-App-0.12.5-Setup-x64.exe
```

Compare `Hash` com a entrada do mesmo nome no manifesto disponível junto da release. A versão 0.12.5 dispensa assinatura para compilação local. O status da assinatura de distribuição e a validação do instalador estão nas [notas da versão](RELEASE-0.12.5.md).

## Diagnóstico opcional

Os argumentos `--inventory` e `--telemetry` consultam o estado atual e escrevem em `validation/` no diretório de trabalho. Os relatórios podem conter identificadores, nomes de periféricos e informações locais de rede. Para relatar um problema, copie apenas os dados necessários e anonimize os identificadores.
