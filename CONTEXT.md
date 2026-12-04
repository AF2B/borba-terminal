# CONTEXT.md

## Visão geral do domínio

`borba-terminal` (executável `borbaterminal`) é uma caixa de ferramentas nativa para Linux, em modo texto (TUI), escrita em C++23 e pensada para Arch e derivadas. O "domínio" é o próprio sistema operacional: processos, CPU, memória, pressão de recursos (PSI), rede, disco, serviços systemd, containers e o estado do gerenciador de pacotes (pacman). Tudo é lido direto do kernel (`/proc`, `/sys`, cgroup v2) e de poucos comandos do sistema, sem daemon.

A regra de ouro é "núcleo puro, efeitos nas bordas": tudo que interpreta texto ou calcula números vive numa biblioteca sem I/O e sem relógio; tudo que toca o sistema vive em outra; a tela só recebe dados prontos e desenha numa grade de células em memória.

A v4 é a migração completa da v3 (Rust) para C++23. A referência do comportamento anterior é a tag git `v3`.

## Bounded Contexts

Os arquivos ficam em `include/borba/<camada>/<nome>.hpp` e `src/<camada>/<nome>.cpp`; os testes espelham o `src` em `tests/<camada>/<nome>_test.cpp`.

### Processos
- Responsabilidade: identificar cada processo (PID + hora de início), medir uso de CPU por delta de contadores e resolver dono, unit systemd, pacote e linha de comando.
- Arquivos principais: `core/process`, `core/cpu`, `core/identity`, `core/proc_detail`, `sources/proc` (`ProcCollector`), `sources/statics` (`ProcessStatics`), `sources/owners` (`FileOwners`), `sources/signal` (`send_signal`), `sources/schedule` (`set_nice`, `set_affinity`), `sources/detail` (`process_detail`).
- Contratos de tipo: `ProcessId` (a chave que liga duas amostras; PID sozinho é proibido para isso), `Permille` (uso de CPU sem `double`), `SamplePair<T>` (evita trocar anterior e atual), `Nice` (limitado a -20..=19), `StatParseError`, `SampleError`, `SignalError`, `ScheduleError`. `ProcessDetail` e `OpenDescriptor` só têm forma imprimível (`redacted()`) sem caminhos.

### Sistema (CPU, memória, pressão, temperatura)
- Responsabilidade: ler e interpretar contadores globais da máquina.
- Arquivos principais: `core/memory` (`parse_meminfo`, `parse_loadavg`, `parse_pressure`, `MilliCelsius`), `core/decimal` (`Hundredths`), `core/bytes` (`Bytes`, `PageSize`), `sources/system` (`SystemCollector`, `SystemSnapshot`).
- Contratos de tipo: `MemInfo`, `Pressure`, `LoadAvg`, `MilliCelsius`, `Reading<T>` (leitura opcional que pode falhar sem derrubar a amostra).

### Rede e disco
- Responsabilidade: contadores cumulativos, vazão por delta e uso dos sistemas de arquivos.
- Arquivos principais: `core/io_stats` (`parse_net_dev`, `parse_diskstats`, `parse_mounts`, `bytes_per_second`), `sources/system` (`MountReport`, `MountUsage`).
- Contratos de tipo: `NetCounters`, `DiskCounters`, `Mount`, `BytesPerSecond`, `IoStatsError`.

### Serviços (systemd)
- Responsabilidade: listar units e ler o journal de uma unit.
- Arquivos principais: `core/services` (`parse_systemctl_units`, `ActiveState`, `UnitRow`), `sources/units` (`list_units`, `unit_logs`, `control_unit`).
- Contratos de tipo: `ActiveState` (enum fechado), `command_error::InvalidUnitName` (nome de unit validado antes de chegar ao `journalctl`).

### Pacman
- Responsabilidade: atualizações pendentes, órfãos, kernel em execução versus instalado, `.pacnew`/`.pacsave`, bibliotecas substituídas e dono de cada executável.
- Arquivos principais: `core/services` (`parse_upgrades`, `package_files`, `reboot_recommended`, `deleted_libraries`, `is_pending_config`), `sources/pacman` (`collect_pacman_report`, `PacmanReport`), `sources/owners`.
- Contratos de tipo: `PacmanReport` (cada parte com seu próprio `Reading`), `KernelStatus`, `PackageLineError`.

