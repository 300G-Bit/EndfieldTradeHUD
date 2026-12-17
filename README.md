# EndfieldTradeHUD

**English** | [简体中文](./README.zh-CN.md)

A Windows desktop paper-trading terminal for OKX market data built with C++20 and **LoopUI** (`Direct3D 11` + `DirectWrite`). It runs in Simplified Chinese (`简体中文`) by default, with runtime switching between Chinese / English (`中 / EN`) and Ink (`墨黑`) / Paper (`纸白`) themes.

## Features

- **Local-Only Simulation (`SIM-ONLY // ZERO LIVE WRITE`)**
  - **Read-Only OKX Account Bridge (`src/services/okx/`)**: Supports two read-only authentication paths from Settings -> OKX Account:
    1. **In-App Read-Only API Key (`okx_api_win32.cpp`)**: Signs strictly read-only `GET` requests (`/api/v5/asset/asset-valuation`, `/api/v5/account/balance`, `/api/v5/asset/balances`, `/api/v5/account/positions`, `/api/v5/account/trade-fee`) using native Windows `BCrypt` HMAC-SHA256 + `WinHTTP` against the selected regional endpoint (`Global` / `EEA` / `US` / `TR`), with credentials encrypted at rest via Windows DPAPI (`%LOCALAPPDATA%/EndfieldTradeHUD/okx_api_cred.bin`).
    2. **In-App OKX CLI Browser OAuth (`okx_cli_proc_win32.cpp`, `okx_cli_win32.cpp`)**: Initiates `okx auth login --manual --site <global|eea|us|tr>` directly from Settings and runs read-only CLI queries (`auth status`, `account balance-all`, `account positions`, `account fees`) inside a Win32 Job Object so child processes terminate cleanly on exit.
    No live order placement, cancellation, leverage mutation, or fund transfer calls exist in the codebase.
  - **Public Market Data Feeds & Full Catalog (`src/services/okx/`)**: Connects to public OKX v5 WebSocket channels (`okx_ws_win32.cpp`: `/ws/v5/public` and `/ws/v5/business` for `tickers`, `books5`, `candle1m..1D`, `mark-price`, `index-tickers`, `funding-rate`, and `open-interest`) with REST fallback (`okx_rest_market.cpp`, `okx_rest_candles.cpp`). Supports historical candle pagination up to 2,048 bars (360-bar offline seed) and indexes up to 2,048 live OKX USDT `SWAP`/`SPOT` instruments including US stock tokens (`instCategory=3`) and metals, browsable via a virtualized `UI::ListView` catalog drawer with category filters (`US Stock` / `SWAP` / `SPOT`) and Chinese/English ticker alias search.
- **Simulation Mode & Live Account Mode (`src/engine/`)**
  - **Simulation Mode (Custom Capital)**: Local paper ledger with arbitrary user-configurable initial USDT capital (adjustable and resettable anytime in Settings).
  - **Live Mode (Read-Only Shell)**: Displays connected OKX live balances and positions in read-only mode; live order routing is deferred to a dedicated risk-guarded phase.
  - **Orderbook Matching & Risk**: Supports `SPOT` and `SWAP` (`1x–20x`), `MARKET` orders (L2 orderbook VWAP walk with slippage and taker fee), `LIMIT` orders (resting queue with cash/margin reservation and refund on cancel), directional `TP`/`SL` validation and triggers, forced `SWAP` liquidation triggers when mark price crosses `EstLiqPrice`, and JSON state persistence (`%LOCALAPPDATA%/EndfieldTradeHUD/endfield_paper_state.json`, including positions, open orders, `FillHistory`, timeframe, and chart/UI preferences).
