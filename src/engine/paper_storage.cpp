#include "engine/engine_internal.h"

namespace Trade
{
    namespace
    {
        Json::Value SerializeLedger(SArena* a, const PaperLedger& pl)
        {
            Json::Value jl = Json::MakeObject(a, 10);
            Json::ObjectSet(a, &jl, S("initialEquity"), Json::MakeNumber(pl.InitialEquityUsdt));
            Json::ObjectSet(a, &jl, S("cashUsdt"), Json::MakeNumber(pl.CashUsdt));
            Json::ObjectSet(a, &jl, S("realizedPnl"), Json::MakeNumber(pl.RealizedPnlUsdt));
            Json::ObjectSet(a, &jl, S("totalFees"), Json::MakeNumber(pl.TotalFeesUsdt));
            Json::ObjectSet(a, &jl, S("winningTrades"), Json::MakeNumber((f64)pl.WinningTrades));
            Json::ObjectSet(a, &jl, S("closedTrades"), Json::MakeNumber((f64)pl.ClosedTrades));
            Json::ObjectSet(a, &jl, S("nextOrderId"), Json::MakeNumber((f64)pl.NextOrderId));

            Json::Value posArr = Json::MakeArray(a, pl.PositionCount);
            for (u32 i = 0; i < pl.PositionCount; i++)
            {
                const PaperPosition& p = pl.Positions[i];
                Json::Value jp = Json::MakeObject(a, 9);
                Json::ObjectSet(a, &jp, S("instId"), Json::MakeString(a, p.InstId));
                Json::ObjectSet(a, &jp, S("type"), Json::MakeNumber((f64)(u8)p.Type));
                Json::ObjectSet(a, &jp, S("side"), Json::MakeNumber((f64)(u8)p.Side));
                Json::ObjectSet(a, &jp, S("qty"), Json::MakeNumber(p.Quantity));
                Json::ObjectSet(a, &jp, S("avgEntry"), Json::MakeNumber(p.AvgEntry));
                Json::ObjectSet(a, &jp, S("leverage"), Json::MakeNumber(p.Leverage));
                Json::ObjectSet(a, &jp, S("tp"), Json::MakeNumber(p.TpPrice));
                Json::ObjectSet(a, &jp, S("sl"), Json::MakeNumber(p.SlPrice));
                Json::ArrayPush(a, &posArr, jp);
            }
            Json::ObjectSet(a, &jl, S("positions"), posArr);

            Json::Value ordArr = Json::MakeArray(a, pl.OpenOrderCount);
            for (u32 i = 0; i < pl.OpenOrderCount; i++)
            {
                const PaperOrder& o = pl.OpenOrders[i];
                Json::Value jo = Json::MakeObject(a, 10);
                Json::ObjectSet(a, &jo, S("id"), Json::MakeNumber((f64)o.OrderId));
                Json::ObjectSet(a, &jo, S("instId"), Json::MakeString(a, o.InstId));
                Json::ObjectSet(a, &jo, S("type"), Json::MakeNumber((f64)(u8)o.Type));
                Json::ObjectSet(a, &jo, S("side"), Json::MakeNumber((f64)(u8)o.Side));
                Json::ObjectSet(a, &jo, S("price"), Json::MakeNumber(o.Price));
                Json::ObjectSet(a, &jo, S("qty"), Json::MakeNumber(o.Quantity));
                Json::ObjectSet(a, &jo, S("leverage"), Json::MakeNumber(o.Leverage));
                Json::ObjectSet(a, &jo, S("tp"), Json::MakeNumber(o.TpPrice));
                Json::ObjectSet(a, &jo, S("sl"), Json::MakeNumber(o.SlPrice));
                Json::ObjectSet(a, &jo, S("reduceOnly"), Json::MakeBool(o.ReduceOnly));
                Json::ArrayPush(a, &ordArr, jo);
            }
            Json::ObjectSet(a, &jl, S("openOrders"), ordArr);
            return jl;
        }

