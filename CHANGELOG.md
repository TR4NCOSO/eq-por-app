# Histórico de versões

## 0.12.5

- O instalador do EQ Por App deixou de empacotar ou gerenciar o VB-CABLE. O cabo é instalado separadamente pelo site oficial da VB-Audio. O guia explica a configuração de B1 com Discord e OBS.
- As atualizações mantêm a sessão do EQ e o cabo que já estiver instalado. O desinstalador oferece a restauração dos dispositivos padrão. A instalação e o roteamento com dispositivos reais ainda precisam de uma rodada de validação.

## 0.12.4

- No EQ Por App, o botão A1 do microfone fica aceso quando o envio direto está ligado. A indicação distingue o envio direto da escuta de B1 ou B2. Um clique no A1 aceso corta os retornos ativados para a faixa no A1 e mantém o envio aos aplicativos.
- Os oito testes passaram, incluindo o desligamento do envio direto sozinho e junto à escuta de B1. As duas edições e o instalador foram compilados e conferidos. O retorno pelo fone e o nível durante fala ao vivo ainda precisam de validação.

## 0.12.3

- A soma de saídas que usam o mesmo dispositivo e a escuta de B1/B2 no fone passam pelo limitador estéreo. Com a pré-amplificação alta, o limitador reduz os picos e preserva o equilíbrio entre os canais.
- O editor de faixas também mostra quanto o limitador está reduzindo nos masters para os quais a faixa está enviando áudio. A curva exibe os cortes e reforços acima de +12 dB.
- As duas edições e o instalador foram compilados com a versão 0.12.3. Os oito testes passaram. Com +14,8 dB de pré-amplificação e o limitador ativo, um ajuste de ±6 dB na banda de 1 kHz produziu +5,9 dB e −5,9 dB no teste do motor com sinal sintético. A instalação elevada e a escuta física ficaram sem validação.

## 0.12.2

- A curva do equalizador acompanha a pré-amplificação e amplia a escala para mostrar os cortes e reforços mesmo com ganho alto. A prévia da faixa do microfone mostra o formato das bandas.
- O limitador mantém o teto configurado e reduz os picos com retorno gradual de ganho. O editor indica quantos decibéis o limitador está reduzindo nos microfones e masters.
- Os testes conferem a curva em +14,8 dB, a resposta de uma banda em +6 dB com ganho alto e a preservação do timbre sob limitação com sinal sintético.

## 0.12.1

- O A1 da faixa do microfone acrescenta a escuta de B1 ou B2 ao som normal do fone. **Masters → A1 · −18 dB** permite ajustar o volume da escuta sem alterar o sinal enviado. Os botões **Ouvir B1** e **Ouvir B2** continuam disponíveis para escutar a saída virtual isolada.
- Os oito testes passaram. A bancada verificou a soma estéreo, o retorno à mixagem normal e o limite de saída ao somar sinais fortes. O teste WASAPI com sinal sintético no MCHOSE confirmou a soma e a restauração. O nível da voz recebida em uma chamada do Discord ficou sem validação.

## 0.12.0

- No EQ Por App, o botão **A1** na faixa do microfone passa a alternar entre a mixagem normal do fone e a saída final B1 ou B2 em 0 dB de escuta. Quando a faixa tem dois envios virtuais, o botão permite escolher o bus. O envio direto da faixa para A1 fica no menu de clique direito.
- Compilação e versão do executável conferidas. Os oito testes passaram, incluindo a cópia do sinal estéreo em 0 dB, a alternância de B1 e B2 e a preservação dos envios. A escuta acústica no fone e a recepção em outro aplicativo ficam sem validação nesta rodada.

## 0.11.4

- O título da janela lê a versão gravada no executável. A versão exibida acompanha o arquivo instalado, inclusive em compilações incrementais.
- O EQ Por App aciona uma tarefa do Windows quando pelo menos dois dispositivos retornam `0x800706CC` por 12 segundos com o motor ligado e nenhuma saída ativa. A tarefa reinicia o serviço Áudio do Windows e limita as tentativas a uma a cada 10 minutos. As conexões salvas são reabertas pelo mixer.
- O instalador registra a tarefa para a conta da instalação e a remove na desinstalação. A tarefa foi registrada e o acesso da conta foi conferido no Windows. Os oito testes passaram e o intervalo entre tentativas foi validado com um reinício simulado. A falha do serviço não foi provocada na máquina após a instalação.

