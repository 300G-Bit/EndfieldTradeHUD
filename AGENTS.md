# ObsidianDraft — Engineering & Agent Guidelines

ObsidianDraft (`黑曜石图纸`) is a native C++20 (`Direct3D 11` + `DirectWrite`) OKX paper trading terminal built on **LoopUI**.
Its local SDK path lives in `loopui.json`. Make application changes under `src/` and `tests/`, not inside the SDK.

---

## 1. Hard Safety Invariant (`SIM-ONLY // ZERO LIVE WRITE`)

- **Physical Live-Order Isolation**: This application is strictly a **local paper-trading simulator**. Never add live trading, order placement/cancellation, leverage mutation, or fund transfer calls against OKX or any exchange.
- **Read-Only OKX CLI & REST API Allowlists**:
  - Subprocess calls to `okx` (`okx_cli_proc_win32.cpp` / `okx_cli_win32.cpp`) are restricted by a compile/runtime allowlist to read-only inspection and browser OAuth device login only:
    - `auth status --json`
    - `auth login --manual --site <global|eea|us|tr>`
    - `account balance-all --json`
    - `account positions --json`
    - `account fees --instType SPOT --json`
    - `account fees --instType SWAP --json`
  - Signed OKX API Key calls (`okx_api_win32.cpp`, DPAPI-encrypted at rest) are restricted to strictly read-only `GET` paths only:
    - `/api/v5/asset/asset-valuation?ccy=USDT`
    - `/api/v5/account/balance`
    - `/api/v5/asset/balances`
    - `/api/v5/account/positions`
    - `/api/v5/account/trade-fee?instType=SPOT`
    - `/api/v5/account/trade-fee?instType=SWAP`
- All public market feeds (WebSocket `/ws/v5/public` incl. `bbo-tbt`/`books`/`trades`/`tickers`, `/ws/v5/business` incl. `trades-all`/`candle*`, REST `/api/v5/market/*`, `/api/v5/public/*`) are strictly read-only.

---

## 2. Architecture & Four-Layer Downward Dependency Rules

Follow LoopUI's strict downward layering (`app.cpp` -> `ui/` -> `services/` -> `engine/` -> `core/`). Never introduce upward or cyclic dependencies.

```text
src/
├── core/        # Pure POD types, math/formatters, i18n (.h + .cpp); zero UI/network/OS deps
├── engine/      # Pure paper-trading ledger, FIFO queue matching (paper_book_exec.cpp, paper_match_loop.cpp), risk, technicals, candle_vault (.obk), persistence (+ paper_storage_prefs.cpp); zero UI/network deps
├── services/    # External I/O & platform backends (okx/ incl. okx_l2_book/okx_candle_cache/okx_engine_apply, window_placement*, indicator_satellite* IPC v8); OS headers isolated to *_win32.cpp
├── ui/          # Modular Industrial v3 theme (theme/obsidian_theme.h, theme/theme_motion.cpp), charts/10 sub-indicators/orderbook (+ orderbook_tape.cpp)/step-wall depth (chart/), UI panels (panels/ incl. blotter_orders.cpp, order_preview_telemetry.cpp, settings_workspace.cpp)
└── app.cpp      # Thin App::Configure/Initialize/Begin/Build/End/Shutdown orchestrator (~220-350 lines)
tests/
├── app.test                      # End-to-end LoopUI automation suite (Top-Chart/Bottom-3-Deck, 10 sub-indicators, detach/dock, blotter, settings)
├── hardening.test                # Execution, workspace & Live-guard regression suite (ConfirmBand FocusScope, SWAP margin/ReduceOnly, TIF/Stop, indicators, font stacks)
├── engine_tests.cpp              # Headless C++20 deterministic unit tests (ObsidianEngineTests via CTest)
├── stream_vault_tests.cpp        # L2 BBO overlay/seq-gap, UTC+8 bucketing, pyramid roll-up, gap-healing merge & .obk vault corruption tests
└── matching_microstructure_tests.cpp # FIFO queue-ahead, partial fills, GTC/IOC/FOK, depletion, Stop-Market/Limit OCO, tiered MMR, Preview/EffectiveBook/ToastRing & SymbolStats tests
```

### Layering & Isolation Rules

1. **OS Header Isolation**: Only `*_win32.cpp` files (under `services/`) may `#include <windows.h>`, `<winhttp.h>`, or `<dwmapi.h>`. Keep `core/`, `engine/`, `ui/`, and `app.cpp` portable and free of Win32 macros.
2. **Header Hygiene**:
   - Public module contracts live in `<module>.h`; intra-module shared declarations live in `<module>_internal.h`; file-private helpers live in an anonymous `namespace {}`.
   - Keep headers lean (PODs, enums, function declarations). Never put multi-hundred-line string tables or business logic implementations in headers.
3. **File-Size Budget & Modular Discipline**:
   - **Target size**: `300-600` lines per `.cpp` file.
   - **Hard cap**: `<= 800` lines for every `.cpp` file (`src/app.cpp <= 400` lines).
   - **Decomposed 4-layer baseline**: All modules live cleanly under `src/core/`, `src/engine/`, `src/services/okx/`, `src/ui/{theme,chart,panels}/`, and thin `src/app.cpp`, using canonical `src/`-rooted `#include` paths. Do not introduce monoliths — split new capabilities into focused modules within the owning layer.

---

## 3. LoopUI C++20 Coding Standards

