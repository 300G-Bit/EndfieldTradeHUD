# EndfieldTradeHUD

**English** | [简体中文](./README.zh-CN.md)

A Windows desktop paper-trading terminal for OKX market data built with C++20 and **LoopUI** (`Direct3D 11` + `DirectWrite`). It runs in Simplified Chinese (`简体中文`) by default, with runtime switching between Chinese / English (`中 / EN`) and Ink (`墨黑`) / Paper (`纸白`) themes.

## Features

- **Local-Only Simulation (`SIM-ONLY // ZERO LIVE WRITE`)**
  - **Read-Only OKX Account Bridge (`src/services/okx/`)**: Supports two read-only authentication paths from Settings -> OKX Account:
    1. **In-App Read-Only API Key (`okx_api_win32.cpp`)**: Signs strictly read-only `GET` requests (`/api/v5/asset/asset-valuation`, `/api/v5/account/balance`, `/api/v5/asset/balances`, `/api/v5/account/positions`, `/api/v5/account/trade-fee`) using native Windows `BCrypt` HMAC-SHA256 + `WinHTTP` against the selected regional endpoint (`Global` / `EEA` / `US` / `TR`), with credentials encrypted at rest via Windows DPAPI (`%LOCALAPPDATA%/EndfieldTradeHUD/okx_api_cred.bin`).
    2. **In-App OKX CLI Browser OAuth (`okx_cli_proc_win32.cpp`, `okx_cli_win32.cpp`)**: Initiates `okx auth login --manual --site <global|eea|us|tr>` directly from Settings and runs read-only CLI queries (`auth status`, `account balance-all`, `account positions`, `account fees`) inside a Win32 Job Object so child processes terminate cleanly on exit.
    No live order placement, cancellation, leverage mutation, or fund transfer calls exist in the codebase.
  - **Public Market Data Feeds & Full Catalog (`src/services/okx/`)**: Connects to public OKX v5 WebSocket channels (`okx_ws_win32.cpp`: `/ws/v5/public` and `/ws/v5/business` for `tickers`, 12-level `books`, live `trades`, `candle1m..1D`, `mark-price`, `index-tickers`, `funding-rate`, and `open-interest`) with REST fallback (`okx_rest_market.cpp`, `okx_rest_candles.cpp`). Parses live contract specifications (`maxLever`, `minSz`, `ctVal`, `lotSz`, `tickSz`), supports historical candle pagination up to 2,048 bars (360-bar offline seed), and indexes up to 2,048 live OKX USDT `SWAP`/`SPOT` instruments including US stock tokens (`instCategory=3`) and metals via a virtualized `UI::ListView` catalog drawer with category filters (`US Stock` / `SWAP` / `SPOT`) and Chinese/English ticker alias search.
