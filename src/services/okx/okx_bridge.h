#pragma once
#include "engine/paper_engine.h"

namespace Trade::Bridge
{
    void Initialize(SArena* permanentArena, EngineState* eng);
    void Shutdown();

    // Called once per frame in App::Begin() to drain WebSocket updates, schedule fallback REST polls & apply results
    void Tick(EngineState* eng, u64 frameTimeUs);

    // Triggers an immediate public market refresh (tickers + 12-level orderbook + trades + 300 candles + SWAP funding/OI)
    void RequestMarketRefresh(EngineState* eng, bool includeCandles = true);
    void OnBarIntervalChanged(EngineState* eng);

    // Paginates older historical K-line bars prepended jump-free at Candles[instIdx][0] up to MaxCandles (2048).
    // Under UI::IsAutomated(), deterministically synthesizes 160 contiguous older bars with zero network I/O.
    void RequestMoreHistory(EngineState* eng, u32 instIdx);

    // Refreshes the public OKX USDT SWAP + SPOT live instrument catalog (up to MaxCatalogItems = 2048, incl. US stock tokens)
    void RequestCatalogRefresh(EngineState* eng);

    // Triggers a read-only background account sync using the active auth mode (in-app API Key or local OKX CLI OAuth)
    void RequestOkxAccountSync(EngineState* eng);
    void RequestOkxCliReadOnlySync(EngineState* eng);

    // In-app OKX Read-Only API Key management (Windows DPAPI encrypted at rest; read-only GET endpoints only)
    bool SaveOkxApiCredentials(EngineState* eng, const SChar* apiKey, const SChar* secretKey, const SChar* passphrase);
    void ClearOkxApiCredentials(EngineState* eng);

    // In-app OKX CLI OAuth browser device-flow initiation (`okx auth login --manual --site <site>`)
    void StartOkxOAuthLogin(EngineState* eng, OkxSite site);
    void OpenUrlInBrowser(const SChar* url);
    bool GetExecutableDirectory(SChar* outDir, u32 cap);

    bool IsWebSocketConnected();
    bool IsOkxSyncInFlight();
    bool IsOkxOAuthInFlight();
    bool IsMarketPollInFlight();
} // namespace Trade::Bridge
