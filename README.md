# EndfieldTradeHUD — AI-Assisted OKX Paper Trading Terminal (LoopUI C++20)

**English** | [简体中文](./README.zh-CN.md)

Native GPU (`Direct3D 11` + `DirectWrite`) AI-assisted simulated crypto trading dashboard built on **LoopUI**, styled strictly after **`D:\github\EndfieldHUD`** (primary Arknights: Endfield in-game menu reference) and **`arkfield-design-atlas`**. Boots in **Simplified Chinese (`简体中文`)** by default with instant **Chinese / English (`中 / EN`)** bilingual switching and **Ink (`墨黑`) / Mineral Paper (`纸白`)** dual themes.

## Key Features

- **100% Physical Live-Order Isolation (`SIM-ONLY // ZERO LIVE WRITE`)**:
  - **OKX Account Read-Only Bridge (`src/services/okx/`)**: Uses local `okx` CLI strictly via a hardcoded compile/runtime read-only allowlist (`auth status`, `account balance-all`, `account positions`, `account fees`) inside a Win32 Job Object (`okx_cli_win32.cpp`) for instant teardown, inspecting live OAuth holdings, swap positions, and fee tiers without ever issuing live trading or transfer calls.
  - **Native WinHTTP WebSocket Live Stream & 2,048-Bar History (`src/services/okx/`)**: Streams real-time public OKX v5 WebSocket feeds (`okx_ws_win32.cpp`: `/ws/v5/public` & `/ws/v5/business` for `tickers`, `books5`, `candle1m..1D`, `mark-price`, `index-tickers`, `funding-rate` with countdown, and `open-interest`) with automatic REST fallback (`okx_rest_market.cpp`, `okx_rest_candles.cpp`), jump-free pagination up to **2,048 historical bars** (360-bar offline seed), and a **512-symbol OKX SWAP/SPOT catalog** with searchable `+ ADD`, `★ FAV` starring, and persistent custom watchlists.
  - **Dual Local Paper Ledgers (`src/engine/`)**:
    1. **`01 / OKX 实盘镜像` (`01 / OKX MIRROR`)**: Clones read-only real OKX holdings & positions into a local shadow ledger to simulate hedges, adds, and TP/SL scenarios safely.
    2. **`02 / 100K 独立沙盒` (`02 / SANDBOX 100K`)**: Standalone 100,000 USDT virtual capital sandbox (resettable anytime).
  - **Orderbook-Walk Matching & Risk Engine**: Supports `SPOT` & `SWAP` (`1x–20x`), `MARKET` (VWAP depth walk with real slippage + taker fee) & `LIMIT` (resting maker queue with cash/margin reservation & cancel refund), automatic `TP` / `SL` triggers, liquidation price estimation, and atomic JSON persistence (`%LOCALAPPDATA%/EndfieldTradeHUD/endfield_paper_state.json` including active ledger, `"lang"` preference, positions/orders, and AI endpoint config).
- **Argus-Grade 6-Mode K-Line Chart & Pattern Recognition (`src/ui/chart/`)**:
  - **Subpixel Damped Motion & 0% Idle CPU**: Cursor-anchored continuous fractional wheel/pinch zoom, drag pan with flick inertia, exponentially damped Y-axis range transitions, smooth live-price tip & subpixel crosshair hover HUD, sleeping cleanly at 0% idle CPU once animations settle (and respecting OS `ReducedMotion`).
  - **6 Chart Modes**: `Candlestick` (`蜡烛` / `CNDL`), `HollowCandle` (`空心` / `HLLW`), `HeikinAshi` (`平均K` / `HA`), `OhlcBar` (`美国线` / `OHLC`), `SmoothArea` (`面积` / `AREA`, Fritsch-Carlson monotonic cubic Bezier + layered gradient), and `Baseline` (`基准` / `BASE`).
  - **Multi-Overlay, Synchronized Sub-Charts & Chart-Direct Trading**: Multi-select main overlays (**`EMA 9/21/55`**, **`MA 20/60/120`**, **`BOLL(20,2)`**, **`VWAP`**, **`SAR`**, **`PAT`** candlestick pattern scanner), stacked synchronized sub-panes (**`VOL`**, **`MACD`**, **`RSI`**, **`KDJ`**, **`ATR`**), `[ - ] [ + ] [ RST ]` zoom (`16..640` bars) + **`MAX / RESTORE`** chart expansion, and default-on **Right-Click / `Space` chart-direct order entry** with live draggable draft, open limit order (`AmendSimOrder`), and position `TP`/`SL` (`UpdatePositionTpSl`) price lines.
