P4U2 Improvement Mod  v25
Para a versão Steam de Persona 4 Arena Ultimax (não oficial)

== Leia antes de usar ==
- O contrato de licença (EULA) do jogo proíbe modificá-lo. Este mod não é aprovado pela ATLUS, SEGA ou
  Arc System Works. Usar ou não é decisão sua, por sua conta e risco.
- Verificado com o build ID 9549348 da Steam (64 bits). Se uma atualização mudar a versão do jogo, o mod se desliga
  e avisa na tela.
- Nenhum arquivo do jogo é alterado. O mod é uma única d3d9.dll colocada na pasta do jogo.

== Instalar, atualizar, remover ==
1. Feche o jogo e extraia o zip inteiro.
2. Clique duas vezes em install.bat. Ele encontra a pasta do jogo sozinho.
3. Inicie o jogo. Se um painel aparecer no canto superior esquerdo, funcionou.
Para atualizar, execute o install.bat da versão nova (configurações e paletas são mantidas).
Quando sai uma versão nova, o mod avisa no menu principal e pode abrir a página de lançamento no navegador. Ele nunca baixa
nem substitui arquivos (a atualização dentro do jogo, da v18 à v24, foi removida). Para avisar, consulta o número da versão
no GitHub a cada início. Envia só um pedido web comum, nunca suas configurações ou registros.
Para desligar: TAB > "Atualização" > "Verificar ao iniciar".
Para remover, execute uninstall.bat. Ele pergunta se você quer apagar também as configurações e os registros.
À mão: coloque a d3d9.dll ao lado do P4U2.exe. Para remover, apague-a.

== Idioma ==
O mod segue o idioma do Windows. Para mudar, pressione TAB a qualquer momento e use "Idioma / Language" no fim da lista.
Há japonês, inglês, chinês simplificado, coreano, português e espanhol.

== Teclas (mude em [keys] no p4u2im.ini) ==
F1  Painel de informações   F2  Hitboxes              F3  Medidor de frames
F4  Histórico online e conexão                        F5  Dano
F6  Salvar estado           F7  Carregar estado       F8  Pausar
F9  Avançar frame           F10 Recarregar ajustes    F11 Ações do boneco
DELETE  Zerar o dano                                  TAB  Ferramentas
HOME  Trocar personagem, cor, cenário e música
Durante a pausa com F8, uma barra embaixo mostra as teclas para retomar e avançar.
No controle ou arcade stick, pause o jogo no Modo Treino ou em um replay e pressione SELECT (BACK) para abrir os
menus. Pressione de novo para alternar entre eles.
Feche um menu com Esc (START no controle) ou com a mesma tecla que o abriu. Em Ações do boneco, B / Backspace remove a ação.
As ferramentas (TAB) abrem em qualquer lugar, até em menus e partidas, e mostram só o que funciona ali.
Essas teclas não chegam ao jogo (por padrão o jogo também usa TAB como START; mude em [keys] se precisar).

== Recursos ==
- Hitboxes, medidor de frames, vantagem, dano e redução de combo (Treino, replays, versus offline)
- O medidor de frames para quando os dois jogadores podem agir de novo e mostra a contagem de cada parte. Em TAB > "Frames"
  dá para voltar à rolagem contínua.
- Trocar personagem, cor, Persona, óculos, cenário e música sem sair do Modo Treino, com prévia
- Ações do boneco: golpes ao levantar, após defender e após ser atingido, incluindo os Bursts
- Exibição das hitboxes: em TAB > "Hitboxes", pressione Enter para mostrar ou ocultar, um a um, hurtboxes, caixas de ataque,
  caixas de colisão, alcance de agarrão, a cruz nos pés e cada lado (1P, 2P). Dá para mudar a borda e a opacidade.
  Hurtboxes azuis são invencíveis só a alguns ataques, com a marca Cabeça, Pé, Peito ou Proj.
- Treinar atraso: em TAB > "Treinar atraso", os seus comandos no Modo Treino são atrasados de 1 a 6 quadros (o padrão online
  é 3). Só funciona no Modo Treino.
- Ferramentas: pausa e avanço de frame, estados salvos (4), salvar e editar gravações do boneco, voltar um replay e
  assumir o controle de qualquer ponto, esconder a barra de vida, música, editor de cores, botões, V-Sync,
  reiniciar o jogo
- Pular a tela de versus com um botão (offline e replays)
- Evolução do seu grau, cor e PSR online, além de ping e rollback durante as partidas
- Iniciar o treino pelo título, pelo menu principal (também depois de abrir NETWORK) ou pela seleção de personagens do treino: pressione HOME, escolha personagens, cenário, música e
  o lado a controlar (1P ou 2P) e comece direto. O mod lembra a última configuração, então basta HOME e confirmar. Na
  primeira vez, entre uma vez no Modo Treino do jeito normal.