        void DeserializeLedger(EngineState* eng, PaperLedger& pl, const Json::Value* jl)
        {
            if (!Json::IsObject(jl)) return;
            pl.InitialEquityUsdt = EngineDetail::Max64(1.0, Json::AsNumber(Json::Get(jl, S("initialEquity")), pl.InitialEquityUsdt));
            pl.CashUsdt = Json::AsNumber(Json::Get(jl, S("cashUsdt")), pl.CashUsdt);
            pl.RealizedPnlUsdt = Json::AsNumber(Json::Get(jl, S("realizedPnl")), 0.0);
            pl.TotalFeesUsdt = Json::AsNumber(Json::Get(jl, S("totalFees")), 0.0);
            pl.WinningTrades = Json::AsUInt(Json::Get(jl, S("winningTrades")), 0);
            pl.ClosedTrades = Json::AsUInt(Json::Get(jl, S("closedTrades")), 0);
            pl.NextOrderId = (u64)Json::AsNumber(Json::Get(jl, S("nextOrderId")), (f64)pl.NextOrderId);

            pl.PositionCount = 0;
            if (const Json::Value* posArr = Json::Get(jl, S("positions")); Json::IsArray(posArr))
            {
                for (u32 i = 0; i < posArr->ArrayValue.Count && pl.PositionCount < MaxPositions; i++)
                {
                    const Json::Value* jp = &posArr->ArrayValue.Items[i];
                    const SChar* instId = Json::AsString(Json::Get(jp, S("instId")));
                    if (!instId || !instId[0]) continue;
                    const InstType tp = (InstType)Json::AsUInt(Json::Get(jp, S("type")), 0);
                    const f64 entry = Json::AsNumber(Json::Get(jp, S("avgEntry")), 100.0);
                    EnsureInstrument(eng, instId, tp, entry);

                    PaperPosition& p = pl.Positions[pl.PositionCount++];
                    p = {};
                    p.Id = pl.NextPositionId++;
                    SStr_Copy(p.InstId, instId);
                    p.Type = tp;
                    p.Side = (PosSide)Json::AsUInt(Json::Get(jp, S("side")), 0);
                    p.Quantity = Json::AsNumber(Json::Get(jp, S("qty")), 0.0);
                    p.AvgEntry = entry;
                    p.MarkPrice = entry;
                    p.Leverage = EngineDetail::Max64(1.0, Json::AsNumber(Json::Get(jp, S("leverage")), 1.0));
                    p.TpPrice = Json::AsNumber(Json::Get(jp, S("tp")), 0.0);
                    p.SlPrice = Json::AsNumber(Json::Get(jp, S("sl")), 0.0);
                }
            }

            pl.OpenOrderCount = 0;
            if (const Json::Value* ordArr = Json::Get(jl, S("openOrders")); Json::IsArray(ordArr))
            {
                for (u32 i = 0; i < ordArr->ArrayValue.Count && pl.OpenOrderCount < MaxOrders; i++)
                {
                    const Json::Value* jo = &ordArr->ArrayValue.Items[i];
                    const SChar* instId = Json::AsString(Json::Get(jo, S("instId")));
                    if (!instId || !instId[0]) continue;
                    PaperOrder& o = pl.OpenOrders[pl.OpenOrderCount++];
                    o = {};
                    o.OrderId = (u64)Json::AsNumber(Json::Get(jo, S("id")), (f64)pl.NextOrderId++);
                    SStr_Copy(o.InstId, instId);
                    o.Type = (InstType)Json::AsUInt(Json::Get(jo, S("type")), 0);
                    o.Side = (OrderSide)Json::AsUInt(Json::Get(jo, S("side")), 0);
                    o.OrdType = OrderType::Limit;
                    o.Status = OrderStatus::Open;
                    o.Price = Json::AsNumber(Json::Get(jo, S("price")), 0.0);
                    o.Quantity = Json::AsNumber(Json::Get(jo, S("qty")), 0.0);
                    o.Leverage = EngineDetail::Max64(1.0, Json::AsNumber(Json::Get(jo, S("leverage")), 1.0));
                    o.TpPrice = Json::AsNumber(Json::Get(jo, S("tp")), 0.0);
                    o.SlPrice = Json::AsNumber(Json::Get(jo, S("sl")), 0.0);
                    o.ReduceOnly = Json::AsBool(Json::Get(jo, S("reduceOnly")), false);
                }
            }

            EngineDetail::RefreshLedgerValuation(eng, &pl);
            pl.CurveCount = 0;
            for (u32 k = 0; k < 24; k++)
                EngineDetail::PushEquityPoint(&pl, pl.TotalEquityUsdt, pl.InitialEquityUsdt);
            pl.TableRevision++;
        }
    } // namespace