### Conexões e diagnóstico
- Responsabilidade: sockets com dono (`/proc/net` + `/proc/[pid]/fd`), tempo de boot, journal do sistema, GPUs e containers. Cada um vira um `Report` (linhas prontas) carregado sob demanda.
- Arquivos principais: `core/sockets`, `core/startup`, `core/gpu`, `core/containers`, `sources/connections`, `sources/diagnostics`, `sources/gpu`, `sources/containers`, `app/reports` (formatação pura de cada aba).
- Contratos de tipo: `SocketState` (enum fechado), `SocketProtocol`, `GpuVendor`, `Report`/`ReportLine`/`ReportTone` (o que a tela recebe).

### Nomes amigáveis (aplicações)
- Responsabilidade: dar a cada processo o nome que uma pessoa daria ao programa (`Brave`, `Visual Studio Code`), para a coluna `APP`, em vez de uma linha de comando ou de uma unit com o hash do launcher.
- Arquivos principais: tudo em `src/features/apps/` (`desktop` com `parse_desktop_entry`, `app_ids_of_unit` e `AppCatalog`; `read` com `load_app_catalog`; testes ao lado; `README.md`). Ainda fora da pasta: `sources/statics` (`ProcessStatics::app`, resolvido uma vez por processo), `tui/model` (`ProcessRow::app`), `tui/draw` (a coluna), `tui/app` (o filtro), `app/snapshot` e `app/recording` (JSON).
- Regra: o programa do processo vem primeiro (um programa aberto de um terminal mora na unit do terminal), depois a unit que o launcher criou (`app-brave\x2dbrowser@….service` vira `brave-browser`), e por fim o nome do executável. Os `.desktop` são lidos uma vez na partida; `NoDisplay` e `Hidden` ficam de fora.

### Alertas
- Responsabilidade: apontar leituras acima do limite (CPU, memória, swap, PSI, temperatura, units falhas) no cabeçalho de qualquer aba e anunciar cada alerta novo uma vez; além disso, quando o alerta dura o bastante, notificar o desktop e/ou rodar um comando.
- Arquivos principais: `tui/alerts` (`evaluate`, `AlertThresholds`, `AlertSettings`, `AlertField` e a validação de cada valor), `tui/dialog` (`SettingsDialog`, a tela de ajustes), `app/alert_watcher` (conta amostras de duração e pausa, sem relógio), `app/alert_action` (`run_alert_action`: `notify-send` e o comando, sem shell, com limite de 10 s), `app/config` (`[alerts]`, camada `settings.toml`, `save_alert_settings`, `save_alert_field`), `core/command_line` (comando como uma linha com aspas).
- Contratos de tipo: `AlertSettings` (limites, duração, pausa, notificação, comando), `Firing` (o alerta que disparou), `command::SaveAlertSettings`/`TestAlertAction`. Os limites vêm da tabela `[alerts]` do TOML; o que se ajusta na tela ou por `alerts set` vai para `settings.toml` (estado, `0600`), por cima do `config.toml`, que nunca é reescrito.

### Visão por serviço (cgroups)
- Responsabilidade: somar CPU, memória, I/O de disco e nº de processos por slice, serviço e scope do systemd, lendo o cgroup v2 em vez de somar processos; aparece na aba Cgroups (a 11ª, sem dígito).
- Arquivos principais: tudo o que é só da feature mora em `src/features/cgroups/` (`cgroup` com `CgroupKind`, os parsers e `cgroup_permille`; `read` com `read_cgroups`; `view` com `CgroupView`, `CgroupSort`, `visible_cgroups`; `screen` com `draw_cgroups`; testes ao lado; `README.md` com o mapa). Ainda fora da pasta: `app/model_builder` (`cgroup_rows`: taxas entre duas leituras), `app/snapshot`, `app/recording` e `app/export` (JSON), `tui/app` (teclas `v` e `s`).
- Contratos de tipo: `tui::CgroupRow` dentro de `Model::cgroups` (vazio quando não há cgroup v2); chave opcional `cgroups` no JSON de `snapshot`/`record`, então gravações antigas continuam abrindo. Um serviço ou scope que contém outras units não é listado, para nada contar duas vezes; os slices trazem o total de tudo que contêm. CPU em permille de um núcleo (1000 = um núcleo cheio), como nos processos.

