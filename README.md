# EQ Por App

Mixer e equalizador para Windows. Separe o áudio de aplicativos e microfones, aplique EQ e efeitos de voz e prepare mixagens para fones, gravação WAV, OBS ou Discord.

## Começar

1. Use um PC com **Windows 11 x64**. A captura por processo precisa do Windows build **20348** ou posterior. Confira a sua versão com `winver`.
2. Baixe `EQ-Por-App-0.12.5-Setup-x64.exe` na seção **Releases** do repositório ou [compile o EQ](docs/COMPILACAO-E-TESTES.md). Rode o instalador com a conta que vai usar o mixer. O pacote 0.12.5 está sem assinatura de editor.
3. No EQ, escolha o fone em **A1**. Para testar o microfone, use **+ Entrada** e selecione o dispositivo. Para testar um app, inicie a reprodução nele e selecione-o no topo de uma das quatro faixas de aplicativos.
4. Clique em **Iniciar áudio**. Confira os medidores e habilite o envio da faixa para o destino escolhido. Se o botão **A1** da faixa de app mostrar `×`, o Windows já reproduz esse som na mesma saída. Consulte o [guia de monitoramento](docs/GUIA-DE-USO.md#ouvir-no-fone).

O mixer pode gravar ou monitorar localmente com os dispositivos que o Windows já reconhece. Para publicar a mixagem como entrada virtual de outro app, instale o [VB-CABLE pelo site da VB-Audio](https://vb-audio.com/Cable/) e siga o [passo a passo para OBS e Discord](docs/GUIA-DE-USO.md#enviar-para-obs-ou-discord). O instalador do EQ distribui os arquivos do EQ.

## Documentação

| Assunto | Documento |
| --- | --- |
| Instalar, atualizar, restaurar e desinstalar | [Guia incluído no instalador](installer/LEIA-ANTES-DE-INSTALAR.txt) |
| Captura, roteamento, efeitos, cenas, gravação e diagnóstico | [Guia de uso](docs/GUIA-DE-USO.md) |
| Fluxo do áudio, código, arquivos locais e recuperação do Windows | [Arquitetura](docs/ARQUITETURA.md) |
| Limites, falhas observadas e testes pendentes | [Compatibilidade e problemas conhecidos](docs/PROBLEMAS-CONHECIDOS.md) |
| CMake, testes, instalador e integridade do download | [Compilação e testes](docs/COMPILACAO-E-TESTES.md) |
| Mudanças, escopo da versão e validação | [Histórico](CHANGELOG.md) e [notas da 0.12.5](docs/RELEASE-0.12.5.md) |

## Comunidade

Use **Issues** para relatar um erro ou propor uma melhoria. Para perguntas, consulte o [suporte](SUPPORT.md). Para enviar código ou documentação, veja o [guia de contribuição](CONTRIBUTING.md) e o [código de conduta](CODE_OF_CONDUCT.md). Relatos sensíveis seguem a [política de segurança](SECURITY.md).

O código deste repositório usa a [licença MIT](LICENSE). O cabo da VB-Audio é uma dependência externa de roteamento e segue [os termos da VB-Audio](https://vb-audio.com/Services/licensing.htm).
