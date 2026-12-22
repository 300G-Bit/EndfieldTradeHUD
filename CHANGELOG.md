# Changelog

All notable changes to **EndfieldTradeHUD** will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- **Native Window Placement Persistence (`src/services/window_placement_win32.cpp`, `src/engine/paper_storage.cpp`)**: Automatically persists and restores desktop window position (`x`, `y`), dimensions (`width`, `height`), and maximized state (`maximized` + normal restore bounds) across launches, with multi-monitor / unplugged-display clamping and custom `AppBar` reachability guards at 0% idle CPU.

### Changed
- **LoopUI v0.8.0 SDK & Automation Migration (`CMakeLists.txt`, `src/app.cpp`, `src/ui/theme/`, `src/ui/panels/`, `scripts/package_release.ps1`)**: Migrated from LoopUI `v0.7.0` to formal `v0.8.0` (automation protocol v3), replacing CMake `HARNESS` with runtime `config.Automation = Host::AutomationMode::Launch` under `#if !defined(NDEBUG)` (`AutomationMode::Off` in Release), moving Dark/Light theme registration to `UI::Theme::Set` in `App::Initialize`, switching to `UI::Settings::SetTheme`, `UI::Settings::SetSurfaceMaterial`, `Radii = {0, 0}`, `Font::GetName`, and `UI::PushFocusScope` options.

## [0.1.0] - 2026-12-19

### Added
- **Hard-Isolated Paper-Trading Engine (`SIM-ONLY // ZERO LIVE WRITE`, `src/engine/`)**:
  - Local `SPOT` and USDT-margined `SWAP` paper ledger with arbitrary user-configurable initial USDT capital, 12-level L2 orderbook VWAP matching, slippage & maker/taker fee accounting, `LIMIT` cash/margin reservation, `Post-Only` maker-only spread protection, `[<Base> | USDT]` dual-unit order sizing, dynamic per-instrument OKX `maxLever` / `minSz` / `lotSz` / `tickSz` enforcement, 8-hour UTC `SWAP` funding settlement, directional `TP`/`SL` validation and triggers, forced `SWAP` liquidation (`EstLiqPrice`), and atomic JSON persistence (`%LOCALAPPDATA%\EndfieldTradeHUD\endfield_paper_state.json`).
- **Read-Only OKX Market & Account Bridge (`src/services/okx/`)**:
  - Public OKX v5 WebSocket feeds (`/ws/v5/public` and `/ws/v5/business` for `tickers`, 12-level `books`, live `trades`, `candle1m..1D`, `mark-price`, `index-tickers`, `funding-rate`, and `open-interest`) with automatic REST fallback, historical candle pagination up to 2,048 bars, zero-flicker live snapshot startup (`HasLiveCandles`, `HasLiveBook`, `CandleResetRevision`) with 1-frame offline seed fallback, and a 2,048-symbol catalog covering crypto, US stock tokens (`instCategory=3`), and metals.
  - Strictly read-only OKX account inspection in `Live` mode via DPAPI-encrypted `BCrypt` HMAC-SHA256 API Key `GET` allowlist (`%LOCALAPPDATA%\EndfieldTradeHUD\okx_api_cred.bin`) or Win32 Job Object `okx` CLI browser OAuth device login (`Global` / `EEA` / `US` / `TR`), displaying asset weights, position ROE %, and VIP fee tiers with 15-second auto-refresh.
- **Tactical Direct3D 11 + DirectWrite Charting & Tri-Mode Depth Panel (`src/ui/chart/`)**:
  - 6 chart modes (`Candlestick`, `HollowCandle`, `HeikinAshi`, `OhlcBar`, `SmoothArea`, `Baseline`), universal cursor-anchored mouse-wheel zoom (`16..640` bars with 100% intact edge K-lines and volume bars), bar-locked UTC+8 X-axis time scale, crosshair timestamp pill, live bar close countdown (`⏱ MM:SS` / `HH:MM:SS`), visible High/Low callouts, historical trade fill markers (`▲`/`▼`), interactive Price & Time Ruler (`R` / `Shift + Drag`), color-coded `Renderer::TextSpan` multi-trace legends (`EMA`, `MA`, `BOLL`, `VWAP`, `SAR`, `VOL`, `MACD`, `RSI`, `KDJ`, `ATR`), and draggable subpane height splitters at 0% idle CPU.
  - Tri-mode `[BOOK | DEPTH | TRADES]` panel (`3+3`..`10+10` adaptive L2 book, cumulative Bid/Ask depth mountain curve, and 32-row live trades tape) with click-to-seed pricing, plus right-click/`Space` chart-direct order placement featuring mouse-wheel and direct line-drag price adjustment.
- **Global `Ctrl+K` Command Palette, Blotter v2 Analytics & Bilingual Dual-Theme UI (`src/ui/panels/`, `src/ui/theme/`)**:
  - Global `Ctrl+K` / `/` Command Palette searching 2,048 symbols (with Chinese/English aliases) and 14 `>` quick commands, single-key workspace hotkeys (`1`..`6` timeframes, `R` ruler, `Space` order, `Esc` cancel), and watchlist column sorting (`DEF`, `24H%`, `VOL$`, `PX`).
  - Blotter v2 with inline `[TP/SL]` position editor, `[50%]` partial close, inline `[Amend]` limit-price editor, `[Cancel All]`, symbol focus jump, and a 4th `Analytics` (`盈亏分析`) tab.
  - 4-section full-page Settings view, runtime Simplified Chinese / English (`中 / EN`) localization, Dark (`Ink`) / Light (`Paper`) Endfield themes, executable-relative portable font discovery (`assets/fonts/`), Win32 `VS_VERSION_INFO` resource metadata (`src/version.rc`), and portable `.zip` packaging (`scripts/package_release.ps1`).

### System Requirements & Local Data Paths
- **OS & Graphics**: Windows 10 / Windows 11 (`x64`), Direct3D 11 + DirectWrite hardware acceleration, and Microsoft Visual C++ 2015–2022 Redistributable (`x64`).
- **Local State**: `%LOCALAPPDATA%\EndfieldTradeHUD\endfield_paper_state.json` (paper ledger & UI preferences) and optional `%LOCALAPPDATA%\EndfieldTradeHUD\okx_api_cred.bin` (Windows DPAPI user-bound read-only API credentials).