- **K-Line Chart, OrderBook & Chart-Direct Trading (`src/ui/chart/`)**
  - **6 Chart Modes**: `Candlestick` (`CNDL`), `HollowCandle` (`HLLW`), `HeikinAshi` (`HA`), `OhlcBar` (`OHLC`), `SmoothArea` (`AREA`, monotone cubic spline), and `Baseline` (`BASE`).
  - **Visible High/Low Callouts & Redraw Discipline**: Annotates the visible highest and lowest candle prices for the active timeframe, with cursor-anchored zoom (`16..640` bars), drag pan with inertia, damped Y-axis transitions, crosshair hover readout, and `MAX / RESTORE` chart expansion. Redraw requests stop once transitions converge, and OS `ReducedMotion` is respected.
  - **Overlays & Sub-Panes**: Main overlays (`EMA 9/21/55`, `MA 20/60/120`, `BOLL(20,2)`, `VWAP`, `SAR`) and synchronized sub-panes (`VOL`, `MACD`, `RSI`, `KDJ`, `ATR`).
  - **Chart-Direct Orders & OrderBook Telemetry**: Right-click or press `Space` on the chart (or click an orderbook depth level) to open a floating order card with pre-trade risk validation, optional confirmation banner (`Confirm before chart quick orders` in Settings), and draggable draft, open limit (`AmendSimOrder`), and position `TP`/`SL` (`UpdatePositionTpSl`) price lines. The side order ticket rail is off by default and toggleable in Settings. Compact 24h market telemetry sits directly below the adaptive orderbook.
- **Full-Page Settings, Theme & Localization (`src/ui/panels/settings_page.cpp`, `settings_okx.cpp`, `src/ui/theme/`, `src/core/i18n*`)**
  - Minimal top bar (`SIM / LIVE` mode switch + `SETTINGS` / `BACK` toggle) paired with a centered 4-category full-page Settings view (`Appearance`, `Simulation`, `OKX Account`, `Chart & Trade`), including independent confirmation banner toggles for side-ticket orders and floating chart quick orders.
  - Dark (`Ink`) and Light (`Paper`) themes with runtime Chinese / English switching across all UI surfaces.

## Architecture & Directory Layout

Source files follow a four-layer downward dependency order (`app.cpp -> ui/ -> services/ -> engine/ -> core/`). Win32/WinHTTP headers are isolated to `src/services/**/*_win32.cpp`, and each `.cpp` file is kept within `<= 800` lines (see [`AGENTS.md`](./AGENTS.md)):

| Path | Responsibility |
| :--- | :--- |
| `src/app.cpp` | LoopUI lifecycle entrypoints (`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`) |
| `src/core/` | POD types & formatters (`trade_types.h`) and bilingual string tables (`i18n.{h,cpp}`, `i18n_en.cpp`, `i18n_zh.cpp`, `i18n_format.cpp`) |
| `src/engine/` | Local paper-trading engine (`paper_engine.{h,cpp}`, `paper_ledger.cpp`, `paper_matching.cpp`, `paper_technicals.cpp`, `paper_storage.cpp`) |
| `src/services/okx/` | Read-only OKX bridge: Win32 DPAPI + BCrypt API Key client (`okx_api_win32.cpp`), Win32 Job Object CLI/OAuth runner (`okx_cli_proc_win32.cpp`, `okx_cli_win32.cpp`), WinHTTP WebSocket client (`okx_ws_win32.cpp`), public REST clients (`okx_rest_market.cpp`, `okx_rest_candles.cpp`), JSON parsers (`okx_parser.cpp`), and coordinator (`okx_bridge.{h,cpp}`) |
| `src/ui/theme/` | Ink/Paper theme definitions (`theme_definitions.cpp`), chamfer/card geometry (`theme_geometry.cpp`), and custom widgets (`theme_widgets.cpp`) |
| `src/ui/chart/` | K-line canvas (`chart_canvas.{h,cpp}`, `chart_series.cpp`, `chart_indicators.cpp`, `chart_subpanes.cpp`, `chart_order_lines.cpp`, `chart_render.cpp`, `chart_interaction.cpp`), equity sparkline (`equity_sparkline.cpp`), and orderbook (`orderbook_panel.cpp`) |
| `src/ui/panels/` | UI panels & full-page Settings (`ui_state.h`, `app_bar.cpp`, `kpi_strip.cpp`, `watchlist_panel.cpp`, `chart_stage.cpp`, `chart_order_card.cpp`, `blotter_panel.cpp`, `order_ticket.cpp`, `settings_page.cpp`, `settings_okx.cpp`, `overlays.cpp`, `panel_helpers.cpp`) |
| `tests/app.test` | LoopUI automated regression test script |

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
```