- **Simulation Mode, Blotter v2 Analytics & Live Read-Only Telemetry (`src/engine/`, `src/ui/panels/`)**
  - **Simulation Mode (Custom Capital)**: Local paper ledger with arbitrary user-configurable initial USDT capital (adjustable and resettable anytime in Settings).
  - **Live Mode (Read-Only Auto-Sync)**: Displays connected OKX live balances (with portfolio weight %), positions (with ROE %), and account VIP maker/taker fee tiers (`okx_parser_account.cpp`) with automatic 15-second read-only background refresh while active.
  - **Orderbook Matching, Post-Only, Dual-Unit Sizing & Risk (`paper_matching.cpp`, `paper_risk.cpp`)**: Supports `SPOT` and `SWAP` (dynamically capped per instrument's OKX `maxLever`, e.g. `10x` on US stock perps and `20x` on major crypto perps), `[<Base> | USDT]` dual-unit order sizing, `MARKET` orders (12-level L2 orderbook VWAP walk with slippage and taker fee), `LIMIT` orders with optional `Post-Only` maker-only spread protection, 8-hour UTC `SWAP` funding settlement, directional `TP`/`SL` validation and triggers, forced `SWAP` liquidation triggers when mark price crosses `EstLiqPrice`, and JSON state persistence (`%LOCALAPPDATA%/EndfieldTradeHUD/endfield_paper_state.json`).
  - **Blotter v2 & Session Analytics (`blotter_panel.cpp`, `blotter_analytics.cpp`)**: Inline `[TP/SL]` position editor, `[50%]` one-click partial close, inline `[Amend]` limit-order price editor, `[Cancel All]` batch cancellation, one-click symbol jump, and a 4th `Analytics` (`盈亏分析`) tab reporting realized PnL, win rate, profit factor, average win/loss, total fees, and per-symbol PnL breakdown.
- **K-Line Chart, 12-Level OrderBook / Trades Tape & Chart-Direct Trading (`src/ui/chart/`)**
  - **6 Chart Modes**: `Candlestick` (`CNDL`), `HollowCandle` (`HLLW`), `HeikinAshi` (`HA`), `OhlcBar` (`OHLC`), `SmoothArea` (`AREA`, monotone cubic spline), and `Baseline` (`BASE`).
  - **Visible High/Low Callouts & Redraw Discipline**: Annotates the visible highest and lowest candle prices for the active timeframe, with cursor-anchored zoom (`16..640` bars), drag pan with inertia, damped Y-axis transitions, crosshair hover readout, and `MAX / RESTORE` chart expansion. Redraw requests stop once transitions converge, and OS `ReducedMotion` is respected.
  - **Overlays & Sub-Panes**: Main overlays (`EMA 9/21/55`, `MA 20/60/120`, `BOLL(20,2)`, `VWAP`, `SAR`) and synchronized sub-panes (`VOL`, `MACD`, `RSI`, `KDJ`, `ATR`).
  - **Chart-Direct Orders, Inline Position Chips & `[BOOK | TRADES]` Panel**: Right-click or press `Space` on the chart — or click any L2 depth row (`3+3` up to `10+10` adaptive levels) or live `[TRADES]` tape row — to open and price-seed the floating order card (`[<Base> | USDT]` sizing, `Post-Only`, pre-trade risk validation, and optional confirmation banner). Active positions render inline `[+TP]`, `[+SL]`, and `[×]` quick-close chips directly on the K-line canvas alongside draggable draft, open limit (`AmendSimOrder`), and `TP`/`SL` (`UpdatePositionTpSl`) price lines. Compact 24h market telemetry sits directly below the orderbook/trades panel.
- **Full-Page Settings, Theme & Localization (`src/ui/panels/settings_page.cpp`, `settings_okx.cpp`, `src/ui/theme/`, `src/core/i18n*`)**
  - Minimal top bar (`SIM / LIVE` mode switch + `SETTINGS` / `BACK` toggle) paired with a centered 4-category full-page Settings view (`Appearance`, `Simulation`, `OKX Account`, `Chart & Trade`), including independent confirmation banner toggles for side-ticket orders and floating chart quick orders.
  - Dark (`Ink`) and Light (`Paper`) themes with runtime Chinese / English switching across all UI surfaces.

## Architecture & Directory Layout

Source files follow a four-layer downward dependency order (`app.cpp -> ui/ -> services/ -> engine/ -> core/`). Win32/WinHTTP headers are isolated to `src/services/**/*_win32.cpp`, and each `.cpp` file is kept within `<= 800` lines (see [`AGENTS.md`](./AGENTS.md)):

| Path | Responsibility |
| :--- | :--- |
| `src/app.cpp` | LoopUI lifecycle entrypoints (`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`) |
| `src/core/` | POD types & formatters (`trade_types.h`) and bilingual string tables (`i18n.{h,cpp}`, `i18n_en.cpp`, `i18n_zh.cpp`, `i18n_format.cpp`) |
| `src/engine/` | Local paper-trading engine (`paper_engine.{h,cpp}`, `paper_ledger.cpp`, `paper_matching.cpp`, `paper_risk.cpp`, `paper_technicals.cpp`, `paper_storage.cpp`) |
| `src/services/okx/` | Read-only OKX bridge: Win32 DPAPI + BCrypt API Key client (`okx_api_win32.cpp`), Win32 Job Object CLI/OAuth runner (`okx_cli_proc_win32.cpp`, `okx_cli_win32.cpp`), WinHTTP WebSocket client (`okx_ws_win32.cpp`), public REST clients (`okx_rest_market.cpp`, `okx_rest_candles.cpp`), JSON market & account parsers (`okx_parser.cpp`, `okx_parser_account.cpp`), and coordinator (`okx_bridge.{h,cpp}`) |
| `src/ui/theme/` | Ink/Paper theme definitions (`theme_definitions.cpp`), chamfer/card geometry (`theme_geometry.cpp`), and custom widgets (`theme_widgets.cpp`) |
| `src/ui/chart/` | K-line canvas (`chart_canvas.{h,cpp}`, `chart_series.cpp`, `chart_indicators.cpp`, `chart_subpanes.cpp`, `chart_order_lines.cpp`, `chart_render.cpp`, `chart_interaction.cpp`), equity sparkline (`equity_sparkline.cpp`), and 12-level L2 orderbook + live trades tape (`orderbook_panel.cpp`) |
| `src/ui/panels/` | UI panels, Blotter v2 analytics & full-page Settings (`ui_state.h`, `app_bar.cpp`, `kpi_strip.cpp`, `watchlist_panel.cpp`, `chart_stage.cpp`, `chart_order_card.cpp`, `blotter_panel.cpp`, `blotter_analytics.cpp`, `order_ticket.cpp`, `settings_page.cpp`, `settings_okx.cpp`, `overlays.cpp`, `panel_helpers.cpp`) |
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