    void SaveEngineState(const EngineState* eng)
    {
        if (!eng->PersistFilePath[0] || UI::IsAutomated()) return;

        SArenaTemp scratch = SArena_BeginScratch();
        SArena* a = scratch.Arena;

        Json::Value root = Json::MakeObject(a, 8);
        Json::ObjectSet(a, &root, S("mode"), Json::MakeNumber((f64)(u8)eng->Mode));
        Json::ObjectSet(a, &root, S("selectedInstrument"), Json::MakeNumber((f64)eng->SelectedInstrument));
        Json::ObjectSet(a, &root, S("lang"), Json::MakeNumber((f64)(u8)eng->Language));

        Json::Value prefs = Json::MakeObject(a, 6);
        Json::ObjectSet(a, &prefs, S("showRightOrderRail"), Json::MakeBool(eng->Prefs.ShowRightOrderRail));
        Json::ObjectSet(a, &prefs, S("useConfirmBand"), Json::MakeBool(eng->Prefs.UseConfirmBand));
        Json::ObjectSet(a, &prefs, S("showExtremes"), Json::MakeBool(eng->Prefs.ShowExtremes));
        Json::ObjectSet(a, &prefs, S("simInitialUsdt"), Json::MakeNumber(eng->Prefs.SimInitialUsdt));
        Json::ObjectSet(a, &prefs, S("authMode"), Json::MakeNumber((f64)(u8)eng->Prefs.AuthMode));
        Json::ObjectSet(a, &prefs, S("okxSite"), Json::MakeNumber((f64)(u8)eng->Prefs.Site));
        Json::ObjectSet(a, &root, S("prefs"), prefs);

        // Watchlist & custom symbols persistence
        Json::Value watchArr = Json::MakeArray(a, eng->InstrumentCount);
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            const InstrumentSpec& s = eng->Instruments[i];
            Json::Value jw = Json::MakeObject(a, 9);
            Json::ObjectSet(a, &jw, S("instId"), Json::MakeString(a, s.InstId));
            Json::ObjectSet(a, &jw, S("type"), Json::MakeNumber((f64)(u8)s.Type));
            Json::ObjectSet(a, &jw, S("category"), Json::MakeNumber((f64)(u8)s.Category));
            Json::ObjectSet(a, &jw, S("tickSize"), Json::MakeNumber(s.TickSize));
            Json::ObjectSet(a, &jw, S("lotSize"), Json::MakeNumber(s.LotSize));
            Json::ObjectSet(a, &jw, S("ctVal"), Json::MakeNumber(s.ContractVal));
            Json::ObjectSet(a, &jw, S("lastPrice"), Json::MakeNumber(s.LastPrice));
            Json::ObjectSet(a, &jw, S("fav"), Json::MakeBool(s.IsFavorite));
            Json::ObjectSet(a, &jw, S("inWatch"), Json::MakeBool(s.InWatchlist));
            Json::ArrayPush(a, &watchArr, jw);
        }
        Json::ObjectSet(a, &root, S("watchlist"), watchArr);

        Json::ObjectSet(a, &root, S("simLedger"), SerializeLedger(a, eng->SimLedger));

        const SChar* json16 = Json::Serialize(a, root, true);
        if (json16)
        {
            const u32 len16 = SStr_Length(json16);
            const u32 cap8 = len16 * 3 + 16;
            char* utf8 = SArena_PushArrayRaw<char>(a, cap8);
            const u32 len8 = SStr_ToUtf8(json16, len16, utf8, cap8);
            FileSystem::WriteEntireFileAtomic(eng->PersistFilePath, utf8, len8);
        }

