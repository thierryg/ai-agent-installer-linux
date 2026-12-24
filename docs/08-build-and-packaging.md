# Build and packaging

## Targets

`make` installs the missing minimal dependencies, then builds. When everything is present, `deps` does nothing and asks for no password. `make help` lists the targets.

| CMake option | Effect |
|---|---|
| `AAM_BUILD_TESTS` | Build the tests (needs GoogleTest) |
| `AAM_SANITIZE` | AddressSanitizer, LeakSanitizer, UBSan |
| `AAM_COVERAGE` | Coverage instrumentation |
| `AAM_WERROR` | Warnings are errors |

## Dependencies

Build and run: GCC 12, CMake 3.22, Qt 6.2 (Widgets, Network, SVG), SQLite 3 with FTS5, libsecret, libarchive. Optional, for the end-of-task announcements: a sound player (`pw-play`, `paplay` or `aplay`), `notify-send`, eSpeak NG and Python virtual environments; the installation continues without them. `scripts/deps.sh --print` gives the package names of the current distribution.

Optional at run time: Bubblewrap (sandbox), polkit (system-wide installation), a Secret Service provider (API keys), the AppIndicator extension on GNOME.

## install.sh

1. Detects the distribution and the desktop.
2. Installs the missing packages with the package manager.
3. Builds as the current user.
4. Stages the files, writes the manifest, copies them to `~/.local` or `/usr/local`.
5. Asks whether to start with the desktop session, and whether to start now.

Root is used only for the packages and, with `--system`, for the copy.

## uninstall.sh

Reads the manifest and removes exactly its files, the autostart entry and, on request, the managed agents and the data. The files of the agents and the packages of the distribution stay. A path of the manifest outside the installation prefix is ignored.

## Documentation

`python3 tools/md2pdf.py` assembles `docs/NN-*.md` into `docs/AI-Agent-Manager-Architecture.pdf`. The diagrams are written in Mermaid, which GitHub displays directly; their images are kept in `docs/assets/diagrams`, so that the PDF needs only pandoc and WeasyPrint. A modified diagram is drawn again with `mmdc` or, if absent, with the official Docker image.