## 0.11.3

- O instalador fecha automaticamente o EQ Por App antigo e salva a sessão mesmo com **Minimizar ao clicar no X** ativado. Nas versões que minimizam ao receber o comando de fechar, o instalador aciona **Sair** no menu do mixer.
- O encerramento e a cópia da sessão foram conferidos no EQ 0.11.1 desta máquina. Em instalação isolada, a atualização preservou a sessão salva ao sair, removeu o portátil anterior e transferiu a inicialização automática. A instalação elevada nesta máquina ficou sem validação.

## 0.11.2

- O instalador salva uma cópia da última sessão do EQ Por App e do backup da cena em `%LOCALAPPDATA%\EQPorApp\upgrade-backups`. A nova versão usa a mesma sessão ao abrir.
- A atualização de uma versão instalada substitui o aplicativo na mesma pasta. Se o instalador identificar a versão portátil anterior em execução ou em **Iniciar com o Windows**, o executável antigo é removido após a instalação e a inicialização existente passa para a nova versão.
- Em teste isolado, a sessão salva no fechamento sobreviveu à atualização, à reinstalação e à desinstalação. Foram conferidos o backup, a remoção do portátil anterior, a atualização da entrada de inicialização, a versão dos executáveis e os oito testes do aplicativo. A instalação elevada com um VB-CABLE ausente ficou sem validação nesta rodada.

## 0.11.1

- O EQ liga o motor de áudio ao restaurar a última cena na inicialização ou ao abrir uma cena. O botão **Salvar** atualiza a cena aberta e a cópia de inicialização.
- O EQ Por App mantém os dispositivos escolhidos durante falhas e tenta reconectar os fluxos WASAPI individualmente. As saídas continuam selecionáveis e exibem o destino escolhido durante a tentativa de recuperação. A busca de aplicativos roda em segundo plano.
- As duas edições compilaram na versão 0.11.1 e os oito testes passaram. O EQ Por App restaurou a cena do usuário, ligou o motor e abriu o seletor A1 durante a falha. Uma sondagem independente encontrou `0x800706CC` ao iniciar fluxos WASAPI, inclusive no MCHOSE, VB-CABLE e Voicemeeter. A reprodução e a recuperação física após a volta do serviço ficam pendentes.

## 0.11.0

- Os botões **Ouvir B1** e **Ouvir B2**, acima dos masters, permitem conferir no fone a mixagem que o EQ envia aos aplicativos. A escuta substitui temporariamente a mixagem normal da saída física A1, A2 ou A3 selecionada. O volume da escuta começa em −18 dB e pode ser ajustado separadamente.
- A escuta começa desligada e respeita o Mute do master B e da saída física selecionada.
- Compilação e versão conferidas nas duas edições. Os oito testes passaram. Com sinal sintético, a bancada conferiu a seleção, o volume e os cortes de escuta na saída HyperX aceita pelo WASAPI. A escuta acústica e o áudio de uma chamada ficam sem validação.

## 0.10.1

- Novo ícone de fone e microfone em turquesa para o EQ Native e o EQ Por App, disponível no executável e nas janelas.
- Compilação e versão conferidas nas duas edições. O Windows carregou o ícone do executável nos nove tamanhos e os oito testes passaram. A aparência na barra de tarefas não foi inspecionada.

## 0.10.0

