# EndfieldTradeHUD

**English** | [简体中文](./README.zh-CN.md)

A native Windows C++20 (`Direct3D 11` + `DirectWrite`, built on [**LoopUI**](https://github.com/rodrigonso/loopui)) OKX paper-trading and market telemetry terminal featuring a zero-gap full-width top chart + bottom 3-module CAD deck, 13 detachable magnetic-snapping OS floating windows (10 sub-indicators + 3 core deck modules), and runtime Chinese / English (`中 / EN`) + Obsidian (`墨黑`) / Mineral (`矿白`) switching.

## Quickstart

1. Download **`EndfieldTradeHUD-v0.1.0-windows-x64.zip`** from [GitHub Releases](https://github.com/300G-Bit/EndfieldTradeHUD/releases), extract the archive, and run **`EndfieldTradeHUD.exe`**.
2. **Requirements**: Windows 10 / 11 (`x64`), Direct3D 11 GPU, and [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist).

## Key Features

- **Read-Only Safety & `10ms` Live Feeds (`SIM-ONLY`)**: Strictly local simulation with zero live order or transfer endpoints. Streams real-time OKX `10ms` `bbo-tbt`, tick-by-tick trades, K-lines, and 50-level L2 depth across 2,048+ crypto, US stock token, and metal pairs, with optional read-only API Key (Windows DPAPI encrypted) or OKX CLI browser login for live portfolio inspection.
- **Depth-Matched Paper Trading & Analytics**: Custom initial USDT capital, `SPOT` and `SWAP` (auto-capped to each contract's max leverage), `Base / USDT` dual-unit sizing, 12-level VWAP slippage, `Post-Only`, 8h funding settlement, `TP`/`SL` and liquidation triggers, inline order amend / 50% partial close, and a session PnL analytics dashboard.
- **Full-Width Tactical Charting & 13-Window Magnetic Floating Workspace**: 100% full-width upper chart (`HollowCandle` default + 5 modes, 5 main overlays, zoom-adaptive non-sticking bars, dense dual-tier CAD grid, directional `▲`/`▼` price line, fill markers, and price/time ruler) plus **10 stackable sub-indicators** (`VOL`..`ROC`) and **all 3 deck modules** (`Watchlist`, `Execution Blotter`, `L2 Book · Depth · Tape`) that drag directly by their headers into independent Win32 OS windows (`[↗]` buttons hidden by default, optional in Settings) with cluster-scoped K-line inner Z-order docking, DWM `0px`-gap magnetic edge snapping, and saved multi-monitor placement. Supports cursor-anchored wheel zoom and movable right-of-cursor right-click order cards with wheel price stepping and direct entry/`TP`/`SL` line dragging.
- **Adaptive 3-Deck Layout, 50-Level Spline Depth & Dual Themes**: Draggable horizontal CAD splitter over an auto-expanding `[Watchlist | Execution Blotter | L2 Book · 50-Level Spline Depth · Tape + 24-cell OBI]` deck (collapsing to 100% full-window K-line height when all 3 modules float), collapsible `[⚡ ORDER RAIL]` sidebar, global `Ctrl+K` / `/` command palette with Chinese/English ticker alias search, single-key shortcuts (`1..6` timeframes, `R` ruler, `Space` quick order), and Dark (`Obsidian`) / Light (`Mineral`) Modular Industrial v3 themes.

## Build from Source

Requires a local [**LoopUI**](https://github.com/rodrigonso/loopui) SDK (`loopui.json`), LLVM/Clang + MSVC toolchain, CMake `>= 3.25`, and Ninja:

```powershell
.\run.ps1                                                       # Build (if needed) and launch Release app
loopui test                                                     # Run automated UI regression suite
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1  # Package portable Release .zip
```

## License & Disclaimer

- Licensed under the **[MIT License](./LICENSE)** (`Copyright (c) 2026 300G-Bit`). Bundled release fonts (`HarmonyOS Sans`, `Noto Sans SC`) follow their licenses in `assets/fonts/`.
- **Disclaimer**: Local paper-trading simulator and read-only market viewer only (`SIM-ONLY`); not financial or investment advice. Unofficial visual tribute inspired by *Arknights: Endfield*, not affiliated with Hypergryph, Gryphline, or OKX.