- **OpenAI / Gemini Dual-Protocol AI Tactical Copilot (`src/services/ai/`)**:
  - Supports **OpenAI-compatible** (`/chat/completions`, OpenAI / DeepSeek / OpenRouter / local Ollama & vLLM) and **Google Gemini Native** (`:generateContent`) endpoints, auto-detecting `GEMINI_API_KEY` or `OPENAI_API_KEY` and editable live via **`AI 配置` (`AI CONFIG`)**.
  - Includes an instant **Bilingual Local Multi-Factor Quant Tactical Engine** (`EMA9/21` + `RSI14` + `ATR14` stop sizing + Orderbook Imbalance + portfolio delta-hedge detection) producing Endfield **Mineral Action Cards** in institutional Simplified Chinese or English with 1-click **`填入委托` (`FILL TICKET`)** and **`模拟执行` (`SIM EXECUTE`)**.
- **Endfield Visual System & Bilingual Localization (`src/ui/theme/`, `src/core/i18n*`)**:
  - Authored Signal Yellow (`#FFFA00` / `#FFFC6B` / `#E9CF12`), mineral cards (`#E4E5E0 → #D3D4CF`), single-corner `45°` chamfers, `-45°` diagonal hatches, `Noto Sans SC` + `HarmonyOS Sans` + `Consolas` tabular typography, tactile micro-motion, full-width `ConfirmBand`, instant `中 / EN` localization (`UiLang::ZhCN` default), and `INK` / `PAPER` dual-theme switching.

## Architecture & Directory Layout

Strictly layered downward dependencies (`app.cpp -> ui/ -> services/ -> engine/ -> core/`), with OS headers (`<windows.h>`, `<winhttp.h>`) isolated to `src/services/**/*_win32.cpp` and every `.cpp` capped at `<= 800` lines (see [`AGENTS.md`](./AGENTS.md)):

| Path | Responsibility |
| :--- | :--- |
| `src/app.cpp` | Thin LoopUI lifecycle orchestrator (`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`) |
| `src/core/` | Core POD types & formatters (`trade_types.h`) and compiled bilingual localization (`i18n.{h,cpp}`, `i18n_en.cpp`, `i18n_zh.cpp`, `i18n_format.cpp`) |
| `src/engine/` | Pure local paper-trading engine (`paper_engine.{h,cpp}`, `paper_ledger.cpp`, `paper_matching.cpp`, `paper_technicals.cpp`, `paper_storage.cpp`) |
| `src/services/okx/` | Read-only OKX bridge: Win32 Job Object CLI allowlist (`okx_cli_win32.cpp`), WinHTTP WS stream (`okx_ws_win32.cpp`), public REST market/candles (`okx_rest_*.cpp`), pure JSON parsers (`okx_parser.cpp`), and coordinator (`okx_bridge.{h,cpp}`) |
| `src/services/ai/` | AI tactical copilot: OpenAI/Gemini HTTP client (`ai_llm_client.cpp`) and local multi-factor quant engine (`ai_quant_local.cpp`) |
| `src/ui/theme/` | Endfield Ink/Paper themes (`theme_definitions.cpp`), chamfer/mineral geometry (`theme_geometry.cpp`), and custom controls (`theme_widgets.cpp`) |
| `src/ui/chart/` | 6-mode K-line canvas (`chart_canvas.{h,cpp}`, `chart_series.cpp`, `chart_indicators.cpp`, `chart_patterns.cpp`, `chart_subpanes.cpp`, `chart_order_lines.cpp`, `chart_render.cpp`, `chart_interaction.cpp`), equity sparkline (`equity_sparkline.cpp`), and orderbook (`orderbook_panel.cpp`) |
| `src/ui/panels/` | Workspace panels & state (`ui_state.h`, `app_bar.cpp`, `kpi_strip.cpp`, `watchlist_panel.cpp`, `chart_stage.cpp`, `chart_order_card.cpp`, `blotter_panel.cpp`, `order_ticket.cpp`, `ai_panel.cpp`, `overlays.cpp`, `panel_helpers.cpp`) |
| `tests/app.test` | LoopUI automated end-to-end regression suite (dual-ledger conservation, K-line modes, chart trading, bilingual & theme switching) |

## Quick Run & Agent Automation

```powershell
# Launch standalone native Release window:
.\run.ps1

# Run automated LoopUI CLI regression tests:
loopui test

# Start offscreen with live agent viewer window:
.\run.ps1 -DebugView
```