- A linha de redução também mostra a taxa de combo de cada personagem, o tipo Sombra (90%) e o rival desperto
  (62.5%)
As imagens do menu HOME são criadas a partir dos arquivos do seu próprio jogo na primeira vez que você o abre.

== Paletas (arquivos de cor feitos por você) ==
- A pasta do jogo tem p4u2im_palettes, com uma pasta por personagem. Coloque ali os arquivos .p4pl.
- Para usar: TAB > Cor > "Paleta" e escolha com esquerda/direita. Vale para o número de cor atual.
- Para criar: mude as cores na mesma tela e escolha "Exportar". Sai um único arquivo .p4pl, que você pode compartilhar.
  Esquerda/direita muda o valor da cor de 1 em 1, e LB/RB de 10 em 10. Segure para continuar mudando.
- Arquivos .hpl também servem: nome_00.hpl é o personagem, _01 a Persona, _02 a _07 os efeitos.
- Os .cfpl do BBCF não servem (personagens e ordem de cores diferentes).
- Fora de uma partida, escolha antes o personagem e o número da cor. As cores também
  aparecem em partidas online (só na sua tela; "Online" na mesma tela desativa).
- Os cut-ins (supers, Despertar, Instant Kill etc.) usam as mesmas cores. O jogo os pinta enquanto a partida carrega; se você
  mudar as cores durante a partida, os cut-ins mudam na próxima vez que uma partida carregar.

== Suas próprias músicas ==
- TAB > "Adicionar música" abre uma janela para escolher os arquivos (.mp3, .m4a, .aac, .wav, .wma ou .flac, vários de
  uma vez).
- Eles são copiados para a pasta p4u2im_music e aparecem depois das músicas do jogo em "Música". Onde dá para trocar a
  música, ela já começa a tocar. Você também pode pôr arquivos nessa pasta e reabrir o TAB. Para remover, apague-os ali.
- Também dá para adicionar músicas na tela de título e no menu principal.
- A música escolhida no treino é lembrada e toca sempre que você entra no treino. Também dá para escolher em HOME >
  "Música". Para parar, escolha uma música do jogo.
- Para partidas online, escolha em "Música online".
- Até 20 minutos por música. O volume é ajustado ao das músicas do jogo, elas se repetem do início e a opção de
  volume de BGM do jogo vale para elas.
- Suas músicas tocam só para você. Nem o arquivo nem o nome são enviados ao adversário.

== Online ==
Em partidas online, o mod muda só as cores que você vê e a música que você ouve. A duração da tela de versus, o atraso de
entrada, a revanche automática e os valores do personagem no treino online só mudam se você ligar essas opções abaixo.
- Compartilhar: com um adversário que tem o mesmo mod, vocês trocam as cores e a "Música online" escolhida no TAB. Se os
  dois escolheram, toca a do jogador 1. A partir da v22, se os dois tiverem a v22, vão também as cores que você colocou
  trocando arquivos do jogo. Músicas que você não tem não tocam. No TAB, dá para deixar só cores ou desligar.
- Para isso, o mod envia ao adversário uma única mensagem curta dizendo que você usa o mod. O ID Steam dele serve só como
  endereço; o ID nunca é mostrado e o nome nunca é salvo. Com "Compartilhar" em Não e "Tela de versus" em Mostrar, "Atraso de entrada" no padrão
  "Revanche" em Não usar, "Treino: personagem" no padrão do jogo e "Com este mod" desligado, nada é enviado.
- Tela de versus (desligado por padrão, experimental): escolha Pular no TAB para pular a tela automaticamente. Só funciona em
  partidas de jogadores com só duas pessoas na sala, quando o adversário também usa a v18 ou mais nova em Pular. Os dois
  avançam juntos quando ambos terminam de carregar.
- Atraso de entrada (no início, o padrão do jogo; experimental): o jogo usa sempre 3 quadros, seja qual for a conexão. No TAB
  dá para escolher de 0 a 6. Só funciona em partidas de jogadores com só duas pessoas na sala, quando o adversário também
  escolheu um valor com a v20 ou mais nova. Os dois usam o valor maior. Escolha antes de sair da seleção de personagens. Um
  valor menor responde mais rápido, mas dá mais rollback aos dois.
  Regra prática: 1 quadro para cada 60 ms de ping (60 ms = 1, 120 ms = 2, 180 ms = 3). Se notar rollback, aumente mais um.
