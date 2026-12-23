# Guia do EQ Por App

## Instalar e abrir

- Requer Windows 11 x64 como plataforma-alvo e build 20348 ou posterior para a API de captura por processo. Verifique com `winver` e confirme em **Configurações → Sistema → Sobre** que o sistema é x64.
- A primeira abertura pede que você escolha entradas e saídas. Se houver uma cena recente válida, o EQ restaura a cena e inicia o motor. Use **Parar áudio** para fazer alterações em silêncio.
- O instalador pede elevação para instalar o EQ e registrar a tarefa de recuperação. Use a conta que vai usar o mixer. A compilação direta pode ser executada pela conta comum. A tarefa de recuperação depende da instalação e da permissão da conta.
- A versão 0.12.5 está sem assinatura de editor. Se uma política do Windows ou da organização bloquear a execução, os caminhos de instalação e compilação estão em [Compilação e testes](COMPILACAO-E-TESTES.md). O [guia do instalador](../installer/LEIA-ANTES-DE-INSTALAR.txt) cobre atualização, backup e remoção.

## Entradas e mixer

| Controle | Como usar |
| --- | --- |
| **+ Entrada** | Adicione até três microfones distintos. Fale e confira o medidor da faixa. |
| **APP 1–4** | Inicie o som no aplicativo e clique no seletor abaixo do nome da faixa. Se houver várias instâncias, selecione a que reproduz áudio. O título da faixa é editável. |
| **SISTEMA** | Reúne automaticamente os processos de áudio que o EQ consegue capturar e que estão fora das quatro faixas manuais. Use o botão **ON/OFF** da faixa para controlar essa captura. |
| **PLAYER** | Abre WAV compatível. Use as setas inferiores para chegar às faixas fora da área visível. |
| **A1–A3** | Escolhem os destinos de escuta. Ligue o envio com o mesmo nome na faixa que você quer ouvir. |
| **B1/B2** | Preparam duas mixagens para enviar a outros aplicativos ou gravar. O seletor de destino mostra a ponta de entrada do app receptor. |
| **Mute**, **Solo**, **Mono**, **Pan** | Cortam a faixa, isolam a faixa na mixagem, somam os canais ou posicionam o sinal no estéreo. O **Mute** de um master corta aquela mixagem inteira. |

**Dispositivos** atualiza o inventário do EQ. **Menu → Diagnóstico de áudio** exibe estado do motor, destinos, frames de reprodução, tentativas de reconexão e contadores de interrupção. **Menu → Conexão e periféricos** exibe informações locais sobre dispositivos e rede.

Em **Espectro de áudio**, clique no nome do bus para visualizar A1–A3, B1 ou B2. Use o medidor vertical para conferir a faixa isolada e o espectro para observar a mixagem do bus.

## Roteamento do áudio

![Aplicativos, microfones e player WAV passam pelo EQ e pelos masters. A1–A3 servem à escuta. B1/B2 podem enviar a mixagem a OBS ou Discord via cabo virtual. O gravador WAV lê o master selecionado.](imagens/roteamento.png)

## Ouvir no fone

1. Em **Saídas A1–A3**, configure o fone em **A1**.
2. Use **Iniciar áudio** e habilite **A1** na faixa de áudio de um app. Se o app já tocar no fone pelo Windows, o botão mostra `×` para evitar duplicação.
3. Para ouvir só o sinal processado nesse caso, abra **Mixer do Windows** pelo EQ. Mova a saída **daquele aplicativo** para outro dispositivo ativo que você não esteja ouvindo e mantenha o volume dele ativo. Volte ao EQ, confirme a captura e ligue **A1**. Reserve um cabo usado como saída de B1/B2 para a mixagem processada.

Para conferir o envio a outro aplicativo, use **Ouvir B1** ou **Ouvir B2** acima dos masters. A escuta substitui temporariamente a mixagem normal do destino físico selecionado. Pelo botão de volume da escuta, inicialmente **A1 · −18 dB**, selecione A1, A2 ou A3 e ajuste o volume. Use **Parar B1/B2** para voltar à mixagem normal.

Na faixa de microfone, clique em **A1** para somar ao fone a escuta final de um B1 ou B2 configurado e ativo nessa faixa. O clique direito oferece **Ativar/Desativar envio direto para A1**. O clique esquerdo no **A1** aceso corta o retorno ativado da faixa e mantém os envios B1/B2. Comece com volume baixo e use fones para evitar retorno acústico.

## Enviar para OBS ou Discord

### Instalar o cabo no Windows