Aligned with LoopUI's Data-Oriented / Orthodox C++20 style (`loopui/docs/architecture.md`):

- **Paradigm**: Prefer `namespace` + POD `struct` + free functions over class hierarchies. No C++ exceptions. Avoid STL containers (`std::vector`, `std::string`, `std::map`) in core/UI hot paths; use LoopUI's `SArena`, `SArray`, `SString`, `SChar`, and fixed-capacity POD arrays.
- **Arena Lifetime Contract**:
  - `UI::GetArena()` resets every frame (Debug builds trap stale reads via `SArena_GuardResets`). Use it only for per-frame text, paths, and transient scratch buffers.
  - `SArena_BeginScratch()` / `SArena_EndScratch()` for scoped temporary work.
  - `permanentArena` (passed to `App::Initialize`) for app-lifetime state; zero large arena-allocated PODs (`EngineState`, `AppState`) in-place via `memset` rather than `*ptr = {}` stack temporaries.
  - Zero raw `new` / `delete` / `malloc` / `free` in application code.
  - Validate core POD structs with `static_assert(__is_trivially_destructible(...))`.
- **Formatting & Warnings**:
  - Format C++ with `.clang-format` (`D:\tools\llvm\bin\clang-format.exe`, Allman braces, 4-space indent, `NamespaceIndentation: All`, `PointerAlignment: Left`, `ColumnLimit: 140`, `SortIncludes: Never`).
  - Treat every compiler warning as an error (`LOOPUI_WARNINGS_AS_ERRORS=ON`).

---

## 4. Runtime Performance, Shutdown & Visual Contracts

- **Instant Clean Exit (`<100 ms` steady-state)**:
  - Every background thread and subprocess tree must support immediate cancellation on `App::Shutdown()` (before LoopUI destroys the window).
  - Windows CLI child trees (`cmd.exe` -> `node.exe`) and detached native OS satellite processes (`--satellite-ind=<0..9>` and `--satellite-deck=<0..2>`) must run inside Win32 Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) terminated atomically on shutdown so blocking `ReadFile` / `Tasks::Cancel` calls unblock immediately with zero orphan processes.
- **Zero-Wasted-Frames & 0% Idle CPU**:
  - Do **not** call `UI::RequestNextFrame(...)` inside `EventQueue::Call` handlers or `App::Begin()` when those callbacks already woke the current frame (that queues a redundant back-to-back frame).
  - Smooth damped animations must have sensible pixel-scale convergence epsilons so rendering settles cleanly to 0% idle CPU.
- **Obsidian Theme & GPU Discipline**:
  - Keep `Radii = { 0, 0 }`, opaque `SurfaceControl`, `Elevation::Control = {}`, and `BorderHighlight = Color(0, 0, 0, 0)` so controls avoid unnecessary `LoopUIDrawFlagShadowCutout` passes and extra translucent border batches.
  - Preserve LoopUI's default `PixelSnapping(true)` on UI elements/canvases so `1px` strokes, chamfer rings, and DirectWrite glyphs snap cleanly without subpixel AA shimmer, and use integer `1px` `FillRect` segments for axis-aligned dashed rules.
  - Maintain `Hover` and `Pressed` alpha `< 255` (LoopUI theme contract).

---

## 5. Build, Verification & Agent Workflow

### Windows Toolchain Environment

Set these variables before running `loopui` CLI commands directly (already configured in `run.ps1`):

```powershell
$env:LOOPUI_LLVM_ROOT = 'D:\tools\llvm'
$env:LOOPUI_MSVC_ROOT = 'D:\VisualStudio\VC\Tools\MSVC\14.51.36231'
$env:LOOPUI_CMAKE     = 'D:\tools\cmake\bin\cmake.exe'
$env:LOOPUI_NINJA     = 'D:\tools\ninja\ninja.exe'
$env:PATH             = "D:\tools\llvm\bin;D:\tools\cmake\bin;D:\tools\ninja;$env:PATH"
```

### Standard Verification Gate (Run Before Every Commit)

Always drive and verify UI changes via `loopui` CLI (`%LOCALAPPDATA%\loopui\bin\loopui.exe`):

```powershell
loopui stop                                # 1. Stop any active session on Windows before linking
loopui test                                # 2. Build Debug + run all UI tests in tests/*.test
cmake --build build/cmake/windows-x64 --config Debug --target ObsidianEngineTests
ctest --test-dir build/cmake/windows-x64 -C Debug -R ObsidianEngineTests --output-on-failure
loopui start --no-build --size 1480x920    # 3. Spot-check layout diagnostics across workspace & settings
loopui query --diagnostics                 #    Must return []
loopui click btn_open_settings --wait
loopui click btn_set_font_bundled --wait
loopui query --diagnostics                 #    Must return []
loopui click btn_set_font_native --wait
loopui click btn_open_settings --wait
loopui query --diagnostics                 #    Must return []
loopui stop                                # 4. Always stop when done
loopui build --config Release              # 5. Build clean Release (AutomationMode::Off under NDEBUG)
```

- Never run `loopui view` from an automated agent (it opens a blocking window).
- Automation is runtime opt-in (`config.Automation = Host::AutomationMode::Launch` guarded by `#if !defined(NDEBUG)` in `src/app.cpp`), so Release binaries ship with `AutomationMode::Off`.
- Query LoopUI API documentation directly with `loopui docs <topic|symbol> --raw`.
