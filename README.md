# borba-terminal

A native Linux terminal toolbox, made for Arch and Arch-based distributions: processes, services, packages and containers on one screen. The executable is `borbaterminal`.

Website: <https://af2b.github.io/borba-terminal/>

One screen for processes, systemd services, pacman, sockets, boot time, the system journal, GPUs and containers. It reads `/proc`, `/sys` and cgroup v2 directly: no daemon, no GUI. One C++23 binary.

## What it shows

| Tab | Content |
|---|---|
| Processes | CPU, memory, threads, owner, the application name (`Brave`, not a pile of helper processes), systemd unit, owning package, full command line. Sort, filter, tree view, signals, renice (priority), CPU affinity. `Enter` opens everything known about the process: files, sockets, limits, memory. |
| Services | systemd units with failures first, the journal of the selected unit, start / stop / restart. |
| Pacman | Pending upgrades (fresh with `checkupdates`, otherwise from the local database), AUR upgrades for every `yay` or `paru` installed, orphans, running versus installed kernel, leftover `.pacnew` files, processes using replaced libraries. `u` chooses what to update; `D` opens the Update Doctor. |
| Network · Disk | Throughput per interface and disk, fill level of each filesystem. |
| Connections | Every TCP and UDP socket with the process that owns it. |
| Boot | `systemd-analyze` summary and the slowest units. |
| Logs | Errors and warnings of the system journal since boot. |
| GPU | AMD, Intel and NVIDIA cards: load, video memory, temperature. |
| Containers | Podman and Docker containers, running or stopped, with the CPU and memory of their processes. Start, stop, restart, remove and read logs. |
| Cgroups | What each systemd service, scope and slice uses as a whole: CPU, memory, disk I/O and process count, read from cgroup v2. Heaviest first, or the slice tree. |
| Recording | Time machine: keeps the last minutes of the machine in memory, lets you step back through them and save them as JSON Lines. Off until you turn it on. |

The top of the screen always shows per-core CPU, memory, swap, pressure stall (PSI), load, uptime and temperature. When a reading goes over its threshold (CPU, memory, swap, pressure, temperature, failed units) the header lists it in red, whatever tab is open.

## Features at a glance