### Gravação (máquina do tempo)
- Responsabilidade: com o gravador ligado, guardar as últimas amostras numa fila FIFO em memória (janela padrão de 3 minutos), navegar por elas, exportá-las em JSON Lines e, no modo permanente, escrever cada amostra num arquivo com teto de tamanho.
- Arquivos principais: `tui/recorder` (`Recorder`, `RecorderSettings`, `RecorderMode`, `RecordingView`, `reduced_for_recording`), `app/recording` (`export_recording`, formato lido por `replay`), `app/session` (`record_sample`, `write_permanent`, `open_history`/`close_history`, `Replay` com rótulos), `app/config` (`[recorder]`, `save_recorder_settings`), `tui/draw` (aba Recording e cabeçalho `HISTORY`).
- Contratos de tipo: `command::SetRecorder`/`ExportRecording`/`OpenHistory`/`CloseHistory`. Por amostra só ficam os N processos mais pesados por CPU e por memória, sem linha de comando. As escolhas vão para `settings.toml`; o gravador nasce desligado.

### Containers e atualização de pacotes
- Responsabilidade: listar containers (rodando ou parados) de cada runtime instalado e agir sobre eles; descobrir as fontes de atualização (repositórios, cada helper do AUR) e montar o comando de atualização.
- Arquivos principais: `core/containers` (`ContainerInfo`, `container_id_of_unit`), `sources/containers` (`list_containers`, `control_container`, `container_logs`, nomes validados), `sources/pacman` (`UpgradeSource`, `AurUpgrades` por helper), `sources/updater` (`update_commands`: valida e devolve o comando, não executa), `tui/dialog` (diálogos de atualização, pacotes e container), `app/foreground` (`run_foreground`).
- Contratos de tipo: `ContainersView`/`ContainerView` (o que a aba recebe), `UpdateRequest`/`UpdateCommand`, `RepoSource`. O comando de atualização roda no terminal real: `Session::run_update` entrega o terminal ao comando (`ftxui::App::WithRestoredIO`), espera Enter e refaz a tela.

### Update Doctor
- Responsabilidade: reunir o que saber antes e depois de atualizar (notícias do Arch desde o último `-Syu`, espaço em disco, ferramenta de snapshot, serviços com biblioteca trocada, `.pacnew`) e montar os comandos de snapshot, `pacdiff` e reinício de serviços.
- Arquivos principais: `core/news` (`parse_news_feed`, `last_full_upgrade`, `is_low_on_space`), `core/timestamps`, `core/clock` (`unix_from_civil`, `UtcDateTime`), `sources/doctor` (`fetch_news` via `curl`, `disk_headroom`, `find_snapshot_tool`, `pacnew_diff`), `sources/updater` (sequência validada), `app/reports` (`doctor_text`, `pacnew_text`).
- Contratos de tipo: `NewsFeed`/`NewsItem`, `SnapshotTool`, `UpdateRequest` (com `Snapshot`, `RepositoriesAfterSnapshot`, `MergeConfigs`, `RestartUnits`), `DoctorRequest`, `DoctorFacts`. Uma sequência de comandos para no primeiro que falha.

### Exportação
- Responsabilidade: gravar a aba atual em JSON do jeito que a pessoa a vê (filtro, ordem, linhas), sem linhas de comando.
- Arquivos principais: `tui/input` (`ExportRequest`, `ExportContent`), `app/export` (`write_export`, `export_json`), `app/private_file` (arquivo 0600, `O_EXCL`), `core/clock` (nome do arquivo em UTC).

### Gravação e replay
- Responsabilidade: gravar amostras em JSON Lines e reproduzi-las na tela.
- Arquivos principais: `core/json` (`Json`, leitor e escritor sem dependência), `app/snapshot` (`model_json`, `LiveSampler`), `app/recording` (`record`, `load_recording`), `app/session` (`Replay`).
- Contratos de tipo: `Json`/`JsonError`, `RecordingError` (arquivo, linha e campo do problema). O arquivo é criado com modo 0600 e nunca sobrescreve outro.

