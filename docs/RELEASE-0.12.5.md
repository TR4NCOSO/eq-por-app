# EQ Por App 0.12.5

O instalador desta versão distribui o mixer e o auxiliar de áudio. A instalação e a remoção do VB-CABLE são feitas separadamente pelo [site oficial da VB-Audio](https://vb-audio.com/Cable/). O [guia de uso](GUIA-DE-USO.md#enviar-para-obs-ou-discord) mostra como escolher **CABLE Output** em B1 e no aplicativo receptor.

## Arquivos da release

| Arquivo | Uso |
| --- | --- |
| `EQ-Por-App-0.12.5-Setup-x64.exe` | Instalação para Windows x64. |
| `EQ-Por-App-0.12.5-Completo-x64.zip` | Instalador, guia em texto e licença. |
| `EQ-Por-App-0.12.5-SHA256.json` | Impressões SHA-256 dos dois downloads acima. |

## Validação

- Código da distribuição compilado em modo Release com MSVC x64 e Windows SDK.
- Oito testes CTest aprovados, incluindo DSP, efeitos de voz, cenas, presets e editor.
- Versão `0.12.5` verificada no mixer e no instalador. Arquivos incluídos no instalador conferidos pelo compilador do Inno Setup.
- O binário e o instalador estão sem assinatura de editor. A instalação limpa, a atualização e o roteamento de voz ao vivo em OBS e Discord permanecem abertos para teste em hardware. Veja [limites e problemas conhecidos](PROBLEMAS-CONHECIDOS.md).

O [histórico](../CHANGELOG.md) mantém as mudanças de versões anteriores.
