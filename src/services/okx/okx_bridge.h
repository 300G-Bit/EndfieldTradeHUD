#pragma once
#include "engine/paper_engine.h"

namespace Trade::Bridge
{
    void Initialize(SArena* permanentArena, EngineState* eng);
    void Shutdown();

    // Called once per frame in App::Begin() to drain WebSocket updates, schedule fallback REST polls & apply results
    void Tick(EngineState* eng, u64 frameTimeUs);

    // Triggers an immediate public market refresh (tickers + orderbook + 300 candles + SWAP funding/OI for selected symbol)
    void RequestMarketRefresh(EngineState* eng, bool includeCandles = true);

    // Paginates older historical K-line bars prepended jump-free at Candles[instIdx][0] up to MaxCandles (2048).
    // Under UI::IsAutomated(), deterministically synthesizes 160 contiguous older bars with zero network I/O.
    void RequestMoreHistory(EngineState* eng, u32 instIdx);

    // Refreshes the public OKX USDT SWAP + SPOT live instrument catalog (up to MaxCatalogItems = 512)
    void RequestCatalogRefresh(EngineState* eng);

    // Triggers a read-only background sync via local `okx` CLI (balance-all + positions + fees).
    // If cloneToMirrorOnFinish is true, refreshes the Mirror Ledger upon completion.
    void RequestOkxCliReadOnlySync(EngineState* eng, bool cloneToMirrorOnFinish);

    bool IsWebSocketConnected();
    bool IsOkxSyncInFlight();
    bool IsMarketPollInFlight();
} // namespace Trade::Bridge