### Tela
- Responsabilidade: estado da interface, teclado, mouse, diálogos, desenho. Sem terminal, sem I/O.
- Arquivos principais: `tui/app` (`App`, `handle_key`, `handle_mouse`), `tui/dialog`, `tui/mouse` (`Mouse`, mapa de cliques gravado ao desenhar), `tui/canvas` (grade de células com estilo, `Block`, `split`), `tui/draw` (`draw`, `WORDMARK`), `tui/model`, `tui/input` (`Key`, `Command`, `Tab`), `tui/theme`, `tui/widgets`.
- Contratos de tipo: `Key`, `Mouse` e `Command` (a tela devolve intenções, não executa efeitos), enums de estado (`Playback`, `InputMode`, `ProcessLayout`, `Visibility`, `Progress<T>`) no lugar de booleanos. `Canvas` é testável: os testes leem as linhas desenhadas como texto.

### Terminal (FTXUI)
- Responsabilidade: a única fronteira com a biblioteca de terminal. Traduz eventos em `Key`/`Mouse` e pinta o `Canvas` numa tela FTXUI.
- Arquivos principais: `tui/terminal` (`key_from_event`, `mouse_from_event`, `is_interrupt`, `paint`, `canvas_element`), `app/run` (laço interativo, `ScreenComponent`, `Ticker`).

### Aplicação
- Responsabilidade: ligar as peças, threads, configuração, linha de comando.
- Arquivos principais: `app/main` (`src/app/main.cpp`), `app/commands` (o que cada subcomando faz), `app/session` (decisões da sessão interativa, sem biblioteca de terminal), `app/worker` (`EventQueue`, `spawn_*`), `app/model_builder` (`ModelBuilder`), `app/config`, `app/cli` e `src/app/scripts.cpp` (completions e man a partir de uma tabela de opções), `app/convert`, `app/reports`, `app/snapshot`, `app/recording`.
- Contratos de tipo: `Settings` (validado uma vez), `FileConfig` (chaves desconhecidas são recusadas), `WorkerEvent`, `CommandLines` (linhas de comando só saem quando pedidas).

## Estrutura de pastas (em migração)
- `src/features/<feature>/`: tudo o que é só de uma feature, numa pasta plana (tipos, leitura, tela, teclas, testes, `README.md`). Cada feature tem um `CMakeLists.txt` que diz quais arquivos entram em qual biblioteca (`CORE`, `SOURCES`, `TUI`, `APP`), então a regra de dependência abaixo continua imposta pelo compilador. O include é `"features/<feature>/<arquivo>.hpp"`.
- `include/borba/` e `src/{core,sources,tui,app}/`: o que ainda não migrou. Cada PR move uma feature. A primeira foi `cgroups`.
- `tui/draw_kit`: as peças comuns de desenho (`Styles`, `panel`, `paragraph`, `draw_scrolling`) que cada tela de feature usa.

## Arquitetura e Camadas

- `borba_core` (puro): tipos de domínio, parsers de texto, matemática de deltas, ordenação em árvore, histórico limitado. Sem dependências; sem I/O; sem relógio.
- `borba_sources` (efeitos): leitura de `/proc`, `/sys`, `/etc/passwd`, banco local do pacman; execução de `systemctl`, `journalctl`, `pacman` por `posix_spawnp`; `statvfs`, `pidfd` (`syscall`) e tamanho de página direto da libc. Converte tudo em tipos do `core`.
- `borba_tui` (apresentação): recebe um `Model` imutável e devolve `Command`s; desenha num `Canvas`. Só `terminal.cpp` conhece o FTXUI. Não conhece `sources`.
- `borba_app` (borda): threads, fila de eventos, sessão, CLI (CLI11), arquivo TOML (toml++), completions e man page. O executável `borbaterminal` é `src/app/main.cpp`.

Regra de dependência: `app → {sources, tui} → core`, nunca o inverso; `sources` e `tui` não dependem um do outro.

Convenções que o compilador cobra (`-Werror`): `-Wswitch-enum` (todo `switch` sobre enum é exaustivo, sem `default`), `-Wconversion`, `-Wold-style-cast`, `-Wshadow`; `std::expected` para falha esperada; nada de exceção no fluxo normal (as únicas fronteiras com exceção são CLI11, `std::thread` e a leitura do TOML, tratadas na borda).

## Fluxo de Dados

