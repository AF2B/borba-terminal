# apps

The name a person would give a running program: `Brave`, `Visual Studio Code`, `Steam`. It fills
the `APP` column of the process table and is found by the `/` filter.

| File | Layer | What it is |
|---|---|---|
| `desktop.hpp/.cpp` | core | reads a `.desktop` file, turns a launcher's unit into an application id, and `AppCatalog`, which finds the name |
| `read.hpp/.cpp` | sources | `load_app_catalog`: reads the `.desktop` files of the XDG data directories and Flatpak |
| `*_test.cpp` | | tests of the files above, next to them |
| `CMakeLists.txt` | | which file belongs to which library |

How a name is chosen, in order:

1. the program the process runs (`brave`) matches the `Exec=` of a menu entry;
2. the unit a launcher made for it (`app-brave\x2dbrowser@….service`) names an entry, by id or by
   `StartupWMClass`; this also names helpers such as a browser's crash handler;
3. the executable's own name, as a last resort.

The program comes first because a program started from a terminal lives in the terminal's unit.

Still outside this folder:

- `ProcessStatics::app` in `sources/statics`: resolved once per process
- `ProcessRow::app` in `tui/model.hpp`, the column in `tui/draw.cpp`, the filter in `tui/app.cpp`
- the JSON of snapshots and recordings: `app/snapshot.cpp`, `app/recording.cpp`
