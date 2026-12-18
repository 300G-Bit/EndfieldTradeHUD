# EndfieldTradeHUD

**English** | [简体中文](./README.zh-CN.md)

A native Windows C++20 (`Direct3D 11` + `DirectWrite`, built on [**LoopUI**](https://github.com/rodrigonso/loopui)) OKX paper-trading and market telemetry terminal with runtime Chinese / English (`中 / EN`) and Ink (`墨黑`) / Paper (`纸白`) switching.

## Quickstart

1. Download **`EndfieldTradeHUD-v0.1.0-windows-x64.zip`** from [GitHub Releases](https://github.com/300G-Bit/EndfieldTradeHUD/releases), extract the archive, and run **`EndfieldTradeHUD.exe`**.
2. **Requirements**: Windows 10 / 11 (`x64`), Direct3D 11 GPU, and [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist).

## Key Features

- **Read-Only Safety & Live Feeds (`SIM-ONLY`)**: Strictly local simulation with zero live order or transfer endpoints. Streams real-time OKX K-lines, 12-level L2 depth, and live trades across 2,048+ crypto, US stock token, and metal pairs, with optional read-only API Key (Windows DPAPI encrypted) or OKX CLI browser login for live portfolio inspection.
- **Depth-Matched Paper Trading & Analytics**: Custom initial USDT capital, `SPOT` and `SWAP` (auto-capped to each contract's max leverage), `Base / USDT` dual-unit sizing, 12-level VWAP slippage, `Post-Only`, 8h funding settlement, `TP`/`SL` and liquidation triggers, inline order amend / 50% partial close, and a session PnL analytics dashboard.
- **Tactical Charting & On-Chart Execution**: 6 chart modes, 10 main/sub-pane indicators, `[BOOK | DEPTH | TRADES]` tri-mode depth panel, historical fill markers, and price/time ruler. Supports smooth cursor-anchored wheel zoom and right-click chart orders with wheel price stepping and direct entry/`TP`/`SL` line dragging.
- **Instant Search & Dual Themes**: Global `Ctrl+K` / `/` command palette with Chinese/English ticker alias search, watchlist sorting, single-key shortcuts (`1..6` timeframes, `R` ruler, `Space` quick order), and Dark (`Ink`) / Light (`Paper`) Endfield themes.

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