        SArena_EndScratch(scratch);
    }

    bool LoadEngineState(EngineState* eng)
    {
        if (!eng->PersistFilePath[0] || UI::IsAutomated() || !FileSystem::Exists(eng->PersistFilePath)) return false;

        SArenaTemp scratch = SArena_BeginScratch();
        SArena* a = scratch.Arena;

        u8* bytes = nullptr;
        u64 size = 0;
        if (!FileSystem::ReadEntireFile(eng->PersistFilePath, a, &bytes, &size, 4ull * 1024ull * 1024ull) || !bytes || size == 0)
        {
            SArena_EndScratch(scratch);
            return false;
        }

        SChar* text16 = SArena_PushArrayRaw<SChar>(a, (size_t)size + 2);
        const u32 len16 = SStr_FromUtf8((const char*)bytes, (u32)size, text16, (u32)size + 2);
        bool ok = false;
        const Json::Value root = Json::Parse(a, text16, len16, &ok);
        if (!ok || !Json::IsObject(&root))
        {
            SArena_EndScratch(scratch);
            return false;
        }

        const u32 modeVal = Json::AsUInt(Json::Get(&root, S("mode")), 0);
        eng->Mode = (modeVal == 1) ? TradingMode::Live : TradingMode::Sim;

        if (const Json::Value* prefs = Json::Get(&root, S("prefs")); Json::IsObject(prefs))
        {
            eng->Prefs.ShowRightOrderRail = Json::AsBool(Json::Get(prefs, S("showRightOrderRail")), false);
            eng->Prefs.UseConfirmBand = Json::AsBool(Json::Get(prefs, S("useConfirmBand")), true);
            eng->Prefs.ShowExtremes = Json::AsBool(Json::Get(prefs, S("showExtremes")), true);
            const f64 initCap = Json::AsNumber(Json::Get(prefs, S("simInitialUsdt")), eng->Prefs.SimInitialUsdt);
            if (initCap >= 1.0) eng->Prefs.SimInitialUsdt = initCap;
            const u32 authVal = Json::AsUInt(Json::Get(prefs, S("authMode")), (u32)eng->Prefs.AuthMode);
            eng->Prefs.AuthMode = (authVal == 1) ? OkxAuthMode::CliOAuth : OkxAuthMode::ApiKey;
            const u32 siteVal = Json::AsUInt(Json::Get(prefs, S("okxSite")), (u32)eng->Prefs.Site);
            eng->Prefs.Site = siteVal <= 3 ? (OkxSite)siteVal : OkxSite::Global;
        }

        // Restore watchlist & custom instruments BEFORE selectedInstrument range check
        if (const Json::Value* watchArr = Json::Get(&root, S("watchlist")); Json::IsArray(watchArr))
        {
            for (u32 i = 0; i < watchArr->ArrayValue.Count; i++)
            {
                const Json::Value* jw = &watchArr->ArrayValue.Items[i];
                if (!Json::IsObject(jw)) continue;
                const SChar* instId = Json::AsString(Json::Get(jw, S("instId")));
                if (!instId || !instId[0]) continue;
                const InstType tp = (InstType)(Json::AsUInt(Json::Get(jw, S("type")), 0) == 1 ? 1 : 0);
                const f64 lastPx = Json::AsNumber(Json::Get(jw, S("lastPrice")), 100.0);
                const i32 idx = EnsureInstrument(eng, instId, tp, lastPx);
                if (idx < 0) continue;

                InstrumentSpec& s = eng->Instruments[idx];
                const u32 catVal = Json::AsUInt(Json::Get(jw, S("category")), (u32)s.Category);
                if (catVal == 3 || catVal == 4 || catVal == 5 || catVal == 6 || catVal == 7) s.Category = (InstCategory)catVal;
                const f64 tick = Json::AsNumber(Json::Get(jw, S("tickSize")), s.TickSize);
                const f64 lot = Json::AsNumber(Json::Get(jw, S("lotSize")), s.LotSize);
                const f64 ctVal = Json::AsNumber(Json::Get(jw, S("ctVal")), s.ContractVal);
                if (tick > 0.0) s.TickSize = tick;
                if (lot > 0.0) s.LotSize = lot;
                if (ctVal > 0.0) s.ContractVal = ctVal;
                s.IsFavorite = Json::AsBool(Json::Get(jw, S("fav")), s.IsFavorite);
                s.InWatchlist = Json::AsBool(Json::Get(jw, S("inWatch")), true);
            }

            u32 inWatchCount = 0;
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist) inWatchCount++;
            }
            if (inWatchCount == 0 && eng->InstrumentCount > 0) eng->Instruments[0].InWatchlist = true;
        }

        const u32 selInst = Json::AsUInt(Json::Get(&root, S("selectedInstrument")), 0);
        if (selInst < eng->InstrumentCount && eng->Instruments[selInst].InWatchlist)
        {
            eng->SelectedInstrument = selInst;
        }
        else
        {
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist)
                {
                    eng->SelectedInstrument = i;
                    break;
                }
            }
        }

        if (const Json::Value* jLang = Json::Get(&root, S("lang")))
        {
            if (Json::IsString(jLang))
            {
                const SChar* ls = Json::AsString(jLang, S("zh-CN"));
                eng->Language = (SStr_CompareIgnoreCaseAscii(ls, S("en")) == 0 || SStr_CompareIgnoreCaseAscii(ls, S("en-US")) == 0 ||
                                 SStr_CompareIgnoreCaseAscii(ls, S("1")) == 0)
                                    ? UiLang::EnUS
                                    : UiLang::ZhCN;
            }
            else
            {
                const u32 langVal = Json::AsUInt(jLang, 0);
                eng->Language = (langVal == 1) ? UiLang::EnUS : UiLang::ZhCN;
            }
        }

        if (const Json::Value* simJson = Json::Get(&root, S("simLedger")); Json::IsObject(simJson))
        {
            DeserializeLedger(eng, eng->SimLedger, simJson);
            eng->Prefs.SimInitialUsdt = eng->SimLedger.InitialEquityUsdt;
        }
        else if (const Json::Value* legacyArr = Json::Get(&root, S("ledgers"));
                 Json::IsArray(legacyArr) && legacyArr->ArrayValue.Count >= 2)
        {
            // Backward-compatible migration from previous Sandbox ledger
            DeserializeLedger(eng, eng->SimLedger, &legacyArr->ArrayValue.Items[1]);
            eng->Prefs.SimInitialUsdt = eng->SimLedger.InitialEquityUsdt;
        }

        EngineDetail::SyncLocalizedEngineNames(eng);
        SArena_EndScratch(scratch);
        return true;
    }
} // namespace Trade