1. A thread amostradora (`worker.cpp`, `sample_forever`) chama `SystemCollector::collect` a cada `interval`.
2. `ProcCollector` lê `/proc/stat` e `/proc/[pid]/stat` de cada processo, reaproveitando buffers. Fatos imutáveis (usuário, unit, pacote, linha de comando) são lidos uma vez por `ProcessId` e guardados em cache. Processo que some no meio da leitura vira `vanished`; qualquer outro problema vira `failures`.
3. `SystemCollector` acrescenta memória, carga, uptime, PSI, temperatura, rede, discos e montagens. Cada leitura opcional vem como `Reading<T>`.
4. `ModelBuilder::build` compara com a amostra anterior (chave `ProcessId`) e produz o `Model`: CPU por delta, memória em bytes, vazão de rede e disco, históricos para sparklines.
5. O `Model` chega à sessão pela `EventQueue` (`event::Model`); cada envio acorda o laço do FTXUI (`PostEvent`). `Session::idle` aplica o evento: `App::apply_model` o guarda (ou ignora, se pausado).
6. A cada evento (tecla, mouse ou acordar), `ScreenComponent` converte (`key_from_event` → `Key` → `App::handle_key` → `std::optional<Command>`) e redesenha: `draw` pinta o `Canvas`, `paint` copia as células para a tela FTXUI.
7. `Command` é roteado em `Session::dispatch` e executado em `Session::execute`: sinal via `send_signal` (pidfd + conferência da hora de início), renice e afinidade (`schedule`), e tudo o que é lento (relatório do pacman, journal, `systemctl`, detalhe do processo, abas sob demanda) em threads próprias que respondem por `WorkerEvent`.
8. Mouse: `draw` grava em `App::hits` onde pôs abas, títulos de coluna e linhas; `handle_mouse` resolve o clique contra esse mapa.
9. Replay: em vez da thread amostradora, `Replay` mostra `Model`s carregados de um arquivo (`App::show_model`, que ignora a pausa), no ritmo do intervalo (um `Ticker` acorda o laço a cada 100 ms); `SendSignal`, `SetNice`, `SetAffinity`, `ControlUnit`, `ControlContainer`, `RunUpdate` e `LoadDetail` são recusados.

## Dependências Externas

- Kernel Linux: `/proc`, `/sys`, cgroup v2, PSI (`/proc/pressure`), `pidfd_open` (kernel 5.3 ou superior; `<a confirmar>` se algum caminho precisa de fallback).
- `systemctl` e `journalctl`: usados por `sources/units` (lista a cada 5 amostras; journal por tecla; start/stop/restart com `--no-ask-password`) e por `sources/diagnostics` (`systemd-analyze` e journal do sistema, sob demanda).
- Opcionais, sob demanda: `nvidia-smi` (GPU NVIDIA), `podman` e `docker` (aba Containers), `yay` ou `paru` (atualizações do AUR, usam rede), `curl` (notícias do Arch).
- `pacman`: `pacman -Qu` e `pacman -Qdtq` (código de saída 1 significa lista vazia); banco local em `/var/lib/pacman/local` lido diretamente, sem `libalpm`.
- Bibliotecas (sistema, ou buscadas em tag fixa pelo CMake): FTXUI v7.0.3 (terminal), CLI11 v2.7.2 (linha de comando), toml++ v3.4.0 (configuração). Apenas em testes: Catch2 v3.16.1.
- Ferramentas de build: GCC 16 (compilador principal), Clang (`clang-tidy`, `clang-format`), CMake 3.28+ com Ninja, `Makefile` na raiz como ponto único de entrada.

## Decisões Relevantes

