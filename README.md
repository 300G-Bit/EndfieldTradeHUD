# ObsidianDraft

**English** | [简体中文](./README.zh-CN.md)

A native Windows C++20 (`Direct3D 11` + `DirectWrite`, built on [**LoopUI**](https://github.com/rodrigonso/loopui)) OKX paper-trading and market telemetry terminal featuring a zero-gap full-width top chart + bottom 3-module CAD deck, 13 detachable magnetic-snapping OS floating windows (10 sub-indicators + 3 core deck modules), and runtime Chinese / English (`中 / EN`) + Obsidian (`墨黑`) / Mineral (`矿白`) switching.

## Quickstart

Download one of the zero-config single-file Windows (`x64`, Direct3D 11) releases from [GitHub Releases](https://github.com/300G-Bit/ObsidianDraft/releases) and double-click to run (all fonts embedded, no installation required):

1. **`ObsidianDraft-v*-windows-x64.exe`** — Pure native single-file `.exe` (requires [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist), pre-installed on most Windows 10/11 PCs; also available in `ObsidianDraft-v*-windows-x64.zip` with documentation & licenses).
2. **`ObsidianDraft-v*-windows-x64-standalone.exe`** — Self-contained bare-Windows single-file `.exe` (bundles the MSVC `x64` CRT runtime into `%LOCALAPPDATA%\ObsidianDraft\runtime\`, zero VC++ Redistributable prerequisite).

## Key Features

- **Read-Only Safety, Lossless `10ms` L2 Overlay & `trades-all` Feeds (`SIM-ONLY`)**: Strictly local simulation with zero live order or transfer endpoints. Streams real-time OKX `10ms` `bbo-tbt` overlaid non-destructively onto `seqId`-verified 50-level `books` (zero level holes on price reversal), unaggregated `trades-all`, and all 6 `candle*` channels across 2,048+ crypto, US stock token, and metal pairs with regional REST routing and optional read-only API Key (Windows DPAPI encrypted) or OKX CLI browser login for live portfolio inspection.
- **Exchange-Grade Paper Matching, Pre-Trade Preview & Analytics**: Custom initial USDT capital, `SPOT` and `SWAP` (5-tier notional MMR + auto-capped leverage + exact closed-form algebraic `EstLiqPrice`), `Base / USDT` dual-unit sizing, Price-Time Priority (`FIFO`) matching with Cont-Kukanov queue-position estimation and partial fills, marketable-limit Taker/Maker split, `GTC` / `IOC` / `FOK` / `Post-Only`, `Stop-Market` / `Stop-Limit` conditional triggers (zero cash lock until triggered + native OCO cleanup), `800ms` local liquidity depletion replenishment (projected live onto OrderBook & Step-Wall depth with own Limit/Stop markers), read-only pre-trade execution preview (VWAP, slippage bps, Taker/Maker split, tier leverage warnings, and post-trade `Est. Liq`), intra-batch wick/mark envelope, real multi-symbol OKX `tickers` BBO + background `10ms` `bbo-tbt`, manual isolated `[±Margin]` adjustment, `Last / Mark` TP/SL trigger basis, 8h funding settlement, inline order amend / 50% partial close, persistent per-symbol cumulative analytics (`SymbolStats`, `256`-fill history), multi-slot `ToastRing` synced to detached windows via IPC `v7`, and `1.5s` throttled WS state persistence.
- **Instant Multi-TF `.obk` Candle Vault & 13-Window Magnetic Floating Workspace**: 8,192-bar 6-timeframe LRU hot pyramid cache backed by checksummed `.obk` binary disk persistence (`RAM -> .obk -> finer-TF roll-up` zero-blank activation, UTC+8 OKX phase bucketing, gap-healing merge, velocity-aware lookahead prefetch, and sequential background warmup). 100% full-width upper chart (`HollowCandle` default + 5 modes, 120Hz subpixel damped live K-line tip & dashed price rule, `O(1)` incremental live-tip indicators, 5 main overlays, zoom-adaptive non-sticking bars, dense dual-tier CAD grid, fill markers, and price/time ruler) plus **10 stackable sub-indicators** (`VOL`..`ROC`) and **all 3 deck modules** (`Watchlist`, `Execution Blotter`, `L2 Book · Depth · Tape`) that drag directly by their headers into independent Win32 OS windows (`[↗]` buttons hidden by default, optional in Settings) with cluster-scoped K-line inner Z-order docking, DWM `0px`-gap magnetic edge snapping, and saved multi-monitor placement. Supports cursor-anchored wheel zoom and movable right-of-cursor right-click order cards with wheel price stepping and direct entry/`TP`/`SL` line dragging.
- **Adaptive 3-Deck Layout, Crisp Step-Wall Depth, ClearType Typography & Fluent Motion**: Draggable horizontal CAD splitter over an auto-expanding `[Watchlist | Execution Blotter | L2 Book · 50-Level Step-Wall Depth · Tape + 24-cell OBI]` deck (collapsing to 100% full-window K-line height when all 3 modules float), collapsible `[⚡ ORDER RAIL]` sidebar, global `Ctrl+K` / `/` command palette with Chinese/English ticker alias search, single-key shortcuts (`1..6` timeframes, `R` ruler, `Space` quick order), and Dark (`Obsidian Draft CAD`) / Light (`Obsidian Mineral Blueprint`) Modular Industrial v3 themes with Windows ClearType multi-font fallback chains (`Segoe UI Variable Text` / `Cascadia Mono` + `Microsoft YaHei UI`, optional bundled `HarmonyOS Sans` + `Noto Sans SC` toggle in Settings), a `>= 11px` CJK / `500 Medium` typography floor, and zero-allocation Fluent subpixel animations (log-price damping, smooth depth bars, and translation-only panel/tab transitions).

## Build from Source

Requires a local [**LoopUI**](https://github.com/rodrigonso/loopui) SDK (`loopui.json`), LLVM/Clang + MSVC toolchain, CMake `>= 3.25`, and Ninja:

```powershell
.\run.ps1                                                       # Build (if needed) and launch Release app
loopui test                                                     # Run automated UI regression suite
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1  # Build native single-EXE, standalone single-EXE & .zip in dist/
```

## License & Disclaimer

- Licensed under the **[MIT License](./LICENSE)** (`Copyright (c) 2026 300G-Bit`). Embedded release fonts (`HarmonyOS Sans`, `Noto Sans SC`) follow their respective open font licenses (`assets/fonts/HarmonyOS-Sans-LICENSE.txt`, `assets/fonts/NotoSansSC-OFL.txt`).
- **Disclaimer**: Local paper-trading simulator and read-only market viewer only (`SIM-ONLY`); not financial or investment advice. Independent open-source project, not affiliated with OKX.
