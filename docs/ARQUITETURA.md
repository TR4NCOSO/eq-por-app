# Arquitetura do EQ Por App

O aplicativo é um programa local em C++17. A interface usa Win32, Direct2D e DirectWrite, e o áudio usa WASAPI. A edição pública é o alvo `EQ-Por-App`, compilado com `EQ_BY_APP`. O alvo `EQ` do CMake compila uma variante de desenvolvimento a partir de código compartilhado. O instalador público distribui o EQ Por App.

## Caminho do áudio

```mermaid
flowchart LR
    APP["Aplicativos e faixa SISTEMA"] --> CAP["Captura WASAPI por árvore de processos"]
    MIC["Microfones"] --> INPUT["Captura WASAPI de dispositivo"]
    WAV["Player WAV"] --> STRIP["DSP por faixa"]
    CAP --> STRIP
    INPUT --> STRIP
    STRIP --> MIX["Envios e processamento do master"]
    MIX --> PHYS["A1–A3 e escuta no fone"]
    MIX --> VIRT["B1/B2 para reprodução virtual selecionada"]
    VIRT --> RECV["Captura virtual em OBS, Discord ou outro app"]
    MIX --> REC["Gravador WAV do bus selecionado"]
```

A captura por processo do Windows recebe o áudio da árvore selecionada. O aplicativo pode continuar a reproduzir na saída original do Windows enquanto o EQ processa uma cópia. A associação evita repetir a mesma árvore em dois canais manuais. A faixa **SISTEMA** agrega árvores elegíveis fora desses canais em até 32 capturas simultâneas. Sessões compartilhadas e sons de aviso internos do Windows têm limitações descritas em [Problemas conhecidos](PROBLEMAS-CONHECIDOS.md). [Process loopback no Windows](https://learn.microsoft.com/en-us/samples/microsoft/windows-classic-samples/applicationloopbackaudio-sample/)

O DSP trabalha com frames estéreo float a **48 kHz** em blocos de até **256 frames**. A camada WASAPI negocia formatos dos dispositivos e usa buffers para a passagem de quadros entre processamento e dispositivos. Medidas de DSP e contadores de frames são indicadores internos. A latência até o ouvido também depende dos buffers e de todo o caminho físico ou virtual.

A mesa mantém três slots para microfone, quatro para apps, uma faixa **SISTEMA**, uma faixa de player e cinco masters. O motor aplica os efeitos e os envios das faixas aos masters. O limitador protege o bus e a soma de masters com destino comum. A escuta B1/B2 no fone faz parte do caminho de reprodução física. O gravador lê o bus escolhido e grava por uma fila de escrita. Isso permite gravar B1/B2 sem uma saída virtual instalada.

## Onde mexer

| Arquivo | Responsabilidade |
| --- | --- |
| [`src/main.cpp`](../src/main.cpp) e [`src/mixer_view.inl`](../src/mixer_view.inl) | Janela, mesa, escolha de dispositivos, cenas, monitores e fluxos de ação. |
| [`src/app_sources.inl`](../src/app_sources.inl) e [`src/app_controls.inl`](../src/app_controls.inl) | Inventário e vínculo de processos, faixas manuais e sistema, integração com o Mixer do Windows. |
| [`src/audio.cpp`](../src/audio.cpp) | WASAPI, captura por processo, sincronização dos fluxos, reconexão, métricas, player e gravador. |
| [`src/dsp.h`](../src/dsp.h), [`src/mic_fx.h`](../src/mic_fx.h) e [`src/eq_editor.inl`](../src/eq_editor.inl) | Processamento, parâmetros de voz, editor e exibição da curva. |
| [`src/profiles.cpp`](../src/profiles.cpp) | Escrita e leitura de presets de efeitos. |
| [`src/telemetry.cpp`](../src/telemetry.cpp) | Leitura de periféricos compatíveis e estado local de rede para diagnóstico. |
| [`src/audio_recovery.h`](../src/audio_recovery.h) e [`installer/recovery-task.iss`](../installer/recovery-task.iss) | Condições para pedir recuperação e tarefa de reinício do serviço de áudio do Windows. |
| [`installer/eq-setup.iss`](../installer/eq-setup.iss) e [`installer/audio-state.cpp`](../installer/audio-state.cpp) | Instalação, atualização, backup da sessão e restauração de padrões de áudio. |

## Estado local e privacidade

| Local | Conteúdo |
| --- | --- |
| `%LOCALAPPDATA%\EQPorApp\last.eqscene` e `.bak` | Última cena, dispositivos, caminhos ou identidades de apps, parâmetros e referência à cena nomeada. |
| `%LOCALAPPDATA%\EQPorApp\device-*.eqprofile` | Perfil de EQ por destino físico. |
| `%LOCALAPPDATA%\EQPorApp\upgrade-backups` | Backup da sessão salvo na atualização pelo instalador. |
| `state\audio-before.ini` na pasta da instalação | Dados da conta e dispositivos padrão de reprodução e gravação que o instalador registrou. |
| Arquivos escolhidos pelo usuário | Cenas `.eqappscene`, presets `.eqpreset` e gravações `.wav`. |
| `validation/` | Saída dos testes e dos modos de diagnóstico por linha de comando. |

O app processa áudio localmente. A telemetria do mixer descreve periféricos e rede para diagnóstico local. Arquivos de cena e inventário podem mostrar caminhos, nomes de dispositivos ou identificadores. Compartilhe apenas um resumo anonimizado em questões públicas. Gravações ficam no caminho escolhido e podem conter voz, chamadas ou áudio dos programas selecionados.

## Instalação e recuperação

O auxiliar guarda os padrões de áudio das funções de reprodução e gravação antes da primeira instalação. **Restaurar áudio anterior ao EQ** aplica os padrões salvos da conta quando os dispositivos estão disponíveis. Rotas por aplicativo no Mixer do Windows, volumes e configurações de terceiros são gerenciados nesses aplicativos.

O instalador registra a tarefa `EQPorApp.AudioRecovery` no Windows e dá à conta da instalação acesso para solicitá-la. Com o motor solicitado, sem saída ativa e com o erro `0x800706CC` em pelo menos dois dispositivos por 12 segundos, o EQ pode pedir o reinício do serviço **Áudio do Windows** (`Audiosrv`). A tarefa tem intervalo mínimo de dez minutos entre tentativas e é removida com o EQ. O reinício do serviço pode interromper brevemente o som de outros aplicativos.

O [guia do instalador](../installer/LEIA-ANTES-DE-INSTALAR.txt) explica a atualização e a remoção. O VB-CABLE é instalado e atualizado separadamente pela VB-Audio. A recuperação de dispositivo tenta preservar a identidade salva. Se a identidade mudar, a escolha do novo dispositivo é feita na mesa.
