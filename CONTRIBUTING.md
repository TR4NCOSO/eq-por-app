# Contribuir com o EQ Por App

## Relatar ou propor

1. Confira os [problemas conhecidos](docs/PROBLEMAS-CONHECIDOS.md) e procure em **Issues** por relatos parecidos.
2. Para um erro comum, abra o modelo de **Relato de erro**. Inclua versão do EQ, build do Windows, caminho de áudio e passos curtos. Para uma melhoria, use **Proposta de melhoria** e descreva o fluxo afetado.
3. Envie relatos sensíveis pelo canal indicado em [Segurança](SECURITY.md).

## Preparar um pull request

1. Faça um fork, crie uma branch e revise a [arquitetura](docs/ARQUITETURA.md).
2. Mantenha a mudança concentrada no problema. Para comportamento de áudio, inclua uma reprodução com sinal sintético ou uma descrição do teste em hardware e do resultado ouvido ou medido.
3. Siga [Compilação e testes](docs/COMPILACAO-E-TESTES.md) e informe o resultado do CTest. Se alterar instalação, seleção de dispositivos, cenas ou retomada, descreva também como conferiu uma atualização na versão anterior.
4. Para alterações de comportamento, atualize `src/version.h` e `CHANGELOG.md` conforme o escopo da versão. Atualize o guia de uso quando os rótulos ou passos mudarem.
5. Abra o pull request, associe a issue se houver e mencione o que depende de hardware para validação.

Envie código e assets que você possa licenciar sob os termos do projeto. Cite a origem de material de terceiros e preserve os avisos de licença exigidos. Use dados artificiais ou anonimizados em testes e exemplos. Relatórios brutos, gravações, drivers externos e binários de build ficam fora dos commits.

As discussões e revisões seguem o [Código de conduta](CODE_OF_CONDUCT.md).