- Ajustar alertas pela tela aplica na hora (a `App` guarda a cópia de trabalho do diálogo em `config.alerts` e a desfaz no Esc); só Enter grava. O arquivo de estado é separado porque reescrever o `config.toml` apagaria os comentários do usuário.
- A fila de gravação é só da sessão: sai da memória ao fechar. O histórico aberto reusa o `Replay` (pausado, amostra a amostra) e continua gravando em segundo plano sem mexer na tela; alertas não disparam enquanto se navega pelo passado.
- O arquivo permanente fica ao lado do `settings.toml` (`0600`, nunca sobrescrito). Ao atingir `max_megabytes` ou falhar a escrita, o modo volta a `rolling` e a pessoa é avisada.
- O comando de alerta roda por `posix_spawnp` com os argumentos já expandidos: nome de processo é dado, nunca código. Marcadores substituídos: `{kind}`, `{value}`, `{threshold}`, `{top}`.
- Threads e fila própria da `std`, sem runtime async: a leitura de procfs é bloqueante e rápida. Threads de uma tarefa só (relatórios, ações) são desanexadas e entregam por `EventQueue`; a fila fechada recusa envios, e o `main` sai com `std::quick_exit` para não esperar uma leitura lenta (ex.: notícias) nem rodar destrutores estáticos com threads vivas.
- `systemctl` por processo filho em vez de D-Bus: sem dependência nova, ao custo de um processo por consulta.
- Banco do pacman lido à mão em vez de `libalpm`: evita linkar a biblioteca e depender da versão do pacman.
- Uso de CPU em permille inteiro (`Permille`), decimais em centésimos (`Hundredths`), dinheiro-like sempre inteiro: nenhuma aritmética de ponto flutuante nas leituras.
- A identidade de um processo é PID mais hora de início. O envio de sinal confere isso depois de fixar o processo com um pidfd, para nunca atingir um PID reaproveitado.
- Dados vindos de fora são tratados como não confiáveis: arquivos do procfs são decodificados com UTF-8 tolerante (o kernel corta `comm` em 15 bytes e pode partir um caractere); caracteres de controle são trocados antes de desenhar (`safe`/`fit`); `ProcessRow::redacted()` esconde a linha de comando.
- Testes que dependem do host (systemd, módulos do kernel, raiz em dispositivo de bloco) saem cedo quando a máquina não os tem, para rodar em contêiner. Nenhum teste roda gerenciador de pacotes de verdade: usam ferramentas falsas no `PATH`.
- A tela é desenhada por um `Canvas` próprio, não por widgets do FTXUI: o desenho vira função pura de `App` para células, testável como texto, e o FTXUI fica restrito a modo raw, eventos e pintura.
- Nomes de scope de container (`libpod-`, `docker-`, `cri-containerd-`, `crio-` + `.scope`) seguem o driver de cgroup do systemd; `<a confirmar>` contra a documentação de cada runtime antes de depender disso fora do systemd.
- Atualizar pacote isolado no Arch deixa o sistema parcialmente atualizado: os repositórios só têm a ação "atualizar tudo" (`sudo pacman -Syu`); o AUR permite escolher pacotes. A senha nunca passa pelo programa: o comando roda no terminal real.
- A lista de upgrades prefere `checkupdates` (lê cópia temporária do banco, lista fresca sem sincronizar o sistema) e cai para `pacman -Qu`, avisando que pode estar desatualizada.
- Depois de uma atualização longa a thread amostradora acumulou amostras: a sessão as consome antes de mostrar o resultado, senão a mensagem some na hora.
- Ao ordenar ou inverter, o cursor vai para a primeira linha: a janela segue o cursor, e um cursor no meio da lista escondia o efeito da ordenação.
- Sem rollback automático: reverter um sistema é destrutivo demais. O Doctor cria o snapshot e, se algo der errado, só aponta o comando de restauração (`snapper rollback`, `timeshift --restore`).
- As notícias do Arch vêm do feed RSS oficial por `curl` (10 s), lidas por um leitor próprio e tolerante no núcleo; sem rede, o Doctor diz isso e segue com o resto.
- No Pacman, `s`, `p`, `d` e `x` têm outro significado que nas demais abas (snapshot, merge, diff, reinício); o tratamento de teclas da `App` as resolve antes das globais.
- Sem biblioteca de JSON: `core/json` escreve e lê só o que o programa produz (inteiros, decimais com até duas casas, strings, arrays, objetos), com limite de profundidade 32. O que não for isso é recusado, não arredondado.
- Renice e afinidade valem por thread no Linux: as funções percorrem `/proc/[pid]/task`. Não existe forma com pidfd; a hora de início é conferida logo antes (risco residual de milissegundos, com efeito só em prioridade ou máscara).
- Processos com capabilities de arquivo (ex.: `kwin_wayland`) escondem `/proc/[pid]/exe` e ficam com pacote `—`; não foi adotado fallback por `argv[0]` porque o próprio processo controla esse texto.
- O executável se chama `borbaterminal` (sem hífen) para não colidir com outro programa no `PATH`; o pacote, o projeto e o diretório de configuração usam `borba-terminal`.
- A filtragem na tela converte maiúsculas só em ASCII (a v3 usava minúsculas Unicode): letras acentuadas diferenciam caixa.
- `<a confirmar>`: publicação no AUR, a compilação dos PKGBUILDs com `makepkg` depois da migração e o resultado da primeira execução do workflow de CI (repositório: github.com/AF2B/borba-terminal).