1. Abra a [página oficial do VB-CABLE](https://vb-audio.com/Cable/) e baixe o pacote **Windows** do VB-CABLE básico.
2. Extraia o ZIP. Em Windows x64, abra `VBCABLE_Setup_x64.exe` como administrador, selecione **Install Driver** e reinicie quando solicitado. Se já tiver o cabo, verifique em **Configurações → Sistema → Som** que as pontas de reprodução e gravação estão habilitadas.
3. Abra ou reabra o EQ e clique em **Dispositivos**. Mantenha o fone ou os alto-falantes como saída de reprodução padrão do Windows.

### Montar e conferir a mixagem

1. Em **Saídas virtuais**, clique em **B1** e escolha **CABLE Output (VB-Audio Virtual Cable)**. O EQ mostra o nome que o receptor usa e envia internamente para **CABLE Input**.
2. Ligue **B1** apenas nas faixas que quer enviar, como o microfone e o jogo. Clique em **Iniciar áudio**. Confira os medidores e use **Ouvir B1** com o fone configurado em A1, A2 ou A3.
3. No **Discord**, em **Configurações de usuário → Voz e vídeo**, escolha **CABLE Output** como dispositivo de entrada e o fone como saída. Deixe fora de B1 a faixa com o áudio recebido do Discord para evitar devolvê-lo à chamada. Se **SISTEMA** estiver em B1, confirme que ela não está capturando o Discord que você recebe.
4. No **OBS**, adicione **Captura de entrada de áudio** e escolha **CABLE Output**. Fale ou reproduza o áudio e acompanhe o medidor dessa fonte. Se o OBS já capturar o microfone, o app ou o áudio do desktop por outra fonte, ajuste essas fontes para evitar duplicação na transmissão. Evite monitorar a fonte de volta para o cabo que a alimenta.

| Ponta do VB-CABLE | Papel |
| --- | --- |
| **CABLE Input** | Dispositivo de reprodução do Windows para a escrita do EQ. |
| **CABLE Output** | Dispositivo de gravação do Windows selecionado em B1 e no aplicativo receptor. |

O cabo básico entrega uma mixagem independente. Para B1 e B2 separados, use dois pares, por exemplo **CABLE-A Output** em B1 e **CABLE-B Output** em B2, se tiver instalado A+B pela VB-Audio. Cada receptor escolhe o **Output** correspondente. O cabo básico, inclusive quando expõe uma opção de reprodução multicanal, continua com uma ponta de captura compartilhada.

Se você já usa Voicemeeter, o seletor também pode reconhecer **Voicemeeter Out B1/B2**. No Voicemeeter, habilite B1 para a faixa VAIO ou B2 para a faixa AUX correspondente, e escolha no receptor a mesma saída que escolheu no EQ. A lista depende das pontas que essa instalação expõe ao Windows.

## Equalizador e efeitos de voz

- **Editar** abre o equalizador da faixa ou master. Há dez bandas gráficas e seis filtros adicionais, com pico, corta-graves e corta-agudos. A pré-amplificação vai de −24 a +24 dB. As bandas e o ganho dos filtros vão de −12 a +12 dB. A curva mostra a resposta calculada e pode incluir um dos masters.
- Use o fader para o nível da faixa e **Mixagem e voz** para pan, ganho individual de envio e dinâmica disponível. O limitador nos microfones e masters controla picos. Confira a indicação de redução de ganho quando níveis altos fizerem a saída comprimir.
- O editor de microfone tem **Voz e ruído**, com expansor/gate, redução por nível, compressor, filtros, de-esser, saturação e mistura seco/molhado. Ajuste com voz de teste. O filtro por nível atenua passagens mais baixas e tem alcance limitado quando teclado ou ventilador se sobrepõe à fala.
- Ajustes válidos afetam o áudio enquanto você edita. **Concluir** ou fechar o editor mantém os valores aceitos na mesa. **Salvar** grava a cena no disco.

![Editor do equalizador com dez bandas, curva de resposta e pré-amplificação](imagens/equalizador.png)

![Aba Voz e ruído com os controles de processamento do microfone](imagens/voz-e-ruido.png)

## Cenas, presets, gravação e atalhos

- Use o seletor de cenas para **salvar como** ou abrir uma cena `.eqappscene`. **Salvar** ou `Ctrl+S` atualiza a cena em uso e a configuração de inicialização. Os dispositivos são lembrados por identidade do Windows. Se você trocar o driver ou o dispositivo, selecione os destinos que ficarem pendentes.
- Use o menu **Preset** da faixa para salvar ou carregar um `.eqpreset`. Ele leva o conjunto de efeitos daquela faixa. Fader, monitor e envios são preservados ao aplicar o preset. As saídas físicas também guardam um perfil de EQ por dispositivo.
- Em **Gravador / Player**, clique no nome do bus até chegar a **A1**, **A2**, **A3**, **B1** ou **B2**. Com a faixa enviada a esse bus e o motor ligado, clique **Gravar**, escolha o destino e use **Parar** para fechar o WAV. Para gravar B1/B2 sem cabo, deixe a saída virtual **Nenhum / pendente**. O gravador lê a mixagem interna do bus.
- **Abrir WAV** aceita arquivo estéreo de 48 kHz em PCM de 16 bits ou float de 32 bits, até 120 s, com cabeçalho RIFF/WAV canônico. **Parar WAV** encerra o player. Abrir e parar o player reinicia o motor e pode encerrar a gravação em curso.
- Com a janela principal em foco, `Ctrl+M` alterna o mute dos microfones. `Ctrl+1` a `Ctrl+5` aplica um preset à primeira faixa de aplicativo. **Menu → Sair** fecha o mixer inclusive quando o botão **X** está configurado para minimizar.

## Se o medidor não se mover

| Sintoma | Verificação |
| --- | --- |
| O aplicativo não aparece | Toque áudio nele, espere a atualização do inventário, use **Dispositivos** e abra o seletor novamente. Sessões compartilhadas podem ficar de fora. |
| A faixa exibe **Escolha a instância** ou **Sem sinal** | Confira o volume do aplicativo no Windows e a instância selecionada. Se restar silêncio, feche e reabra o aplicativo e reassocie a faixa. |
| A faixa tem sinal, mas B1/B2 está silencioso | Confira envio na faixa, ganho, mute do master e dispositivo selecionado em **Saídas virtuais**. Se o cabo sumiu do seletor, confirme as duas pontas em Som, depois atualize **Dispositivos**. |
| O OBS duplica a voz ou a chamada tem eco | Confira outras fontes no OBS e retire da mixagem os retornos do receptor. Desative o monitoramento para o mesmo cabo. |
| O dispositivo ficou pendente | Reconecte-o e atualize **Dispositivos**. Se o Windows atribuiu outro identificador, selecione o destino de novo e salve a cena. |

Consulte também [problemas conhecidos](PROBLEMAS-CONHECIDOS.md) e [como pedir suporte](../SUPPORT.md).
