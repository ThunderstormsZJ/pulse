# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Authoritative working agreement

`AGENTS.md` is the binding process contract for this repository; read it before starting work. Its key constraints:

- Do not fake delivery or measurements. A successful compile is not functional verification. Verify the real production path for the change's impact area, and report the commands, samples, failures, results and unverified boundaries. Never delete or weaken tests, pick favorable measurements, or claim unmeasured speedups.
- Work within the current request and diff. Preserve unrelated uncommitted changes; do not opportunistically refactor or fix unrelated problems.
- Verify in proportion to impact. Build only affected targets and run only directly related tests. Do not default to `build_release.bat`, the full `--selftest` suite, or every test executable. Widen only when a shared/infrastructure change makes the blast radius genuinely unclear, and say why first.
- Keep blocking filesystem, index, preview-provider and Shell COM work off the UI thread; put it in worker tasks or a helper process.
- Keep implementation in the owning module. Split features into focused `.h/.cpp` files rather than growing `app_main.cpp` or other catch-alls.
- No subagents for simple edits/builds. When agents are warranted, use non-inheriting-context work packages (`fork_turns="none"` equivalent) with explicit scope and acceptance criteria.

## Build, test and tooling

Requires an x64 Visual Studio developer prompt (MSVC v143), CMake 3.25+, Ninja, and a Windows SDK. Rust targets additionally need `cargo`; Python 3 is needed for l10n and packaging.

```powershell
# Configure once
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release

# Build the main UI process (default iteration target)
cmake --build build --target pulse

# Build a test by name
cmake --build build --target pulse_preview_test
.\build\pulse_preview_test.exe
```

- `pulse` → `pulse.exe` (UI). Helper processes: `pulse_index` → `Pulse.Index.exe`, `pulse_content` → `Pulse.Content.exe`, `pulse_preview` → `Pulse.Preview.exe`, `pulse_document` → `Pulse.Document.exe`, `pulse_ai` → `Pulse.AI.exe`, `pulse_shell` → `pulse_shell.exe`, `pulse_elevated`, `pulse_hotkey_broker`, `pulse_integration`.
- Tests are console executables printing `[PASS]`/`[FAIL]`; there is no ctest runner. They are defined individually in `CMakeLists.txt` (or `cmake/*.cmake`), so a new test-main file needs an explicit `add_executable` target. Most are in `src/bench/`.
- Optional headless suite: configure with `-DPULSE_WITH_SELFTEST=ON`, then run `.\build\pulse.exe --selftest` and wait for exit. `PULSE_WITH_TEST_HOOKS=OFF` removes GUI probes and `--picker-*-test` drivers for shipped builds.
- Full release build: `.\build_release.bat` builds `pulse_package` (only what the installer ships). `.\build_installer.bat` produces `dist\PulseSetup-<version>.exe`; `scripts/build_release_ci.ps1 -Channel windows|win81` is the CI path. Release version comes from `version.txt`.
- Static analysis: `scripts/run_clang_tidy.ps1` (needs `compile_commands.json`). ASan: configure a separate `-B build-asan -DPULSE_ASAN=ON` tree, then `scripts/run_asan_tests.ps1`.

### Localization (must pass CI)

UI text has a single source: `tools/l10n/catalog.tsv` (`name`, `id_name`, `id`, `zh`, `en`, `tw`). Edit only the catalog, then regenerate:

```powershell
python tools/l10n/gen_strings.py
```

