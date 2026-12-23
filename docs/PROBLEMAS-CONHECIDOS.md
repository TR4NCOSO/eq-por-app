# Compatibilidade e problemas conhecidos

Registro da versão **0.12.5**. A suíte automatizada verifica a lógica. Validações com voz, outro programa recebendo o áudio ou dispositivos que desconectam exigem hardware e são registradas abaixo.

## Falhas observadas que ainda precisam ser verificadas ou corrigidas

| Caso | Evidência e ação disponível | Critério para fechar |
| --- | --- | --- |
| **Chrome associado, mas sem sinal** | Em uma sessão anterior, a faixa permaneceu silenciosa com o navegador ativo. Depois de reabrir o Chrome e selecioná-lo novamente, um tom de teste chegou ao mixer e ao fone. Se ocorrer, confira volume, feche e reabra o Chrome e refaça a associação. | Reproduzir na 0.12.5 e verificar associação após saída e reabertura do navegador, mudança de PID e uso de mais de uma instância. Uma rodada com som recuperado deixa a causa em aberto. |
| **Microfone pode ficar sem frames após recuperar o áudio** | Uma validação anterior reiniciou o serviço de áudio e recuperou três saídas com a cena preservada. A captura de um microfone continuou sem frames e uma sondagem WASAPI expirou. Reconecte o microfone, atualize **Dispositivos** e selecione a entrada de novo se ela continuar pendente. | Validar captura, medidor e entrega em B1 depois de voltar ao mesmo microfone físico. Registrar se a falha está no serviço, no endpoint ou no mixer antes de fechar. |
| **Instalador sem assinatura de editor** | O executável e o instalador 0.12.5 estão sem assinatura Authenticode do projeto. O Smart App Control ou a política da organização pode bloquear a execução. | Assinar com a identidade de publicação do projeto e testar o instalador reconhecido em um Windows limpo. [Smart App Control no Windows](https://support.microsoft.com/windows/security/threat-malware-protection/smart-app-control-frequently-asked-questions) |

## Limites da versão

| Área | Limite |
| --- | --- |
| Sistema operacional | Windows x64 com build 20348 ou posterior para captura por processo. O uso de referência é Windows 11 x64. Windows 10 build 19045 fica abaixo do mínimo. ARM64, 32 bits, Linux e macOS estão fora dos alvos desta publicação. |
| Separação por aplicativo | A unidade é a árvore de processos. Várias abas no mesmo navegador podem estar no mesmo fluxo. Sessões que o Windows marca como compartilhadas ficam fora da associação isolada. A faixa **SISTEMA** reúne processos elegíveis, com até 32 capturas simultâneas. Os sons nativos de aviso do Windows podem ficar fora. |
| Instâncias e dispositivos | Instâncias indistinguíveis da identidade salva exigem escolha manual. Endpoint removido fica pendente. A reinstalação do driver pode criar nova identidade. O autoemparelhamento de cabos depende do nome e da disponibilidade das duas pontas no Windows. |
| B1/B2 | Uma saída básica do VB-CABLE oferece uma mixagem. Duas mixagens independentes precisam de pares independentes. O driver virtual experimental do projeto fica fora da distribuição pública. |
| Escuta e duplicação | A reprodução original do Windows continua separada da escuta do EQ. O mixer bloqueia rotas que reconhece como duplicadas ou como retorno para a própria entrada. A configuração de OBS, Discord e outros apps ainda pode criar eco. O [guia](GUIA-DE-USO.md#ouvir-no-fone) mostra como ajustar o caminho. |
| Voz | A redução de ruído atua por nível. Ventilador, teclado e outras fontes que se sobrepõem à fala podem permanecer audíveis. |
| WAV | Player com cabeçalho RIFF/WAV canônico, estéreo 48 kHz, PCM16 ou float32, até 120 s. A troca do player reinicia o motor e pode encerrar a gravação. A gravação usa WAV estéreo float32 de 48 kHz e pode parar quando falta espaço, a escrita fica para trás ou o limite do arquivo é atingido. |
| Diagnóstico | Métricas do motor não são medidas de latência até o ouvido. Telemetria de bateria e firmware exige periférico compatível com o provedor específico. RSSI, perda e latência do rádio do headset e informações de codec e bateria Bluetooth seguem indisponíveis. |
| Restauração | O auxiliar restaura padrões de áudio previamente salvos para a conta e os dispositivos registrados. Ajustes por aplicativo continuam no Windows ou no próprio aplicativo. |

## Validações ainda abertas para a 0.12.5

- **Instalação limpa e atualização.** Executar em Windows 11 x64 com o cabo ausente e com o cabo já instalado. Conferir atalho, versão, restauração de cena e tarefa de recuperação. Atualizar também a partir da 0.12.4, depois desinstalar e confirmar que o cabo continua disponível.
- **OBS e Discord.** Conferir uma gravação real no OBS e uma chamada com outro participante no Discord. Verificar nível de voz, silêncio ao mutar, mixagem em B1, ausência de eco e independência de B1/B2 com dois pares.
- **Monitoramento no fone.** Comparar escuta isolada de B1/B2, retorno somado do microfone e envio direto. Verificar que cortar o retorno preserva o áudio do outro lado da chamada.
- **Reconexão em hardware.** Exercitar fone e microfone reais, incluindo desconectar/reconectar e retomar após suspensão. Registrar os medidores antes e depois e confirmar que cenas e destinos continuam corretos.
- **Estabilidade prolongada.** Medir perda de frames, retomada e gravação em sessões longas com diferentes dispositivos. Os testes atuais cobrem cenários controlados.

Relate um caso pelo [suporte](../SUPPORT.md), com sua versão do EQ, build do Windows, caminho de áudio e o menor número de passos possível. Consulte as [notas da versão](RELEASE-0.12.5.md) para os testes executados.