- Instalador x64 com EQ Por App e pacote original VB-CABLE básico incluído, com os créditos donationware e a licença do fabricante.
- Ajuda em português sobre o bloqueio do Controle Inteligente, seu motivo e o procedimento manual para desativar, disponível também fora do instalador.
- Backup dos seis dispositivos padrão de reprodução/gravação da conta instaladora. A instalação preserva cabos existentes e restaura os padrões após adicionar o cabo.
- Desinstalador com opção de restaurar os padrões anteriores e remover o cabo adicionado pelo pacote. Cabos preexistentes, cenas e presets são preservados.
- A entrada Iniciar com o Windows do executável removido recupera o comando anterior registrado, quando havia um, ou é removida.
- Compilação e versão 0.10.0 conferidas. Teste de cenas aprovado. As telas foram inspecionadas e um pacote de validação sem elevação passou por instalação, reinstalação e remoção em pasta isolada com VB-CABLE preexistente. O backup original e os 31 arquivos do fabricante foram preservados. Dispositivo anterior indisponível interrompeu corretamente a remoção e permitiu nova tentativa.
- A restauração cobre os padrões registrados na primeira instalação deste pacote. Rotas anteriores por aplicativo e alterações manuais em programas externos exigem ajuste nesses programas. Instalação e remoção do driver em um Windows sem VB-CABLE ainda precisam de validação.

## 0.9.1

- O seletor reconhece CABLE Input e CABLE In 16ch como entradas do mesmo VB-CABLE. Prefere a entrada estéreo e aceita a de 16 canais quando ela é a única disponível.
- B1/B2 mostram as capturas que têm destino de reprodução ativo, com opção de desassociar. O EQ indica quando o VB-CABLE é reprodução padrão do Windows ou tem uma sessão externa ativa.
- Os testes de cena verificam seleção e equivalência nas duas direções, inclusive quando a entrada estéreo está ausente.

## 0.9.0

- O EQ Por App ganha a faixa Sistema. Ela reúne automaticamente os aplicativos em reprodução e tem volume, equalizador, mute e envios próprios. A1 vem ligado por padrão.
- Aplicativos vinculados às quatro faixas individuais saem da mixagem de Sistema e voltam quando o vínculo é removido. Cenas antigas preservam os aplicativos, o player e as saídas configuradas.
- A captura usa as sessões de reprodução que o Windows atribui aos aplicativos. Os sons nativos de aviso do Windows não entram nessa faixa.
- A bancada confirmou dois sinais em Sistema, a separação de um deles sem duplicação e seu retorno após remover a associação. A janela do mixer também capturou um aplicativo sem faixa atribuída.

## 0.8.4

- A1–A3 do EQ Por App aceitam os pares VB-CABLE, permitindo usar o cabo ao mesmo tempo que as duas saídas do Voicemeeter. O seletor mostra a captura que o outro aplicativo deve usar.
- Cenas que apontavam B1 e B2 para a mesma entrada do Voicemeeter passam a usar as entradas VAIO e AUX separadas quando as duas estão disponíveis. O seletor impede repetir a mesma captura nos dois buses.
- A bancada verificou a entrega e o corte de sinal nas três capturas do Windows. Na máquina de teste, a abertura do microfone HD-II excedeu o tempo limite também fora do EQ. A recepção de voz no Discord e no OBS ficou sem validação.

## 0.8.3

- O EQ Por App suspende a cópia processada de uma faixa em B1/B2 enquanto o aplicativo já reproduz no mesmo destino pelo Windows. O envio volta quando as rotas se separam. O botão indica o bloqueio e a configuração da faixa é preservada.
- A bancada confirmou o envio e o corte de áudio tanto no VB-CABLE quanto na captura Voicemeeter B1. O bloqueio de rota dupla foi verificado por teste automatizado.

## 0.8.2

- O menu de saídas virtuais B1/B2 apresenta apenas os nomes dos dispositivos ativos da aba Gravação do Windows. O EQ resolve o destino de reprodução dos cabos internamente. Cenas salvas com gravador interno continuam sendo lidas.
- A mudança se limita ao seletor. A validação usa os testes automatizados existentes.

## 0.8.1

