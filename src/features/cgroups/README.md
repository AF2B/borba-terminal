# cgroups

What each systemd service, scope and slice uses as a whole: CPU, memory, disk I/O and process
count, read from cgroup v2. Shown in the Cgroups tab.

| File | Layer | What it is |
|---|---|---|
| `cgroup.hpp/.cpp` | core | `CgroupKind`, parsers of `cpu.stat`, `memory.current`, `io.stat`, `pids.current`, the CPU rate, unit-name unescaping |
| `read.hpp/.cpp` | sources | `read_cgroups`: walks `/sys/fs/cgroup` and reads the counters |
| `view.hpp/.cpp` | tui | which rows the tab shows (units or slices) and in what order |
| `screen.hpp/.cpp` | tui | the tab's drawing |
| `*_test.cpp` | | tests of the files above, next to them |
| `CMakeLists.txt` | | which file belongs to which library |

Still outside this folder (they belong to the program as a whole, and move when their own
parts are split up):

- `CgroupRow` in `tui/model.hpp`, the field `Model::cgroups`
- the rates between two readings: `ModelBuilder::cgroup_rows` in `app/model_builder.cpp`
- the keys `v` and `s` of the tab: `App::handle_cgroup_char` in `tui/app.cpp`
- the JSON of snapshots, recordings and exports: `app/snapshot.cpp`, `app/recording.cpp`,
  `app/export.cpp`