Generated outputs (`src/common/string_ids.h`, `localization.h`'s `StringId` enum, `strings.rcinc`, `strings_zh_tw.rcinc`, `zh_hant_table.inc`) are never hand-edited. CI runs:

```powershell
python tools/l10n/gen_strings.py --check
python tools/l10n/check_service_text.py
python tools/l10n/check_no_pick.py
python tools/actions/check_actions.py --strict
```

Product code uses `l10n::Get(l10n::StringId::X)`; `l10n::Pick(L"中文", L"英文")` is rejected by CI. Runtime-composed fragments use `l10n::Cn`/`HantText`. Helper-process strings must also get English entries in `src/common/service_text.cpp`. Existing string IDs never change number.

`tools/actions/check_actions.py` requires every action to be registered for menus, the command palette, and the assistant.

## Architecture

### Process model

Pulse is deliberately multi-process so parsing, COM and blocking I/O cannot stall the UI:

- **`pulse.exe`** — Win32 + Direct2D + DirectComposition UI process. Owns windows, panes/tabs, navigation, preferences, assistant UI, and the lightweight index/network query clients.
- **`Pulse.Index.exe`** — full-disk index host, optionally installed as the `PulseIndex` Windows service. Owns MFT/USN scanning and the local index; the UI talks to it through `src/index/index_client.cpp`.
- **`Pulse.Content.exe` / `Pulse.Document.exe`** — content/full-text search agent and document-reader host. PDFium and Office parsing live here, not in the UI.
- **`Pulse.Preview.exe`** — thumbnail/image/video/archive/document decode host, also isolating Shell thumbnail providers.
- **`pulse_shell.exe`** — Shell COM host: recycle/delete/rename, `IFileOperation` transfers, third-party context menus and Explorer verbs. Protocol documented at the top of `src/ipc/protocol.h`; pipe is `\\.\pipe\pulse_shell_<ui-pid>`.
- **`Pulse.AI.exe`** — optional MCP/AI pack host.
- **`pulse_elevated.exe`**, **`pulse_hotkey_broker.exe`**, **`pulse_integration.exe`**, `pulse_start_pin.dll` — authorized elevated operations, elevated shortcut delivery, system integration, Start menu pinning.
- **Dialog takeover** (`dialog_broker`, `dialog_launcher`, `dialog_overlay`, `picker_inprocess`) is the experimental open/save dialog replacement; unsupported targets deliberately fall back to native dialogs.
- **`src/setup`** is the installer bootstrapper; it can register/start `PulseIndex` and removes it on uninstall.

IPC wire formats and transports live in `src/ipc/` (`protocol.h`, `preview_protocol.h`, picker/dialog protocols, `overlapped_pipe.h`, `deadline_pipe.h`). Change a protocol in the header and update every process that links it.

### Source module ownership

| Path | Owns |
| --- | --- |
| `src/app/` | Process/window state, navigation, controllers, preferences, assistant, tabs/panes, actions |
| `src/ui/` | Direct2D rendering, layout, Fluent controls, view models, preview windows, drag/drop, thumbnails |
| `src/fs/` | Directory snapshots/enumeration, watches, recycle, cloud/device paths |
| `src/ops/` | Async operation manager, transfers, delete/recycle, elevation, conflict handling |
| `src/index/` | Query parsing, index client/host, content search, pinyin |
| `src/preview_host/` | Decoders and preview protocol server |
| `src/shell_host/` + `src/shell_bridge/` | Shell COM host and Explorer/dialog integration |
| `src/common/` | Shared helpers, runtime logging, diagnostics, crash reporting, l10n, config JSON |
| `src/bench/` | Test and benchmark mains |
| `native/` | Rust crates (`pulse_hash`, `pulse_archive`) linked as one `pulse_native` static lib |

### UI state model

`app_main.cpp` is the WinMain entry, message loop, input and render dispatcher. `app_core.h` holds process-wide services and stores shared by every top-level window (`AppCore`), while `app_state.h` holds per-window UI state (`AppState`) and reaches shared services via `AppState::core`. `window_factory.cpp` creates additional windows on the same core; the first window owns the core for the process lifetime.

Rendering is split into view models (`src/ui/ui_view_model.h`) built by app code and drawn by `MainRenderer` (`ui_renderer.*`). Keep state/mutation in `src/app/` and drawing in `src/ui/`.

`CMakeLists.txt` globs `src/app`, `src/ui`, `src/fs`, `src/ops`, `src/ipc`, `src/index` `.cpp` files into `pulse.exe` with `CONFIGURE_DEPENDS`, minus an explicit exclusion list for helper-host and test-hook sources. New product `.cpp` files are picked up automatically; verify the exclusion regexes if a file must not enter the UI binary. A precompiled header is seeded from `app_state.h` and follows includes transitively; new per-window state headers reachable from it build faster.

### Rust components

`native/` is optional (`-DPULSE_RUST=OFF`). It builds one static library (`pulse_native`) with a C ABI, static CRT, and committed `Cargo.lock` (`--locked`). Every Rust path has a C++ fallback; callers get `PULSE_HAS_RUST_<NAME>=1` and must add `add_dependencies(<target> pulse_native_cargo)`. Code parsing untrusted formats belongs in a helper process rather than `pulse.exe` (see `native/README.md`).

### Logs and diagnostics

Crash logs and runtime JSONL logs live under `%LOCALAPPDATA%\Pulse` (the index service writes under `%PROGRAMDATA%\Pulse`), so installed copies under Program Files can still write. Index service config is `%PROGRAMDATA%\Pulse\index-config.json`. Details: `docs/diagnostics.md`.

## Testing conventions

- Preview cases: `src/bench/preview_test_main.cpp`; operation cases: `src/bench/ops_test_main.cpp`; model/self-test cases: `src/app/selftest_1b2.cpp`.
- Fixtures go under `bench_data/`; use isolated fixtures and never modify the user's files or preferences.
- Add a regression only when it reproduces this bug or pins a real boundary; do not mechanically add tests for low-risk changes.
- For visible UI changes, verify layout at relevant DPI/theme/narrow states and report any visual-verification limit; do not approve clipping, overlap, inconsistent controls or unexplained fallbacks.