- O EQ Por App mistura em um único fluxo os buses que compartilham o mesmo dispositivo de reprodução. Selecionar o mesmo dispositivo em A1 e B1/B2 deixa de impedir o motor de iniciar.
- Falhas de leitura ou escrita WASAPI são isoladas por dispositivo no EQ Por App. O diagnóstico identifica o destino selecionado e informa se o Windows aceitou frames de áudio.
- A mesa marca envios bloqueados por realimentação quando a faixa captura o mesmo cabo que o bus usa como destino.
- O teste ao vivo verificou o MCHOSE V9 Pro 2, o VB-CABLE e a captura Voicemeeter B2, incluindo o corte de envio. Na captura Voicemeeter B1, o sinal chegou e o bus do EQ zerou ao cortar o envio, mas o endpoint de reprodução compartilhado continuou com sinal. O silêncio completo de B1 e a recepção no Discord/OBS ficaram sem confirmação.

## 0.8.0

- B1/B2 aceitam todos os dispositivos de reprodução ativos. Os atalhos Voicemeeter Out B1/B2/B3 direcionam o EQ às entradas de reprodução correspondentes. O roteamento entre entrada e bus ocorre no Voicemeeter.
- Testes automatizados cobrem a associação dos destinos. O áudio ao vivo pelo Voicemeeter ainda precisa ser validado.

## 0.7.0

- B1 e B2 em **Saídas Virtuais** listam os dispositivos ativos da aba Gravação. Qualquer par VB-CABLE disponível pode ser atribuído a qualquer um dos buses. O menu identifica capturas sem envio direto e cabos ocupados pelo outro bus.
- Compilação e testes automatizados verificam a seleção dos pares. O envio pelo seletor ainda precisa de validação com áudio ao vivo.

## 0.6.0

- **+ Entrada** lista todos os dispositivos de gravação ativos do Windows, inclusive capturas virtuais. Os dispositivos desativados ficam fora do seletor.
- O EQ impede o retorno direto da captura ao mesmo cabo de saída quando identifica o par. B1/B2 continuam usando os destinos de reprodução configurados.

## 0.5.1

- B1 aceita o VB-CABLE básico além do CABLE-A. B2 continua com CABLE-B para manter as mixagens independentes.
- O seletor indica qual driver instalar quando faltam dispositivos. O teste de áudio ao vivo depende de o Windows enumerar o cabo.

## 0.5.0

- O menu das duas edições permite abrir o EQ ao entrar no Windows e minimizar para a barra de tarefas ao clicar no X. As opções são independentes e começam desativadas. Use **Menu → Sair** para encerrar.
- A abertura automática deixa o motor de áudio parado até você clicar em **Iniciar áudio**.

## 0.4.0

- EQ Por App usa VB-CABLE A para B1 e VB-CABLE B para B2. O EQ migra os destinos antigos assim que encontra os pares de reprodução e captura. Cada bus também pode usar o gravador interno.
- Os cabos são instalados separadamente pela VB-Audio. Os testes automatizados cobrem seleção e migração. A validação de áudio ao vivo depende da instalação do pacote A+B.

## 0.3.0

- Driver próprio do EQ com nove pares de reprodução e captura. A1, A2 e A3 aceitam o cabo virtual correspondente ou uma saída física. B1 e B2 continuam como saídas para outros aplicativos.
- EQ Por App usa o driver próprio para B1/B2 e migra as associações antigas quando os pares EQ estão disponíveis. A opção de gravador interno continua disponível.
- O pacote do driver permanece sem assinatura. A compilação e os testes offline podem ser feitos com Secure Boot ativo. Instalação, enumeração dos novos dispositivos e áudio entre aplicativos dependem de um pacote assinado e seguem sem validação.

## 0.2.0

- EQ Por App usa diretamente o Virtual Audio Cable. Cenas com as saídas antigas do Voicemeeter migram para Line 5 (B1) e Line 6 (B2) quando disponíveis.
- A versão aparece uma vez no título e nas propriedades do executável.
- Na validação da migração, a bancada com o Voicemeeter fechado encontrou um erro no serviço de áudio do Windows. O teste de áudio de ponta a ponta ficou pendente.

## 0.1.0

- Primeira versão de desenvolvimento do EQ Native e da edição EQ Por App.