- Revanche (desligado por padrão, experimental): com "Perguntar após a partida" no TAB, a tela de resultado pergunta "Revanche?".
  Só funciona em partidas de jogadores com só duas pessoas na sala, quando o adversário também ligou a opção com a v20 ou mais
  nova. Se os dois escolherem "Sim", o mod passa a tela de resultado, marca "pronto" na sala e confirma o mesmo personagem e a
  mesma cor na seleção, atrás de uma tela "Revanche". Escolha "Sim, e salvar o replay" para guardar o replay (só "Sim" não
  salva). Confirmar e Cancelar são os mesmos botões dos menus do jogo. Para assumir o controle, aperte Cancelar na sala ou na
  seleção de personagens. Não funciona em partidas ranqueadas nem em salas com três ou mais
  pessoas.
- Treino: personagem (no início, o padrão do jogo; experimental): ao ativar os ajustes por personagem no treino online, o jogo usa
  valores fixos (por exemplo, 55 pontos para o Junpei). Em TAB > "Treino: personagem" você escolhe os valores do seu personagem.
  Só funciona em partidas de jogadores com só duas pessoas na sala, quando o outro jogador também usa a v22 ou mais nova com
  "Escolher valores" ligado. Ele escolhe os valores do personagem dele. Escolha antes da seleção de personagens e ative também os
  ajustes por personagem nas opções de treino do jogo. Se não estiver valendo, o painel no alto à esquerda diz por quê.
- Com este mod (ligado por padrão, experimental): nas salas de partida de jogadores, o painel no alto à esquerda (F1) e o TAB mostram
  os nomes de quem tem este mod. Para descobrir, o mod envia a todos na sala, inclusive espectadores, uma mensagem curta dizendo
  que você o usa; assim, eles também ficam sabendo. É preciso que tenham a v21 ou mais nova com a opção ligada (quem tem da v18 à
  v20 aparece depois que vocês jogam). Os nomes só aparecem na tela; não são salvos nem enviados. Desligue "Com este mod" no TAB
  para também não enviar a mensagem.
- Aviso de entrada (ligado por padrão, experimental): quando alguém entra na sala durante uma partida de jogadores, o nome e o
  ping até o anfitrião aparecem por alguns segundos no alto da tela (o ping até você, se você for o anfitrião). O mod só lê
  valores que o jogo já tem e não afeta a partida. O nome só é mostrado; nunca é salvo nem enviado. Para desligar, use
  "Aviso de entrada" no TAB.
- Login automático (desligado por padrão): escolha Sim em "Login automático" no TAB e o mod entra na rede uma vez, quando você
  chega ao menu principal depois de iniciar o jogo.
- Ranqueado (desligado por padrão, experimental): em TAB > "Ranqueado", escolha personagem, cor, navegador, condições de busca
  etc. Com "Ao iniciar", o mod entra na fila ranqueada depois do login automático, após uma contagem de 5 segundos. Qualquer botão
  interrompe a contagem. Também dá para entrar na hora pela mesma tela.
  Já na fila, aperte HOME no menu ranqueado para mudar a escolha e entrar de novo sem passar pela seleção de personagem (o mod
  cancela a entrada e entra outra vez). Não funciona depois que um adversário é encontrado, e não faz nada durante as partidas.
Não há garantia oficial de que seja permitido jogar online com um mod instalado. Na dúvida, remova-o antes.
Durante a partida, F4 alterna: oculta o gráfico no canto inferior direito > oculta tudo > mostra tudo.

== Com DXVK, ReShade e outros ==
Se a pasta já tiver outra d3d9.dll, o install.bat oferece renomeá-la para d3d9_chain.dll e usar as duas.
Não há garantia de que toda combinação funcione. Se a sua não funcionar, remova este mod.

== Problemas ==
- O arquivo p4u2im.log, na pasta do jogo, diz o que aconteceu.
- Se o jogo parecer travado, p4u2im_perf.csv e p4u2im_slow.csv mostram se a causa é a conexão, o jogo ou o mod
  (gravados após cada partida, sem nomes, nunca enviados).
- O antivírus pode colocar a d3d9.dll em quarentena (é uma DLL sem assinatura que se conecta ao jogo). Se o mod parar
  de funcionar de repente, veja a lista de quarentena. Só restaure se confiar na origem do arquivo.
- Se as configurações ficarem estranhas, apague o p4u2im.ini. Ele é criado de novo no próximo início.
- Se o jogo fechar ao trocar a música, acrescente estas duas linhas ao p4u2im.ini: [tools] e bgm_live = false
