# EndfieldTradeHUD

**English** | [简体中文](./README.zh-CN.md)

A Windows desktop paper-trading terminal for OKX market data built with C++20 and **LoopUI** (`Direct3D 11` + `DirectWrite`). It runs in Simplified Chinese (`简体中文`) by default, with runtime switching between Chinese / English (`中 / EN`) and Ink (`墨黑`) / Paper (`纸白`) themes.

## Download & Portable Quickstart (`v0.1.0`)

- **Option 1 — Prebuilt Portable Archive (Recommended)**:
  1. Download **`EndfieldTradeHUD-v0.1.0-windows-x64.zip`** (and verify against `SHA256SUMS.txt`) from [GitHub Releases](https://github.com/300G-Bit/EndfieldTradeHUD/releases/tag/v0.1.0).
  2. Extract the archive to any folder (keeping `assets/fonts/` next to `EndfieldTradeHUD.exe` for full authored `HarmonyOS Sans` + `Noto Sans SC` typography) and launch **`EndfieldTradeHUD.exe`**.
  3. **System Requirements**: Windows 10 / 11 (`x64`), Direct3D 11 + DirectWrite GPU support, and [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist).
- **Option 2 — Build From Source**: Requires a local **LoopUI** SDK installation (configured via `loopui.json`), LLVM/Clang + MSVC toolchain, CMake `>= 3.25`, and Ninja (see [Build & Run](#build--run)).

## Features

- **Local-Only Simulation (`SIM-ONLY // ZERO LIVE WRITE`)**
  - **Read-Only OKX Account Bridge (`src/services/okx/`)**: Supports two read-only authentication paths from Settings -> OKX Account:
    1. **In-App Read-Only API Key (`okx_api_win32.cpp`)**: Signs strictly read-only `GET` requests (`/api/v5/asset/asset-valuation`, `/api/v5/account/balance`, `/api/v5/asset/balances`, `/api/v5/account/positions`, `/api/v5/account/trade-fee`) using native Windows `BCrypt` HMAC-SHA256 + `WinHTTP` against the selected regional endpoint (`Global` / `EEA` / `US` / `TR`), with credentials encrypted at rest via Windows DPAPI (`%LOCALAPPDATA%/EndfieldTradeHUD/okx_api_cred.bin`).
    2. **In-App OKX CLI Browser OAuth (`okx_cli_proc_win32.cpp`, `okx_cli_win32.cpp`)**: Initiates `okx auth login --manual --site <global|eea|us|tr>` directly from Settings and runs read-only CLI queries (`auth status`, `account balance-all`, `account positions`, `account fees`) inside a Win32 Job Object so child processes terminate cleanly on exit.
    No live order placement, cancellation, leverage mutation, or fund transfer calls exist in the codebase.
  - **Public Market Data Feeds, Zero-Flicker Startup & Full Catalog (`src/services/okx/`)**: Connects to public OKX v5 WebSocket channels (`okx_ws_win32.cpp`: `/ws/v5/public` and `/ws/v5/business` for `tickers`, 12-level `books`, live `trades`, `candle1m..1D`, `mark-price`, `index-tickers`, `funding-rate`, and `open-interest`) with REST fallback (`okx_rest_market.cpp`, `okx_rest_candles.cpp`). Desktop launches (`!UI::IsAutomated()`) suppress synthetic seed-bar spikes and atomically snap chart Y-scale and L2 depth bars (`HasLiveCandles`, `HasLiveBook`, `CandleResetRevision`) on the exact arrival frame of the 300-bar live snapshot with graceful 1-frame offline seed fallback. Parses live contract specifications (`maxLever`, `minSz`, `ctVal`, `lotSz`, `tickSz`), supports historical candle pagination up to 2,048 bars, and indexes up to 2,048 live OKX USDT `SWAP`/`SPOT` instruments including US stock tokens (`instCategory=3`) and metals.
- **Simulation Mode, Blotter v2 Analytics & Live Read-Only Telemetry (`src/engine/`, `src/ui/panels/`)**
  - **Simulation Mode (Custom Capital)**: Local paper ledger with arbitrary user-configurable initial USDT capital (adjustable and resettable anytime in Settings).
  - **Live Mode (Read-Only Auto-Sync)**: Displays connected OKX live balances (with portfolio weight %), positions (with ROE %), and account VIP maker/taker fee tiers (`okx_parser_account.cpp`) with automatic 15-second read-only background refresh while active.
  - **Orderbook Matching, Post-Only, Dual-Unit Sizing & Risk (`paper_matching.cpp`, `paper_risk.cpp`)**: Supports `SPOT` and `SWAP` (dynamically capped per instrument's OKX `maxLever`, e.g. `10x` on US stock perps and `20x` on major crypto perps), `[<Base> | USDT]` dual-unit order sizing, `MARKET` orders (12-level L2 orderbook VWAP walk with slippage and taker fee), `LIMIT` orders with optional `Post-Only` maker-only spread protection, 8-hour UTC `SWAP` funding settlement, directional `TP`/`SL` validation and triggers, forced `SWAP` liquidation triggers when mark price crosses `EstLiqPrice`, millisecond execution timestamps (`FilledTsMs`), and JSON state persistence (`%LOCALAPPDATA%/EndfieldTradeHUD/endfield_paper_state.json`).
  - **Blotter v2 & Session Analytics (`blotter_panel.cpp`, `blotter_analytics.cpp`)**: Inline `[TP/SL]` position editor, `[50%]` one-click partial close, inline `[Amend]` limit-order price editor, `[Cancel All]` batch cancellation, one-click symbol jump, and a 4th `Analytics` (`盈亏分析`) tab reporting realized PnL, win rate, profit factor, average win/loss, total fees, and per-symbol PnL breakdown.
- **Tactical K-Line Chart, `[BOOK | DEPTH | TRADES]` Panel & Chart-Direct Trading (`src/ui/chart/`)**
  - **6 Chart Modes, Bar-Locked Time Scale & Intact-Edge Wheel Zoom**: `Candlestick` (`CNDL`), `HollowCandle` (`HLLW`), `HeikinAshi` (`HA`), `OhlcBar` (`OHLC`), `SmoothArea` (`AREA`, monotone cubic spline), and `Baseline` (`BASE`), paired with universal cursor-anchored mouse-wheel zoom (`16..640` bars, enforcing 100% intact left/right edge K-lines and volume bars with zero half-sliced glyphs), a bar-locked vertical time grid, `18px` UTC+8 bottom timestamp gutter, crosshair timestamp pill, live candle close countdown badge (`⏱ MM:SS` / `HH:MM:SS`), visible High/Low callouts, `RESET` viewport pill, and `MAX / RESTORE` chart expansion at 0% idle CPU.
  - **Color-Coded `TextSpan` Legends & Resizable Sub-Panes**: Multi-color `Renderer::TextSpan` trace readouts for main overlays (`EMA 9/21/55`, `MA 20/60/120`, `BOLL(20,2)`, `VWAP`, `SAR`) and synchronized sub-panes (`VOL`, `MACD`, `RSI`, `KDJ`, `ATR`), with draggable subpane height splitters and one-click `[×]` subpane close chips.
  - **Historical Trade Fill Markers & Tactical Price/Time Ruler (`chart_tactical.cpp`)**: Plots `▲` Buy / `▼` Sell execution markers on historical candles with hover fill badges (toggleable via toolbar `FILLS` pill or Settings Tab 3) and provides an interactive tactical Price & Time Ruler (`Shift + Drag`, `R` hotkey, or toolbar `RULER` pill) measuring `ΔPrice (±Δ%)`, `ΔBars · Duration`, and simulated PnL.
  - **Chart-Direct Orders (Wheel & Drag Pricing) & Tri-Mode `[BOOK | DEPTH | TRADES]` Panel**: Switch between adaptive L2 `BOOK` (`3+3` up to `10+10` levels), cumulative Bid/Ask `DEPTH` mountain curve (`ob_depth_canvas`), and live `TRADES` tape; right-clicking/`Space` on the chart or clicking any depth row, depth curve point, or trade row opens and price-seeds the floating order card. While a chart order draft is active, rolling the mouse wheel anywhere on the K-line canvas or hovering over `chart_ord_card` price/qty/TP/SL rows steps prices smoothly by `TickSize` (`10x` with `Shift`, auto-promoting `Market -> Limit`) without zooming the chart behind it, alongside effortless direct price-line dragging (`±11px` hit band + right-axis pill) and active position `[+TP]`, `[+SL]`, `[×]` chips.
- **Global `Ctrl+K` Command Palette, Watchlist Sorting, Settings & Localization (`src/ui/panels/`, `src/ui/theme/`, `src/core/i18n*`)**
  - **Global `Ctrl+K` / `/` Command Palette & Hotkeys (`command_palette.cpp`)**: Instant modal search across Watchlist + 2,048 OKX catalog symbols (including Chinese/English aliases) and 14 `>` quick actions, plus single-key workspace hotkeys (`1`..`6` timeframe switch, `R` ruler, `Space` quick order, `Esc` layered cancel) and watchlist column sorting (`DEF`, `24H% ↓/↑`, `VOL$ ↓`, `PX ↓`).
  - Minimal top bar (`Search · Ctrl+K`, `SIM / LIVE` mode switch, `SETTINGS` / `BACK` toggle), 4-category full-page Settings view (`Appearance`, `Simulation`, `OKX Account`, `Chart & Trade`), and Dark (`Ink`) / Light (`Paper`) themes with runtime Chinese / English switching.

## Architecture & Directory Layout

Source files follow a four-layer downward dependency order (`app.cpp -> ui/ -> services/ -> engine/ -> core/`). Win32/WinHTTP headers are isolated to `src/services/**/*_win32.cpp`, and each `.cpp` file is kept within `<= 800` lines (see [`AGENTS.md`](./AGENTS.md)):

| Path | Responsibility |
| :--- | :--- |
| `src/app.cpp` | LoopUI lifecycle entrypoints (`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`) |
| `src/version.rc` | Win32 `VS_VERSION_INFO` executable version metadata (`v0.1.0`) |
| `src/core/` | POD types & formatters (`trade_types.h`) and bilingual string tables (`i18n.{h,cpp}`, `i18n_en.cpp`, `i18n_zh.cpp`, `i18n_format.cpp`) |
| `src/engine/` | Local paper-trading engine (`paper_engine.{h,cpp}`, `paper_ledger.cpp`, `paper_matching.cpp`, `paper_risk.cpp`, `paper_technicals.cpp`, `paper_storage.cpp`) |
| `src/services/okx/` | Read-only OKX bridge: Win32 DPAPI + BCrypt API Key client (`okx_api_win32.cpp`), Win32 Job Object CLI/OAuth runner (`okx_cli_proc_win32.cpp`, `okx_cli_win32.cpp`), WinHTTP WebSocket client (`okx_ws_win32.cpp`), public REST clients (`okx_rest_market.cpp`, `okx_rest_candles.cpp`), JSON market & account parsers (`okx_parser.cpp`, `okx_parser_account.cpp`), and coordinator (`okx_bridge.{h,cpp}`) |
| `src/ui/theme/` | Ink/Paper theme definitions & portable font loader (`theme_definitions.cpp`), chamfer/card geometry (`theme_geometry.cpp`), and custom widgets (`theme_widgets.cpp`) |
| `src/ui/chart/` | K-line canvas & tactical overlays (`chart_canvas.{h,cpp}`, `chart_series.cpp`, `chart_indicators.cpp`, `chart_subpanes.cpp`, `chart_order_lines.cpp`, `chart_render.cpp`, `chart_tactical.cpp`, `chart_interaction.cpp`), equity sparkline (`equity_sparkline.cpp`), and tri-mode `[BOOK | DEPTH | TRADES]` panel (`orderbook_panel.cpp`) |
| `src/ui/panels/` | UI panels, Command Palette, Blotter v2 analytics & full-page Settings (`ui_state.h`, `app_bar.cpp`, `command_palette.cpp`, `kpi_strip.cpp`, `watchlist_panel.cpp`, `chart_stage.cpp`, `chart_order_card.cpp`, `blotter_panel.cpp`, `blotter_analytics.cpp`, `order_ticket.cpp`, `settings_page.cpp`, `settings_okx.cpp`, `overlays.cpp`, `panel_helpers.cpp`) |
| `scripts/package_release.ps1` | Standalone Release builder, `VersionInfo` & no-harness verifier, full-typography `.zip` packager, and `SHA256SUMS.txt` generator |
| `tests/app.test` | LoopUI automated regression test script |
| `CHANGELOG.md` / `LICENSE` | Release history (`v0.1.0`) and MIT License + `SIM-ONLY` / unofficial tribute disclaimers |

## Build & Run

```powershell
# Build (if needed) and launch standalone Release executable:
.\run.ps1

# Run automated LoopUI regression tests:
loopui test

# Start offscreen session with LoopUI viewer window:
.\run.ps1 -DebugView

# Manually rebuild standalone Release executable:
loopui stop
loopui build --config Release

# Build & package portable Release .zip + SHA256SUMS.txt into dist/:
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1
```

## License & Disclaimer

- Released under the **[MIT License](./LICENSE)** (`Copyright (c) 2026 300G-Bit`). Bundled fonts in release archives (`HarmonyOS Sans`, `Noto Sans SC`) are governed by their respective licenses inside `assets/fonts/`.
- **Simulation-Only & Non-Affiliation**: This software is strictly a local paper-trading simulator and read-only market visualization terminal (`SIM-ONLY // ZERO LIVE WRITE`), does not constitute financial or investment advice, and is an independent unofficial visual tribute not affiliated with Hypergryph, Gryphline, or OKX.