| Feature | What it does | How to use it |
|---|---|---|
| Process table | CPU, memory, threads, owner, application name, unit, owning package, command line | Processes tab (`1`); the `APP` column shows from 100 columns wide, and `/` finds a process by that name |
| Sort and filter | Order by CPU, memory, PID or command; filter by command, user, unit or package | `s`, `r`, `/`, click a column title |
| Tree view | Processes arranged by parent | `t`, `--tree` |
| Process details | Open files, sockets, limits, memory | `Enter` |
| Signals | SIGTERM, SIGHUP, SIGKILL, with confirmation; never hits a reused PID | `K` |
| Priority (nice) | Change how the CPU is shared, -20 to 19, on every thread | `n` |
| CPU affinity | Choose the cores a process may run on | `c` |
| Services | systemd units, failures first; journal; start, stop, restart | Services tab (`2`), `l`, `a` |
| Pacman | Pending upgrades, orphans, kernel versus installed, `.pacnew`, stale libraries | Pacman tab (`3`) |
| Package updates | Whole-repository upgrade, AUR per helper (`yay`, `paru`), on the real terminal | `u` on the Pacman tab |
| Update Doctor | Arch news since the last upgrade, disk space, snapshot before updating, `.pacnew` diff and merge, service restarts | `D`, `s`, `d`, `p`, `x` on the Pacman tab |
| Network and disk | Throughput per interface and disk, filesystem fill | Network · Disk tab (`4`) |
| Connections | Every TCP and UDP socket with its owning process | Connections tab (`5`) |
| Boot | Startup summary and slowest units | Boot tab (`6`) |
| Logs | System journal errors and warnings since boot | Logs tab (`7`) |
| GPU | AMD, Intel and NVIDIA load, video memory, temperature | GPU tab (`8`) |
| Containers | Podman and Docker: list, start, stop, restart, remove, logs | Containers tab (`9`), `a`, `l` |
| Alerts | Header lists readings over their threshold on any tab | `[alerts]` in `config.toml` |
| Alert actions | Desktop notification and a command when an alert lasts long enough; adjust everything on screen | `,` on any tab, `borbaterminal alerts set` |
| Per-service view | Totals per systemd unit instead of per process (one line for all of a browser's processes) | Cgroups tab (last one, reach it with `Tab`, `Shift+Tab` or a click): `v` units/slices, `s` ordering, `e` export |
| Time machine | Record while the screen is open; browse the past; export it; optionally keep everything in a file | Recording tab (`0`): `g` on or off, `m` mode, `+` `-` window, `Enter` browse, `e` export |
| Mouse | Click tabs, column titles and rows; wheel moves the selection | on by default, `--no-mouse` |
| Export | Save the tab being shown as JSON | `e` |
| Snapshot | One sample as JSON on standard output | `borbaterminal snapshot` |
| Record and replay | Save samples to a file and play them back, paused or stepped | `borbaterminal record`, `borbaterminal replay` |
| Pause | Freeze the screen | `Space` |
| Themes | Borba truecolor palette or the terminal's 16 colors | `--theme`, `theme` in `config.toml` |
| Completions and manual | Shell completions and a man page | `borbaterminal completions`, `borbaterminal man` |

## Install

From source (GCC 16 or newer, CMake 3.28 or newer, Ninja):

```bash
make install            # builds the release preset and installs `borbaterminal` under ~/.local/bin
make install PREFIX=/usr/local
```

FTXUI, CLI11 and toml++ are used from the system when installed and fetched at a pinned tag otherwise.

Arch packaging drafts live in `packaging/arch` (release) and `packaging/arch/borba-terminal-git` (development version). They are not published to the AUR yet and have not been built with `makepkg` since the move to C++.

## Use

```bash
borbaterminal                      # open the screen (same as `borbaterminal top`)
borbaterminal --tree               # start with processes as a tree
borbaterminal --interval-ms 500    # sample twice per second
borbaterminal --theme ansi         # use the terminal's own 16 colors
borbaterminal --no-mouse           # leave the mouse to the terminal
borbaterminal completions zsh      # print a completion script (bash, zsh, fish)
borbaborbaterminal man > borbaterminal.1     # print the manual page
```

For scripts and later analysis:

```bash
borbaterminal snapshot                         # one sample as JSON on standard output
borbaterminal snapshot --with-commands         # ... including full command lines
borbaterminal record trace.jsonl -n 120        # 120 samples to a new file (JSON Lines)
borbaterminal replay trace.jsonl               # look at it on screen; Space pauses, ←/→ step
```

### Commands

| Command | What it does |
|---|---|
| `borbaterminal [top]` | Open the screen on the live machine |
| `borbaterminal snapshot [--with-commands]` | Take one sample, print it as JSON and exit |
| `borbaterminal record <FILE> [-n <SAMPLES>] [--with-commands]` | Record samples (default 60, one per interval) to a new JSON Lines file |
| `borbaterminal replay <FILE>` | Open the screen over a recording |
| `borbaterminal completions <SHELL>` | Print a completion script (`bash`, `zsh`, `fish`) |
| `borbaterminal alerts show` | Print the alert settings in force |
| `borbaterminal alerts set <KEY> <VALUE>` | Change one alert setting and keep it (see Alerts) |
| `borbaterminal man` | Print the manual page |
| `borbaterminal --help`, `borbaterminal <COMMAND> --help` | Show help |

### Options

| Option | Meaning | Default |
|---|---|---|
| `--config <PATH>` | Configuration file | `$XDG_CONFIG_HOME/borba-terminal/config.toml` |
| `-i`, `--interval-ms <MS>` | Time between samples, 200 to 10000 | 1000 |
| `--theme <borba\|ansi>` | Palette | `borba` |
| `-t`, `--tree` | Start with processes as a tree | off |
| `--no-package` | Hide the package column | shown |
| `--no-mouse` | Leave the mouse to the terminal | captured |
| `-V`, `--version` | Print the version | |
| `-h`, `--help` | Print help | |

### Keys

| Key | Action |
|---|---|
| `↑` `↓` `j` `k` | move |
| `1` – `9`, `0`, `Tab` | switch tab (`0` is the tenth, Recording; the eleventh, Cgroups, has no digit) |
| `Enter` | details of the selected process |
| `s` / `r` | next sort column / reverse order (the cursor goes back to the first row) |
| `/` | filter by command, user, unit or package |
| `t` | tree view |
| `p` | show or hide the package column |
| `K` | send a signal (SIGTERM, SIGHUP, SIGKILL) after confirmation |
| `n` / `c` | renice / choose the CPUs of the selected process |
| `a` | restart, stop or start the selected service; start, stop, restart or remove the selected container |
| `l` | journal of the selected service, or logs of the selected container |
| `u` | Pacman tab: choose what to update (repositories, AUR helpers) |
| `D` | Pacman tab: Update Doctor, what to know before and after updating |
| `s` / `d` / `p` / `x` | Pacman tab: take a snapshot / diff the `.pacnew` files / merge them with `pacdiff` / restart the services that use a replaced library |
| `,` | alert settings: levels, duration, notification and command |
| `e` | export the tab being shown to a JSON file |
| `R` | rebuild the report of the current tab |
| `Space` | pause |
| `←` `→` | previous / next sample while replaying a recording |
| `q`, `Ctrl+C` | quit |

With the mouse: click a tab, a column title (sorts; click again to reverse) or a row; the wheel moves the selection.

### Priority (nice)

`n` sets the *nice* value of the selected process, from -20 to 19. It decides who goes first when processes compete for the CPU: a higher number makes the process more polite and yields to the others, 0 is normal, -20 is the most favored. It does not cap CPU use; an idle machine lets a nice-19 process use everything.

Typical use: give a heavy job (a build, a backup) `nice 10` or more so the rest of the machine stays responsive. Lowering priority is always allowed for your own processes; raising it (a negative value) needs root. The value is applied to every thread of the process, because Linux keeps it per thread.

### Exporting

`e` writes the tab you are looking at to `borba-terminal-<tab>-<YYYYMMDD-HHMMSS>.json` (UTC) in the directory where `borbaterminal` was started, keeping the filter and order you see. Command lines are never written. The file is readable by its owner only, and an existing file is never overwritten. For scripts, `borbaterminal snapshot` prints a whole sample instead.

### Updating packages

`u` on the Pacman tab lists what can be updated: the official repositories as **one** full upgrade (`sudo pacman -Syu`, never one package at a time, because a single-package upgrade leaves Arch half-upgraded), and for each installed AUR helper (`yay`, `paru`) either everything or a package choice. The command then runs on your real terminal, so `sudo` asks for the password there and `borbaterminal` never sees it; when it ends, press Enter to come back and the report refreshes.

### Update Doctor

`D` on the Pacman tab writes up what to know **before** you update: the Arch news published since your last full upgrade (an announcement that needs a manual step is marked with `!`), free space on `/` and in the package cache, whether `snapper` or `timeshift` is installed, and what is pending. It also lists what to do **afterwards**: reboot when a newer kernel is installed, the services that still run with a replaced library, and the `.pacnew` files to review.

From there: `s` takes a snapshot, `u` offers "snapshot, then update repositories" (the upgrade runs only if the snapshot worked), `x` restarts the affected services, `d` shows what changed in each `.pacnew` and `p` merges them with `pacdiff`. All of these run on your real terminal, so `sudo` asks for the password there. Rollback is never automatic: restore a snapshot yourself with `snapper rollback` or `timeshift --restore`.

The news comes from `archlinux.org` through `curl` (10-second limit); offline, the Doctor says so and still reports everything else.

### Alerts

The header lists every reading over its level, on any tab. Two more settings turn an alert into something that happens: it can **notify the desktop** (`notify-send`) and **run a command**, once the level has held for a while and not more often than a pause allows.

Press `,` on any tab to adjust everything without leaving the program. Changes show at once; `Enter` saves, `Esc` goes back, `t` fires the notification and the command once with sample values so you can see them work. `↑↓` choose a row, `←→` adjust by a step, `e` types a value (digits start typing by themselves).

The same from the command line:

```bash
borbaterminal alerts show                          # every setting in force
borbaterminal alerts set cpu 85                    # CPU level, percent
borbaterminal alerts set sustain 30                # must hold for 30 s
borbaterminal alerts set notify on                 # desktop notification
borbaterminal alerts set command 'logger -t borba "{kind} {value} (limit {threshold}): {top}"'
```

Keys: `cpu`, `memory`, `swap`, `pressure`, `temperature`, `sustain`, `cooldown`, `notify`, `command`. Values are checked like in the configuration file and refused with the accepted range.

The command is a program and its arguments, **run without a shell**; double quotes keep spaces inside one argument. In an argument, `{kind}` (what the alert is about), `{value}` (the reading), `{threshold}` (the level) and `{top}` (the three heaviest processes for that resource) are replaced. It gets no input, its output is dropped, and it is ended after 10 seconds. Nothing runs while a recording is shown. A `cooldown` of 0 fires on every sample while the alert lasts.

What you adjust is kept in `~/.local/state/borba-terminal/settings.toml` (`$XDG_STATE_HOME/borba-terminal/settings.toml`), never in your `config.toml`, and lies over it key by key. Command-line flags still win.

### Configuration

`~/.config/borba-terminal/config.toml` (or `$XDG_CONFIG_HOME/borba-terminal/config.toml`); see `packaging/config.example.toml`. Every key is optional, unknown keys are rejected, and command-line flags win over the file. The `[alerts]` table sets the level at which each reading raises an alert.

| Key | Meaning | Default |
|---|---|---|
| `interval_ms` | Time between samples, 200 to 10000 | 1000 |
| `theme` | `"borba"` or `"ansi"` | `"borba"` |
| `tree` | Start with processes as a tree | `false` |
| `show_package` | Show the owning package column | `true` |
| `mouse` | Capture clicks and the wheel | `true` |
| `history` | Samples kept for sparklines, 8 to 600 | 60 |
| `[alerts] cpu_percent` | Machine-wide CPU usage that raises an alert, 1 to 100 | 90 |
| `[alerts] memory_percent` | Memory in use, 1 to 100 | 90 |
| `[alerts] swap_percent` | Swap in use, 1 to 100 | 90 |
| `[alerts] pressure_percent` | Pressure stall (PSI, 10-second average), 1 to 100 | 20 |
| `[alerts] temperature_celsius` | CPU temperature, 30 to 120 | 85 |
| `[alerts] sustain_seconds` | How long a level must hold before the actions fire, 0 to 3600 | 0 |
| `[alerts] cooldown_seconds` | Shortest pause between two firings of the same alert, 0 to 86400 | 300 |
| `[recorder] enabled` | Record while the screen is open | `false` |
| `[recorder] mode` | `rolling` keeps only the window; `permanent` also writes every sample to a file | `rolling` |
| `[recorder] window_seconds` | How far back the in-memory queue reaches, 30 to 3600 | 180 |
| `[recorder] max_megabytes` | Cap on the permanent file, 1 to 4096; at the cap recording goes back to rolling | 256 |
| `[recorder] kept_processes` | Processes kept per sample, by CPU and separately by memory, 5 to 200 | 40 |
| `[alerts] notify` | Desktop notification (needs `notify-send`) | `false` |
| `[alerts] on_alert` | Command to run, as a list of words | `[]` |

## Requirements

- Linux with cgroup v2 and `pidfd` support (kernel 5.3 or newer).
- A terminal; truecolor is recommended, `--theme ansi` works without it.
- Optional: `curl` for the Arch news, `snapper` or `timeshift` for snapshots, `pacman-contrib` (`pacdiff`) to merge `.pacnew` files, `systemd` for the Services and Boot tabs, `pacman` for the Pacman tab and package names, `pacman-contrib` (`checkupdates`) for a fresh upgrade list, `yay` or `paru` for AUR upgrades, `nvidia-smi` for NVIDIA readings, `podman` or `docker` for the Containers tab.
- Starting and stopping services needs privileges: `systemctl` runs without asking for a password, so an unprivileged attempt fails with the reason. Raising a process's priority needs root; lowering it never does.

## Privacy and safety

- Command lines can hold secrets. They are shown on screen only, and every printable form meant for logs (`redacted()`) leaves them out.
- Text that comes from other processes, the journal or the filesystem is stripped of control characters before drawing, so it cannot inject terminal escape sequences.
- A signal is sent only to the process you picked: the target is pinned with a pidfd and its start time is checked, so a reused PID is never hit. Renice and CPU affinity check the start time right before the change (the kernel offers no pidfd form of those calls).
- `snapshot` and `record` leave command lines out unless `--with-commands` is given. A recording is created readable by its owner only, and an existing file is never overwritten.
- While replaying a recording, actions that would change the machine are refused. Tabs that read the machine on demand (Pacman, Connections, Boot, Logs, GPU, Containers) show the current machine, not the recording.
- The details of a process (open files, sockets) and the journal are shown on screen only, and kept out of every printable form meant for logs.
- Container names and package names are validated before any command is built, and commands are run without a shell. Container actions and updates are refused while replaying a recording.

## Development

`make` lists every target. The ones used day to day:

```bash
make build               # configure and build (PRESET=release by default)
make test                # unit tests
make check               # clang-format, clang-tidy (warnings are errors), build, tests
make format              # rewrite the sources in the project style
make bench               # parser benchmarks
make test PRESET=asan    # address and undefined-behavior sanitizers
make test PRESET=tsan    # thread sanitizer
```

Architecture notes for contributors are in [CONTEXT.md](CONTEXT.md).

## License

MIT OR Apache-2.0, at your option. See `LICENSE-MIT` and `LICENSE-APACHE`.
