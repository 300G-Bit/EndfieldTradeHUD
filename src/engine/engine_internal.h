#pragma once
#include "engine/paper_engine.h"

namespace Trade::EngineDetail
{
    inline constexpr const SChar* PickLang(const EngineState* eng, const SChar* zh, const SChar* en) noexcept
    {
        return (eng && eng->Language == UiLang::EnUS) ? en : zh;
    }

    inline f64 Abs64(f64 v) noexcept
    {
        return v < 0.0 ? -v : v;
    }
    inline f64 Max64(f64 a, f64 b) noexcept
    {
        return a > b ? a : b;
    }
    inline f64 Min64(f64 a, f64 b) noexcept
    {
        return a < b ? a : b;
    }

    // Engine lifecycle & notifications (paper_engine.cpp)
    void SyncLocalizedEngineNames(EngineState* eng);
    void PushToast(EngineState* eng, u8 kind, const SChar* title, const SChar* msg);

    // Market telemetry & candle seeding (paper_technicals.cpp)
    void PopulateSeedTelemetry(InstrumentSpec& s, f64 fundingHint);
    void SeedCandlesForInstrument(EngineState* eng, u32 idx, f64 anchorPrice);

    // Ledger accounting & valuation (paper_ledger.cpp)
    void PushEquityPoint(PaperLedger* ledger, f64 equity, f64 baseline);
    void RecordFill(PaperLedger* ledger, const PaperOrder& filled);
    f64 LookupFeeRate(const EngineState* eng, InstType type, bool isMaker);
    f64 OrderLockedCash(const PaperOrder& ord);
    void RefreshLedgerValuation(EngineState* eng, PaperLedger* ledger);
    void ApplyFillToPositions(EngineState* eng, PaperLedger* ledger, PaperOrder* ord);
} // namespace Trade::EngineDetail
