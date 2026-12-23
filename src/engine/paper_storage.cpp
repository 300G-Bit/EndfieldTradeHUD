#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    namespace
    {
        f64 SanitizeFinite(f64 v, f64 fallback, f64 minVal)
        {
            if (!std::isfinite(v) || v < minVal) return fallback;
            return v;
        }

        f32 ClampF32(f32 v, f32 minVal, f32 maxVal, f32 fallback)
        {
            if (!std::isfinite(v)) return fallback;
            if (v < minVal) return minVal;
            if (v > maxVal) return maxVal;
            return v;
        }

        bool TryParseWindowPlacement(const Json::Value* win, i32 minW, i32 minH, WindowPlacementState* outState)
        {
            if (!outState || !Json::IsObject(win)) return false;
            const Json::Value* jx = Json::Get(win, S("x"));
            const Json::Value* jy = Json::Get(win, S("y"));
            const Json::Value* jw = Json::Get(win, S("width"));
            const Json::Value* jh = Json::Get(win, S("height"));
            if (!Json::IsNumber(jx) || !Json::IsNumber(jy) || !Json::IsNumber(jw) || !Json::IsNumber(jh)) return false;

            const f64 x = Json::AsNumber(jx, 0.0);
            const f64 y = Json::AsNumber(jy, 0.0);
            const f64 w = Json::AsNumber(jw, 0.0);
            const f64 h = Json::AsNumber(jh, 0.0);
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) || w < (f64)minW || w > 32768.0 ||
                h < (f64)minH || h > 32768.0 || x <= -30000.0 || x > 32768.0 || y <= -30000.0 || y > 32768.0)
                return false;

            const i32 ix = (i32)std::llround(x);
            const i32 iy = (i32)std::llround(y);
            const i32 iw = (i32)std::llround(w);
            const i32 ih = (i32)std::llround(h);
            if (iw < minW || iw > 32768 || ih < minH || ih > 32768 || ix <= -30000 || ix > 32768 || iy <= -30000 || iy > 32768)
                return false;

            *outState = {true, Json::AsBool(Json::Get(win, S("maximized")), false), ix, iy, iw, ih};
            return true;
        }

        Json::Value SerializeWindowPlacement(SArena* a, const WindowPlacementState& wp, i32 optId = -1)
        {
            Json::Value jw = Json::MakeObject(a, optId >= 0 ? 6 : 5);
            if (optId >= 0) Json::ObjectSet(a, &jw, S("id"), Json::MakeNumber((f64)optId));
            Json::ObjectSet(a, &jw, S("x"), Json::MakeNumber((f64)wp.X));
            Json::ObjectSet(a, &jw, S("y"), Json::MakeNumber((f64)wp.Y));
            Json::ObjectSet(a, &jw, S("width"), Json::MakeNumber((f64)wp.Width));
            Json::ObjectSet(a, &jw, S("height"), Json::MakeNumber((f64)wp.Height));
            Json::ObjectSet(a, &jw, S("maximized"), Json::MakeBool(wp.Maximized));
            return jw;
        }

        void WriteWindowPlacementArray(SArena* a, Json::Value* root, const SChar* key, const WindowPlacementState* items, u32 count,
                                       i32 minW, i32 minH)
        {
            u32 saved = 0;
            for (u32 i = 0; i < count; i++)
            {
                const WindowPlacementState& w = items[i];
                if (w.HasSaved && w.Width >= minW && w.Height >= minH && w.X > -30000 && w.Y > -30000) saved++;
            }
            if (saved == 0) return;
            Json::Value arr = Json::MakeArray(a, saved);
            for (u32 i = 0; i < count; i++)
            {
                const WindowPlacementState& w = items[i];
                if (w.HasSaved && w.Width >= minW && w.Height >= minH && w.X > -30000 && w.Y > -30000)
                    Json::ArrayPush(a, &arr, SerializeWindowPlacement(a, w, (i32)i));
            }
            Json::ObjectSet(a, root, key, arr);
        }

        void ReadWindowPlacementArray(const Json::Value* root, const Json::Value* prefs, const SChar* key, WindowPlacementState* outItems,
                                      u32 count, i32 minW, i32 minH)
        {
            const Json::Value* arr = Json::Get(root, key);
            if (!Json::IsArray(arr) && Json::IsObject(prefs)) arr = Json::Get(prefs, key);
            if (!Json::IsArray(arr)) return;
            for (u32 i = 0; i < arr->ArrayValue.Count; i++)
            {
                const Json::Value* jw = &arr->ArrayValue.Items[i];
                const Json::Value* jid = Json::IsObject(jw) ? Json::Get(jw, S("id")) : nullptr;
                if (!Json::IsNumber(jid)) continue;
                const f64 idNum = Json::AsNumber(jid, -1.0);
                if (!std::isfinite(idNum) || idNum < 0.0 || idNum >= (f64)count) continue;
                const u32 idx = (u32)std::llround(idNum);
                if (idx < count) TryParseWindowPlacement(jw, minW, minH, &outItems[idx]);
            }
        }

        const Json::Value* LookupPrefOrRootNumber(const Json::Value* prefs, const Json::Value* root, const SChar* key)
        {
            if (Json::IsObject(prefs))
                if (const Json::Value* v = Json::Get(prefs, key); Json::IsNumber(v)) return v;
            if (Json::IsObject(root))
                if (const Json::Value* v = Json::Get(root, key); Json::IsNumber(v)) return v;
            return nullptr;
        }

        Json::Value SerializeLedger(SArena* a, const PaperLedger& pl)
        {
            Json::Value jl = Json::MakeObject(a, 17);
            Json::ObjectSet(a, &jl, S("initialEquity"), Json::MakeNumber(pl.InitialEquityUsdt));
            Json::ObjectSet(a, &jl, S("cashUsdt"), Json::MakeNumber(pl.CashUsdt));
            Json::ObjectSet(a, &jl, S("realizedPnl"), Json::MakeNumber(pl.RealizedPnlUsdt));
            Json::ObjectSet(a, &jl, S("totalFees"), Json::MakeNumber(pl.TotalFeesUsdt));
            Json::ObjectSet(a, &jl, S("cumulativeFunding"), Json::MakeNumber(pl.CumulativeFundingUsdt));
            Json::ObjectSet(a, &jl, S("grossProfit"), Json::MakeNumber(pl.GrossProfitUsdt));
            Json::ObjectSet(a, &jl, S("grossLoss"), Json::MakeNumber(pl.GrossLossUsdt));
            Json::ObjectSet(a, &jl, S("peakEquity"), Json::MakeNumber(pl.PeakEquityUsdt));
            Json::ObjectSet(a, &jl, S("maxDrawdownPct"), Json::MakeNumber(pl.MaxDrawdownPct));
            Json::ObjectSet(a, &jl, S("winningTrades"), Json::MakeNumber((f64)pl.WinningTrades));
            Json::ObjectSet(a, &jl, S("closedTrades"), Json::MakeNumber((f64)pl.ClosedTrades));
            Json::ObjectSet(a, &jl, S("nextOrderId"), Json::MakeNumber((f64)pl.NextOrderId));
            Json::ObjectSet(a, &jl, S("nextPositionId"), Json::MakeNumber((f64)pl.NextPositionId));

            Json::Value posArr = Json::MakeArray(a, pl.PositionCount);
            for (u32 i = 0; i < pl.PositionCount; i++)
            {
                const PaperPosition& p = pl.Positions[i];
                Json::Value jp = Json::MakeObject(a, 11);
                Json::ObjectSet(a, &jp, S("id"), Json::MakeNumber((f64)p.Id));
                Json::ObjectSet(a, &jp, S("instId"), Json::MakeString(a, p.InstId));
                Json::ObjectSet(a, &jp, S("type"), Json::MakeNumber((f64)(u8)p.Type));
                Json::ObjectSet(a, &jp, S("side"), Json::MakeNumber((f64)(u8)p.Side));
                Json::ObjectSet(a, &jp, S("qty"), Json::MakeNumber(p.Quantity));
                Json::ObjectSet(a, &jp, S("avgEntry"), Json::MakeNumber(p.AvgEntry));
                Json::ObjectSet(a, &jp, S("leverage"), Json::MakeNumber(p.Leverage));
                Json::ObjectSet(a, &jp, S("marginUsed"), Json::MakeNumber(p.MarginUsed));
                Json::ObjectSet(a, &jp, S("tp"), Json::MakeNumber(p.TpPrice));
                Json::ObjectSet(a, &jp, S("sl"), Json::MakeNumber(p.SlPrice));
                Json::ObjectSet(a, &jp, S("openFee"), Json::MakeNumber(p.UnamortizedOpenFee));
                Json::ArrayPush(a, &posArr, jp);
            }
            Json::ObjectSet(a, &jl, S("positions"), posArr);

            Json::Value ordArr = Json::MakeArray(a, pl.OpenOrderCount);
            for (u32 i = 0; i < pl.OpenOrderCount; i++)
            {
                const PaperOrder& o = pl.OpenOrders[i];
                Json::Value jo = Json::MakeObject(a, 14);
                Json::ObjectSet(a, &jo, S("id"), Json::MakeNumber((f64)o.OrderId));
                Json::ObjectSet(a, &jo, S("instId"), Json::MakeString(a, o.InstId));
                Json::ObjectSet(a, &jo, S("type"), Json::MakeNumber((f64)(u8)o.Type));
                Json::ObjectSet(a, &jo, S("side"), Json::MakeNumber((f64)(u8)o.Side));
                Json::ObjectSet(a, &jo, S("source"), Json::MakeNumber((f64)(u8)o.Source));
                Json::ObjectSet(a, &jo, S("price"), Json::MakeNumber(o.Price));
                Json::ObjectSet(a, &jo, S("qty"), Json::MakeNumber(o.Quantity));
                Json::ObjectSet(a, &jo, S("leverage"), Json::MakeNumber(o.Leverage));
                Json::ObjectSet(a, &jo, S("tp"), Json::MakeNumber(o.TpPrice));
                Json::ObjectSet(a, &jo, S("sl"), Json::MakeNumber(o.SlPrice));
                Json::ObjectSet(a, &jo, S("reduceOnly"), Json::MakeBool(o.ReduceOnly));
                Json::ObjectSet(a, &jo, S("postOnly"), Json::MakeBool(o.PostOnly));
                Json::ObjectSet(a, &jo, S("createdSec"), Json::MakeNumber((f64)o.CreatedSec));
                Json::ObjectSet(a, &jo, S("lockedCash"), Json::MakeNumber(o.LockedCash));
                Json::ArrayPush(a, &ordArr, jo);
            }
            Json::ObjectSet(a, &jl, S("openOrders"), ordArr);

            Json::Value fillArr = Json::MakeArray(a, pl.FillCount);
            for (u32 i = 0; i < pl.FillCount; i++)
            {
                const PaperOrder& f = pl.FillHistory[i];
                Json::Value jf = Json::MakeObject(a, 15);
                Json::ObjectSet(a, &jf, S("id"), Json::MakeNumber((f64)f.OrderId));
                Json::ObjectSet(a, &jf, S("instId"), Json::MakeString(a, f.InstId));
                Json::ObjectSet(a, &jf, S("type"), Json::MakeNumber((f64)(u8)f.Type));
                Json::ObjectSet(a, &jf, S("side"), Json::MakeNumber((f64)(u8)f.Side));
                Json::ObjectSet(a, &jf, S("ordType"), Json::MakeNumber((f64)(u8)f.OrdType));
                Json::ObjectSet(a, &jf, S("source"), Json::MakeNumber((f64)(u8)f.Source));
                Json::ObjectSet(a, &jf, S("qty"), Json::MakeNumber(f.Quantity));
                Json::ObjectSet(a, &jf, S("filledPrice"), Json::MakeNumber(f.FilledPrice));
                Json::ObjectSet(a, &jf, S("fee"), Json::MakeNumber(f.FeeUsdt));
                Json::ObjectSet(a, &jf, S("rpnl"), Json::MakeNumber(f.RealizedPnl));
                Json::ObjectSet(a, &jf, S("leverage"), Json::MakeNumber(f.Leverage));
                Json::ObjectSet(a, &jf, S("reduceOnly"), Json::MakeBool(f.ReduceOnly));
                Json::ObjectSet(a, &jf, S("postOnly"), Json::MakeBool(f.PostOnly));
                Json::ObjectSet(a, &jf, S("createdSec"), Json::MakeNumber((f64)f.CreatedSec));
                Json::ObjectSet(a, &jf, S("filledTsMs"), Json::MakeNumber((f64)f.FilledTsMs));
                Json::ArrayPush(a, &fillArr, jf);
            }
            Json::ObjectSet(a, &jl, S("fills"), fillArr);
            return jl;
        }

        void DeserializeLedger(EngineState* eng, PaperLedger& pl, const Json::Value* jl)
        {
            if (!Json::IsObject(jl)) return;
            pl.InitialEquityUsdt = SanitizeFinite(Json::AsNumber(Json::Get(jl, S("initialEquity")), pl.InitialEquityUsdt), 100000.0, 1.0);
            pl.CashUsdt = SanitizeFinite(Json::AsNumber(Json::Get(jl, S("cashUsdt")), pl.CashUsdt), pl.InitialEquityUsdt, 0.0);
            const f64 rpnl = Json::AsNumber(Json::Get(jl, S("realizedPnl")), 0.0);
            pl.RealizedPnlUsdt = std::isfinite(rpnl) ? rpnl : 0.0;
            pl.TotalFeesUsdt = SanitizeFinite(Json::AsNumber(Json::Get(jl, S("totalFees")), 0.0), 0.0, 0.0);
            const f64 cumFund = Json::AsNumber(Json::Get(jl, S("cumulativeFunding")), 0.0);
            pl.CumulativeFundingUsdt = std::isfinite(cumFund) ? cumFund : 0.0;
            const Json::Value* jGrossProfit = Json::Get(jl, S("grossProfit"));
            const Json::Value* jGrossLoss = Json::Get(jl, S("grossLoss"));
            const bool hasGrossFields = Json::IsNumber(jGrossProfit) || Json::IsNumber(jGrossLoss);
            pl.GrossProfitUsdt = SanitizeFinite(Json::AsNumber(jGrossProfit, 0.0), 0.0, 0.0);
            pl.GrossLossUsdt = SanitizeFinite(Json::AsNumber(jGrossLoss, 0.0), 0.0, 0.0);
            pl.PeakEquityUsdt =
                SanitizeFinite(Json::AsNumber(Json::Get(jl, S("peakEquity")), pl.InitialEquityUsdt), pl.InitialEquityUsdt, 1.0);
            pl.MaxDrawdownPct =
                EngineDetail::Min64(100.0, SanitizeFinite(Json::AsNumber(Json::Get(jl, S("maxDrawdownPct")), 0.0), 0.0, 0.0));
            pl.WinningTrades = Json::AsUInt(Json::Get(jl, S("winningTrades")), 0);
            pl.ClosedTrades = Json::AsUInt(Json::Get(jl, S("closedTrades")), 0);
            if (pl.WinningTrades > pl.ClosedTrades) pl.WinningTrades = pl.ClosedTrades;

            const f64 nextOrdNum = Json::AsNumber(Json::Get(jl, S("nextOrderId")), (f64)pl.NextOrderId);
            pl.NextOrderId = (std::isfinite(nextOrdNum) && nextOrdNum >= 5001.0) ? (u64)nextOrdNum : 5001ull;

            const f64 nextPosNum = Json::AsNumber(Json::Get(jl, S("nextPositionId")), 1.0);
            pl.NextPositionId = (std::isfinite(nextPosNum) && nextPosNum >= 1.0) ? (u64)nextPosNum : 1ull;

            pl.PositionCount = 0;
            if (const Json::Value* posArr = Json::Get(jl, S("positions")); Json::IsArray(posArr))
            {
                for (u32 i = 0; i < posArr->ArrayValue.Count && pl.PositionCount < MaxPositions; i++)
                {
                    const Json::Value* jp = &posArr->ArrayValue.Items[i];
                    if (!Json::IsObject(jp)) continue;
                    const SChar* instId = Json::AsString(Json::Get(jp, S("instId")));
                    if (!instId || !instId[0]) continue;
                    const u32 tpRaw = Json::AsUInt(Json::Get(jp, S("type")), 0);
                    if (tpRaw > 1) continue;
                    const InstType tp = tpRaw == 1 ? InstType::Swap : InstType::Spot;

                    const u32 sideRaw = Json::AsUInt(Json::Get(jp, S("side")), 0);
                    if (sideRaw > 1) continue;
                    const PosSide side = (tp == InstType::Spot) ? PosSide::Long : (sideRaw == 1 ? PosSide::Short : PosSide::Long);

                    const f64 qty = Json::AsNumber(Json::Get(jp, S("qty")), 0.0);
                    const f64 entry = Json::AsNumber(Json::Get(jp, S("avgEntry")), 0.0);
                    if (!std::isfinite(qty) || qty <= 1e-9 || !std::isfinite(entry) || entry <= 0.0) continue;
                    if (EnsureInstrument(eng, instId, tp, entry) < 0) continue;

                    // Deduplicate same (InstId, Type) if hand-edited JSON had duplicates
                    if (EngineDetail::FindLedgerPositionIndex(pl, instId, tp) >= 0) continue;

                    PaperPosition& p = pl.Positions[pl.PositionCount++];
                    p = {};
                    const f64 idNum = Json::AsNumber(Json::Get(jp, S("id")), 0.0);
                    p.Id = (std::isfinite(idNum) && idNum >= 1.0) ? (u64)idNum : pl.NextPositionId++;
                    if (p.Id >= pl.NextPositionId) pl.NextPositionId = p.Id + 1;
                    SStr_Copy(p.InstId, instId);
                    p.Type = tp;
                    p.Side = side;
                    p.Quantity = qty;
                    p.AvgEntry = entry;
                    p.MarkPrice = entry;
                    const f64 levNum = Json::AsNumber(Json::Get(jp, S("leverage")), 1.0);
                    p.Leverage = (tp == InstType::Spot || !std::isfinite(levNum))
                                     ? 1.0
                                     : EngineDetail::Min64(100.0, EngineDetail::Max64(1.0, levNum));
                    const f64 defaultMargin = (tp == InstType::Spot) ? (qty * entry) : ((qty * entry) / p.Leverage);
                    if (const Json::Value* jMargin = Json::Get(jp, S("marginUsed")); Json::IsNumber(jMargin))
                        p.MarginUsed = SanitizeFinite(Json::AsNumber(jMargin, defaultMargin), defaultMargin, 0.0);
                    else
                        p.MarginUsed = defaultMargin;
                    p.TpPrice = SanitizeFinite(Json::AsNumber(Json::Get(jp, S("tp")), 0.0), 0.0, 0.0);
                    p.SlPrice = SanitizeFinite(Json::AsNumber(Json::Get(jp, S("sl")), 0.0), 0.0, 0.0);
                    p.UnamortizedOpenFee = SanitizeFinite(Json::AsNumber(Json::Get(jp, S("openFee")), 0.0), 0.0, 0.0);
                }
            }

            pl.OpenOrderCount = 0;
            if (const Json::Value* ordArr = Json::Get(jl, S("openOrders")); Json::IsArray(ordArr))
            {
                for (u32 i = 0; i < ordArr->ArrayValue.Count && pl.OpenOrderCount < MaxOrders; i++)
                {
                    const Json::Value* jo = &ordArr->ArrayValue.Items[i];
                    if (!Json::IsObject(jo)) continue;
                    const SChar* instId = Json::AsString(Json::Get(jo, S("instId")));
                    if (!instId || !instId[0]) continue;
                    const u32 tpRaw = Json::AsUInt(Json::Get(jo, S("type")), 0);
                    if (tpRaw > 1) continue;
                    const InstType tp = tpRaw == 1 ? InstType::Swap : InstType::Spot;

                    const u32 sideRaw = Json::AsUInt(Json::Get(jo, S("side")), 0);
                    if (sideRaw > 1) continue;
                    const OrderSide side = sideRaw == 1 ? OrderSide::Sell : OrderSide::Buy;

                    const f64 price = Json::AsNumber(Json::Get(jo, S("price")), 0.0);
                    const f64 qty = Json::AsNumber(Json::Get(jo, S("qty")), 0.0);
                    if (!std::isfinite(price) || price <= 0.0 || !std::isfinite(qty) || qty <= 1e-9) continue;
                    if (EnsureInstrument(eng, instId, tp, price) < 0) continue;

                    PaperOrder& o = pl.OpenOrders[pl.OpenOrderCount++];
                    o = {};
                    const f64 idNum = Json::AsNumber(Json::Get(jo, S("id")), 0.0);
                    o.OrderId = (std::isfinite(idNum) && idNum >= 1.0) ? (u64)idNum : pl.NextOrderId++;
                    if (o.OrderId >= pl.NextOrderId) pl.NextOrderId = o.OrderId + 1;
                    SStr_Copy(o.InstId, instId);
                    o.Type = tp;
                    o.Side = side;
                    o.OrdType = OrderType::Limit;
                    o.Status = OrderStatus::Open;
                    const u32 srcRaw = Json::AsUInt(Json::Get(jo, S("source")), 0);
                    o.Source = srcRaw <= 3 ? (OrderSource)srcRaw : OrderSource::Manual;
                    o.Price = price;
                    o.Quantity = qty;
                    const f64 levNum = Json::AsNumber(Json::Get(jo, S("leverage")), 1.0);
                    o.Leverage = (tp == InstType::Spot || !std::isfinite(levNum))
                                     ? 1.0
                                     : EngineDetail::Min64(100.0, EngineDetail::Max64(1.0, levNum));
                    o.TpPrice = SanitizeFinite(Json::AsNumber(Json::Get(jo, S("tp")), 0.0), 0.0, 0.0);
                    o.SlPrice = SanitizeFinite(Json::AsNumber(Json::Get(jo, S("sl")), 0.0), 0.0, 0.0);
                    o.ReduceOnly = Json::AsBool(Json::Get(jo, S("reduceOnly")), false);
                    o.PostOnly = Json::AsBool(Json::Get(jo, S("postOnly")), false);
                    const f64 createdNum = Json::AsNumber(Json::Get(jo, S("createdSec")), 0.0);
                    o.CreatedSec = (std::isfinite(createdNum) && createdNum >= 0.0) ? (u64)createdNum : 0ull;

                    if (const Json::Value* jLock = Json::Get(jo, S("lockedCash")); Json::IsNumber(jLock))
                        o.LockedCash = SanitizeFinite(Json::AsNumber(jLock, 0.0), 0.0, 0.0);
                    else
                        o.LockedCash = o.ReduceOnly ? 0.0
                                                    : (o.Type == InstType::Spot ? (o.Side == OrderSide::Buy ? (o.Price * o.Quantity) : 0.0)
                                                                                : ((o.Price * o.Quantity) / o.Leverage));
                }
            }

            pl.FillCount = 0;
            if (const Json::Value* fillArr = Json::Get(jl, S("fills")); Json::IsArray(fillArr))
            {
                for (u32 i = 0; i < fillArr->ArrayValue.Count && pl.FillCount < MaxFills; i++)
                {
                    const Json::Value* jf = &fillArr->ArrayValue.Items[i];
                    if (!Json::IsObject(jf)) continue;
                    const SChar* instId = Json::AsString(Json::Get(jf, S("instId")));
                    if (!instId || !instId[0]) continue;
                    const u32 tpRaw = Json::AsUInt(Json::Get(jf, S("type")), 0);
                    const u32 sideRaw = Json::AsUInt(Json::Get(jf, S("side")), 0);
                    const u32 ordTypeRaw = Json::AsUInt(Json::Get(jf, S("ordType")), 0);
                    const u32 srcRaw = Json::AsUInt(Json::Get(jf, S("source")), 0);
                    const f64 qty = Json::AsNumber(Json::Get(jf, S("qty")), 0.0);
                    const f64 fpx = Json::AsNumber(Json::Get(jf, S("filledPrice")), 0.0);
                    if (tpRaw > 1 || sideRaw > 1 || !std::isfinite(qty) || qty <= 0.0 || !std::isfinite(fpx) || fpx <= 0.0) continue;

                    PaperOrder& f = pl.FillHistory[pl.FillCount++];
                    f = {};
                    const f64 idNum = Json::AsNumber(Json::Get(jf, S("id")), 0.0);
                    f.OrderId = (std::isfinite(idNum) && idNum >= 1.0) ? (u64)idNum : 0ull;
                    if (f.OrderId >= pl.NextOrderId) pl.NextOrderId = f.OrderId + 1;
                    SStr_Copy(f.InstId, instId);
                    f.Type = tpRaw == 1 ? InstType::Swap : InstType::Spot;
                    f.Side = sideRaw == 1 ? OrderSide::Sell : OrderSide::Buy;
                    f.OrdType = ordTypeRaw == 1 ? OrderType::Limit : OrderType::Market;
                    f.Source = srcRaw <= 3 ? (OrderSource)srcRaw : OrderSource::Manual;
                    f.Status = OrderStatus::Filled;
                    f.Price = fpx;
                    f.FilledPrice = fpx;
                    f.Quantity = qty;
                    const f64 fee = Json::AsNumber(Json::Get(jf, S("fee")), 0.0);
                    f.FeeUsdt = std::isfinite(fee) ? fee : 0.0;
                    const f64 fillRpnl = Json::AsNumber(Json::Get(jf, S("rpnl")), 0.0);
                    f.RealizedPnl = std::isfinite(fillRpnl) ? fillRpnl : 0.0;
                    f.Leverage = SanitizeFinite(Json::AsNumber(Json::Get(jf, S("leverage")), 1.0), 1.0, 1.0);
                    const bool defaultRo =
                        (f.Source == OrderSource::TpSl || f.Source == OrderSource::Liquidation || f.Source == OrderSource::Funding);
                    f.ReduceOnly = Json::AsBool(Json::Get(jf, S("reduceOnly")), defaultRo);
                    f.PostOnly = (f.OrdType == OrderType::Limit) && Json::AsBool(Json::Get(jf, S("postOnly")), false);
                    const f64 createdNum = Json::AsNumber(Json::Get(jf, S("createdSec")), 0.0);
                    f.CreatedSec = (std::isfinite(createdNum) && createdNum >= 0.0) ? (u64)createdNum : 0ull;
                    const f64 filledTsNum = Json::AsNumber(Json::Get(jf, S("filledTsMs")), 0.0);
                    f.FilledTsMs = (std::isfinite(filledTsNum) && filledTsNum > 0.0)
                                       ? (u64)filledTsNum
                                       : (f.CreatedSec >= 1700000000ull ? f.CreatedSec * 1000ull : 0ull);
                }
            }

            if (!hasGrossFields)
            {
                for (u32 i = 0; i < pl.FillCount; i++)
                {
                    const PaperOrder& f = pl.FillHistory[i];
                    if (f.Source != OrderSource::Funding) EngineDetail::AccumulateGrossTradePnl(&pl, f.RealizedPnl);
                }
                if (pl.FillCount == 0 && pl.GrossProfitUsdt == 0.0 && pl.GrossLossUsdt == 0.0)
                    EngineDetail::AccumulateGrossTradePnl(&pl, pl.RealizedPnlUsdt);
            }

            EngineDetail::RefreshLedgerValuation(eng, &pl);
            pl.CurveCount = 0;
            for (u32 k = 0; k < 24; k++)
                EngineDetail::PushEquityPoint(&pl, pl.TotalEquityUsdt, pl.InitialEquityUsdt);
            pl.TableRevision++;
        }
    } // namespace

    void MigrateLegacyAppData(const SChar* appDataDir)
    {
        if (!appDataDir || !appDataDir[0]) return;
        u32 end = SStr_Length(appDataDir);
        while (end > 1 && !(end == 3 && appDataDir[1] == u':') && (appDataDir[end - 1] == u'/' || appDataDir[end - 1] == u'\\'))
            end--;
        u32 sep = end;
        while (sep > 0 && appDataDir[sep - 1] != u'/' && appDataDir[sep - 1] != u'\\')
            sep--;
        if (sep == 0 || sep >= FileSystem::MaxPathLength) return;

        SChar parentDir[FileSystem::MaxPathLength] = {}, legacyDir[FileSystem::MaxPathLength] = {};
        const u32 parentLen = (sep == 1 || (sep == 3 && appDataDir[1] == u':')) ? sep : (sep - 1);
        for (u32 i = 0; i < parentLen; i++)
            parentDir[i] = appDataDir[i];
        parentDir[parentLen] = u'\0';
        if (!FileSystem::JoinPath(parentDir, S("EndfieldTradeHUD"), legacyDir, FileSystem::MaxPathLength) || !FileSystem::Exists(legacyDir))
            return;

        SArenaTemp scratch = SArena_BeginScratch();
        auto copyIfMissing = [&](const SChar* srcLeaf, const SChar* dstLeaf)
        {
            SChar srcPath[FileSystem::MaxPathLength] = {}, dstPath[FileSystem::MaxPathLength] = {};
            if (!FileSystem::JoinPath(legacyDir, srcLeaf, srcPath, FileSystem::MaxPathLength) ||
                !FileSystem::JoinPath(appDataDir, dstLeaf, dstPath, FileSystem::MaxPathLength) || FileSystem::Exists(dstPath) ||
                !FileSystem::Exists(srcPath))
                return;
            u8* bytes = nullptr;
            u64 size = 0;
            if (FileSystem::ReadEntireFile(srcPath, scratch.Arena, &bytes, &size, 8ull * 1024ull * 1024ull) && bytes && size > 0)
            {
                FileSystem::MakeDirectory(appDataDir);
                FileSystem::WriteEntireFileAtomic(dstPath, bytes, size);
            }
        };
        copyIfMissing(S("endfield_paper_state.json"), S("obsidian_paper_state.json"));
        copyIfMissing(S("okx_api_cred.bin"), S("okx_api_cred.bin"));
        SArena_EndScratch(scratch);
    }

    void SaveEngineState(const EngineState* eng)
    {
        if (!eng || !eng->PersistFilePath[0] || eng->AutomationMode) return;

        SArenaTemp scratch = SArena_BeginScratch();
        SArena* a = scratch.Arena;

        Json::Value root = Json::MakeObject(a, 13);
        Json::ObjectSet(a, &root, S("mode"), Json::MakeNumber((f64)(u8)eng->Mode));
        Json::ObjectSet(a, &root, S("selectedInstrument"), Json::MakeNumber((f64)eng->SelectedInstrument));
        Json::ObjectSet(a, &root, S("selectedInstId"), Json::MakeString(a, ActiveInstrument(eng).InstId));
        Json::ObjectSet(a, &root, S("selectedBarIndex"), Json::MakeNumber((f64)(eng->SelectedBarIndex < 6 ? eng->SelectedBarIndex : 2)));
        Json::ObjectSet(a, &root, S("lang"), Json::MakeNumber((f64)(u8)eng->Language));

        const WindowPlacementState& wp = eng->Prefs.Window;
        if (wp.HasSaved && wp.Width >= 640 && wp.Height >= 480 && wp.X > -30000 && wp.Y > -30000)
            Json::ObjectSet(a, &root, S("window"), SerializeWindowPlacement(a, wp));
        WriteWindowPlacementArray(a, &root, S("indicatorWindows"), eng->Prefs.IndicatorWindows, MaxSubIndicators, 360, 160);
        WriteWindowPlacementArray(a, &root, S("deckWindows"), eng->Prefs.DeckWindows, MaxDeckModules, 260, 180);

        u32 effSubMask = eng->Prefs.SubIndicatorActiveMask & AllSubIndicatorsMask;
        const u32 legLow5 = eng->Prefs.LegacyLow5SubMask();
        if ((effSubMask & 0x1Fu) != legLow5 && effSubMask == DefaultSubIndicatorMask) effSubMask = (effSubMask & ~0x1Fu) | legLow5;
        const u32 effDetachedMask = eng->Prefs.DetachedIndicatorMask & effSubMask;
        const u32 effDeckMask = (u32)(eng->Prefs.DetachedDeckMask & AllDeckModulesMask);

        Json::Value prefs = Json::MakeObject(a, 29);
        Json::ObjectSet(a, &prefs, S("showRightOrderRail"), Json::MakeBool(eng->Prefs.ShowRightOrderRail));
        Json::ObjectSet(a, &prefs, S("useConfirmBand"), Json::MakeBool(eng->Prefs.UseConfirmBand));
        Json::ObjectSet(a, &prefs, S("useChartOrderConfirm"), Json::MakeBool(eng->Prefs.UseChartOrderConfirm));
        Json::ObjectSet(a, &prefs, S("showExtremes"), Json::MakeBool(eng->Prefs.ShowExtremes));
        Json::ObjectSet(a, &prefs, S("showPositionLines"), Json::MakeBool(eng->Prefs.ShowPositionLines));
        Json::ObjectSet(a, &prefs, S("showCrosshair"), Json::MakeBool(eng->Prefs.ShowCrosshair));
        Json::ObjectSet(a, &prefs, S("showFillMarkers"), Json::MakeBool(eng->Prefs.ShowFillMarkers));
        Json::ObjectSet(a, &prefs, S("showEma"), Json::MakeBool(eng->Prefs.ShowEma));
        Json::ObjectSet(a, &prefs, S("showMa"), Json::MakeBool(eng->Prefs.ShowMa));
        Json::ObjectSet(a, &prefs, S("showBoll"), Json::MakeBool(eng->Prefs.ShowBoll));
        Json::ObjectSet(a, &prefs, S("showVwap"), Json::MakeBool(eng->Prefs.ShowVwap));
        Json::ObjectSet(a, &prefs, S("showSar"), Json::MakeBool(eng->Prefs.ShowSar));
        Json::ObjectSet(a, &prefs, S("showSubVol"), Json::MakeBool((effSubMask & (1u << 0)) != 0));
        Json::ObjectSet(a, &prefs, S("showSubMacd"), Json::MakeBool((effSubMask & (1u << 1)) != 0));
        Json::ObjectSet(a, &prefs, S("showSubRsi"), Json::MakeBool((effSubMask & (1u << 2)) != 0));
        Json::ObjectSet(a, &prefs, S("showSubKdj"), Json::MakeBool((effSubMask & (1u << 3)) != 0));
        Json::ObjectSet(a, &prefs, S("showSubAtr"), Json::MakeBool((effSubMask & (1u << 4)) != 0));
        Json::ObjectSet(a, &prefs, S("subIndicatorActiveMask"), Json::MakeNumber((f64)effSubMask));
        Json::ObjectSet(a, &prefs, S("detachedIndicatorMask"), Json::MakeNumber((f64)effDetachedMask));
        Json::Value weightsArr = Json::MakeArray(a, MaxSubIndicators);
        for (u32 i = 0; i < MaxSubIndicators; i++)
            Json::ArrayPush(a, &weightsArr, Json::MakeNumber((f64)ClampF32(eng->Prefs.SubPaneWeights[i], 0.35f, 3.0f, 1.0f)));
        Json::ObjectSet(a, &prefs, S("subPaneWeights"), weightsArr);
        Json::ObjectSet(a, &prefs, S("chartDeckRatio"), Json::MakeNumber((f64)ClampF32(eng->Prefs.ChartDeckRatio, 0.42f, 0.80f, 0.60f)));
        Json::ObjectSet(a, &prefs, S("lightChartPaperWell"), Json::MakeBool(eng->Prefs.LightChartPaperWell));
        Json::ObjectSet(a, &prefs, S("magneticWindowSnap"), Json::MakeBool(eng->Prefs.MagneticWindowSnap));
        Json::ObjectSet(a, &prefs, S("showPopoutButtons"), Json::MakeBool(eng->Prefs.ShowPopoutButtons));
        Json::ObjectSet(a, &prefs, S("detachedDeckMask"), Json::MakeNumber((f64)effDeckMask));
        Json::ObjectSet(a, &prefs, S("primaryChartMode"),
                        Json::MakeNumber((f64)(eng->Prefs.PrimaryChartMode < 6 ? eng->Prefs.PrimaryChartMode : 1)));
        Json::ObjectSet(a, &prefs, S("simInitialUsdt"), Json::MakeNumber(eng->Prefs.SimInitialUsdt));
        Json::ObjectSet(a, &prefs, S("authMode"), Json::MakeNumber((f64)(u8)eng->Prefs.AuthMode));
        Json::ObjectSet(a, &prefs, S("okxSite"), Json::MakeNumber((f64)(u8)eng->Prefs.Site));
        Json::ObjectSet(a, &root, S("prefs"), prefs);

        // Watchlist & ledger-referenced symbols persistence (skip unreferenced removed tombstones)
        Json::Value watchArr = Json::MakeArray(a, eng->InstrumentCount);
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            const InstrumentSpec& s = eng->Instruments[i];
            if (!s.InWatchlist && !EngineDetail::IsInstrumentReferencedByLedger(eng, s.InstId, s.Type)) continue;

            Json::Value jw = Json::MakeObject(a, 11);
            Json::ObjectSet(a, &jw, S("instId"), Json::MakeString(a, s.InstId));
            Json::ObjectSet(a, &jw, S("type"), Json::MakeNumber((f64)(u8)s.Type));
            Json::ObjectSet(a, &jw, S("category"), Json::MakeNumber((f64)(u8)s.Category));
            Json::ObjectSet(a, &jw, S("tickSize"), Json::MakeNumber(s.TickSize));
            Json::ObjectSet(a, &jw, S("lotSize"), Json::MakeNumber(s.LotSize));
            Json::ObjectSet(a, &jw, S("ctVal"), Json::MakeNumber(s.ContractVal));
            Json::ObjectSet(a, &jw, S("minOrderQty"), Json::MakeNumber(s.MinOrderQty));
            Json::ObjectSet(a, &jw, S("maxLeverage"), Json::MakeNumber(s.MaxLeverage));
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
            if (len8 > 0) FileSystem::WriteEntireFileAtomic(eng->PersistFilePath, utf8, len8);
        }

        SArena_EndScratch(scratch);
    }

    bool LoadEngineState(EngineState* eng)
    {
        if (!eng || !eng->PersistFilePath[0] || eng->AutomationMode || !FileSystem::Exists(eng->PersistFilePath)) return false;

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

        const u32 barVal = Json::AsUInt(Json::Get(&root, S("selectedBarIndex")), eng->SelectedBarIndex);
        eng->SelectedBarIndex = barVal < 6 ? barVal : 2;

        const Json::Value* prefs = Json::Get(&root, S("prefs"));
        if (Json::IsObject(prefs))
        {
            eng->Prefs.ShowRightOrderRail = Json::AsBool(Json::Get(prefs, S("showRightOrderRail")), false);
            eng->Prefs.UseConfirmBand = Json::AsBool(Json::Get(prefs, S("useConfirmBand")), true);
            eng->Prefs.UseChartOrderConfirm = Json::AsBool(Json::Get(prefs, S("useChartOrderConfirm")), false);
            eng->Prefs.ShowExtremes = Json::AsBool(Json::Get(prefs, S("showExtremes")), true);
            eng->Prefs.ShowPositionLines = Json::AsBool(Json::Get(prefs, S("showPositionLines")), true);
            eng->Prefs.ShowCrosshair = Json::AsBool(Json::Get(prefs, S("showCrosshair")), true);
            eng->Prefs.ShowFillMarkers = Json::AsBool(Json::Get(prefs, S("showFillMarkers")), true);
            eng->Prefs.ShowEma = Json::AsBool(Json::Get(prefs, S("showEma")), eng->Prefs.ShowEma);
            eng->Prefs.ShowMa = Json::AsBool(Json::Get(prefs, S("showMa")), eng->Prefs.ShowMa);
            eng->Prefs.ShowBoll = Json::AsBool(Json::Get(prefs, S("showBoll")), eng->Prefs.ShowBoll);
            eng->Prefs.ShowVwap = Json::AsBool(Json::Get(prefs, S("showVwap")), eng->Prefs.ShowVwap);
            eng->Prefs.ShowSar = Json::AsBool(Json::Get(prefs, S("showSar")), eng->Prefs.ShowSar);
            eng->Prefs.ShowSubVol = Json::AsBool(Json::Get(prefs, S("showSubVol")), eng->Prefs.ShowSubVol);
            eng->Prefs.ShowSubMacd = Json::AsBool(Json::Get(prefs, S("showSubMacd")), eng->Prefs.ShowSubMacd);
            eng->Prefs.ShowSubRsi = Json::AsBool(Json::Get(prefs, S("showSubRsi")), eng->Prefs.ShowSubRsi);
            eng->Prefs.ShowSubKdj = Json::AsBool(Json::Get(prefs, S("showSubKdj")), eng->Prefs.ShowSubKdj);
            eng->Prefs.ShowSubAtr = Json::AsBool(Json::Get(prefs, S("showSubAtr")), eng->Prefs.ShowSubAtr);
            eng->Prefs.SyncSubMaskFromLegacyBools();

            if (const Json::Value* wArr = Json::Get(prefs, S("subPaneWeights")); Json::IsArray(wArr))
            {
                const u32 n = wArr->ArrayValue.Count < MaxSubIndicators ? wArr->ArrayValue.Count : MaxSubIndicators;
                for (u32 i = 0; i < n; i++)
                {
                    if (const Json::Value* jv = &wArr->ArrayValue.Items[i]; Json::IsNumber(jv))
                    {
                        const f64 raw = Json::AsNumber(jv, 1.0);
                        if (std::isfinite(raw)) eng->Prefs.SubPaneWeights[i] = ClampF32((f32)raw, 0.35f, 3.0f, 1.0f);
                    }
                }
            }
            if (const Json::Value* jRatio = Json::Get(prefs, S("chartDeckRatio")); Json::IsNumber(jRatio))
            {
                const f64 ratio = Json::AsNumber(jRatio, (f64)eng->Prefs.ChartDeckRatio);
                if (std::isfinite(ratio)) eng->Prefs.ChartDeckRatio = ClampF32((f32)ratio, 0.42f, 0.80f, 0.60f);
            }
            eng->Prefs.LightChartPaperWell = Json::AsBool(Json::Get(prefs, S("lightChartPaperWell")), eng->Prefs.LightChartPaperWell);
            eng->Prefs.MagneticWindowSnap = Json::AsBool(Json::Get(prefs, S("magneticWindowSnap")), true);
            eng->Prefs.ShowPopoutButtons = Json::AsBool(Json::Get(prefs, S("showPopoutButtons")), false);

            const u32 chartModeVal = Json::AsUInt(Json::Get(prefs, S("primaryChartMode")), (u32)eng->Prefs.PrimaryChartMode);
            eng->Prefs.PrimaryChartMode = chartModeVal < 6 ? (u8)chartModeVal : 1;
            const f64 initCap = Json::AsNumber(Json::Get(prefs, S("simInitialUsdt")), eng->Prefs.SimInitialUsdt);
            if (std::isfinite(initCap) && initCap >= 1.0) eng->Prefs.SimInitialUsdt = initCap;
            const u32 authVal = Json::AsUInt(Json::Get(prefs, S("authMode")), (u32)eng->Prefs.AuthMode);
            eng->Prefs.AuthMode = (authVal == 1) ? OkxAuthMode::CliOAuth : OkxAuthMode::ApiKey;
            const u32 siteVal = Json::AsUInt(Json::Get(prefs, S("okxSite")), (u32)eng->Prefs.Site);
            eng->Prefs.Site = siteVal <= 3 ? (OkxSite)siteVal : OkxSite::Global;
        }

        if (!Json::IsObject(prefs) || !Json::Get(prefs, S("showPopoutButtons")))
            eng->Prefs.ShowPopoutButtons = Json::AsBool(Json::Get(&root, S("showPopoutButtons")), false);

        if (const Json::Value* jSubMask = LookupPrefOrRootNumber(prefs, &root, S("subIndicatorActiveMask")))
        {
            const f64 maskNum = Json::AsNumber(jSubMask, (f64)eng->Prefs.SubIndicatorActiveMask);
            if (std::isfinite(maskNum) && maskNum >= 0.0 && maskNum <= 65535.0)
            {
                eng->Prefs.SubIndicatorActiveMask = ((u32)maskNum) & AllSubIndicatorsMask;
                eng->Prefs.SyncLegacySubBoolsFromMask();
            }
        }
        if (const Json::Value* jDetMask = LookupPrefOrRootNumber(prefs, &root, S("detachedIndicatorMask")))
        {
            const f64 detNum = Json::AsNumber(jDetMask, 0.0);
            if (std::isfinite(detNum) && detNum >= 0.0 && detNum <= 65535.0)
            {
                eng->Prefs.DetachedIndicatorMask = ((u32)detNum) & AllSubIndicatorsMask;
                eng->Prefs.SubIndicatorActiveMask |= eng->Prefs.DetachedIndicatorMask;
                eng->Prefs.SyncLegacySubBoolsFromMask();
            }
        }
        eng->Prefs.DetachedDeckMask = 0u;
        if (const Json::Value* jDeckMask = LookupPrefOrRootNumber(prefs, &root, S("detachedDeckMask")))
        {
            const f64 deckNum = Json::AsNumber(jDeckMask, 0.0);
            if (std::isfinite(deckNum) && deckNum >= 0.0 && deckNum <= 65535.0)
                eng->Prefs.DetachedDeckMask = (u8)(((u32)deckNum) & AllDeckModulesMask);
        }

        TryParseWindowPlacement(Json::Get(&root, S("window")), 640, 480, &eng->Prefs.Window);
        ReadWindowPlacementArray(&root, prefs, S("indicatorWindows"), eng->Prefs.IndicatorWindows, MaxSubIndicators, 360, 160);
        ReadWindowPlacementArray(&root, prefs, S("deckWindows"), eng->Prefs.DeckWindows, MaxDeckModules, 260, 180);

        // Restore watchlist & custom instruments BEFORE selectedInstrument resolution
        bool reseededInst[MaxInstruments] = {};
        if (const Json::Value* watchArr = Json::Get(&root, S("watchlist")); Json::IsArray(watchArr))
        {
            bool hasValidWatchEntry = false;
            for (u32 i = 0; i < watchArr->ArrayValue.Count; i++)
            {
                const Json::Value* jw = &watchArr->ArrayValue.Items[i];
                if (!Json::IsObject(jw)) continue;
                const SChar* id = Json::AsString(Json::Get(jw, S("instId")));
                if (id && id[0])
                {
                    hasValidWatchEntry = true;
                    break;
                }
            }
            if (hasValidWatchEntry)
            {
                for (u32 i = 0; i < eng->InstrumentCount; i++)
                {
                    eng->Instruments[i].InWatchlist = false;
                    eng->Instruments[i].IsFavorite = false;
                }
            }

            for (u32 i = 0; i < watchArr->ArrayValue.Count; i++)
            {
                const Json::Value* jw = &watchArr->ArrayValue.Items[i];
                if (!Json::IsObject(jw)) continue;
                const SChar* instId = Json::AsString(Json::Get(jw, S("instId")));
                if (!instId || !instId[0]) continue;
                const InstType tp = (InstType)(Json::AsUInt(Json::Get(jw, S("type")), 0) == 1 ? 1 : 0);
                const f64 lastPx = SanitizeFinite(Json::AsNumber(Json::Get(jw, S("lastPrice")), 100.0), 100.0, 1e-12);
                const i32 idx = EnsureInstrument(eng, instId, tp, lastPx);
                if (idx < 0) continue;

                InstrumentSpec& s = eng->Instruments[idx];
                if (Json::IsNumber(Json::Get(jw, S("lastPrice")))) s.LastPrice = lastPx;
                const u32 catVal = Json::AsUInt(Json::Get(jw, S("category")), (u32)s.Category);
                if (catVal == 0 || (catVal >= 3 && catVal <= 7)) s.Category = (InstCategory)catVal;
                const f64 tick = Json::AsNumber(Json::Get(jw, S("tickSize")), s.TickSize);
                const f64 lot = Json::AsNumber(Json::Get(jw, S("lotSize")), s.LotSize);
                const f64 ctVal = Json::AsNumber(Json::Get(jw, S("ctVal")), s.ContractVal);
                if (std::isfinite(tick) && tick > 0.0) s.TickSize = tick;
                if (std::isfinite(lot) && lot > 0.0) s.LotSize = lot;
                if (std::isfinite(ctVal) && ctVal > 0.0) s.ContractVal = ctVal;
                const f64 minOrd = Json::AsNumber(Json::Get(jw, S("minOrderQty")), s.MinOrderQty > 0.0 ? s.MinOrderQty : s.LotSize);
                s.MinOrderQty = (std::isfinite(minOrd) && minOrd > 0.0) ? minOrd : s.LotSize;
                const f64 defMaxLev = (s.Type == InstType::Spot) ? 1.0 : (s.Category == InstCategory::UsStock ? 10.0 : 20.0);
                const f64 maxLev = Json::AsNumber(Json::Get(jw, S("maxLeverage")), s.MaxLeverage >= 1.0 ? s.MaxLeverage : defMaxLev);
                s.MaxLeverage = (s.Type == InstType::Spot)
                                    ? 1.0
                                    : EngineDetail::Min64(100.0, EngineDetail::Max64(1.0, std::isfinite(maxLev) ? maxLev : defMaxLev));
                s.IsFavorite = Json::AsBool(Json::Get(jw, S("fav")), false);
                s.InWatchlist = Json::AsBool(Json::Get(jw, S("inWatch")), true);

                const f64 fundingHint = s.Type == InstType::Swap ? (s.FundingRate != 0.0 ? s.FundingRate : 0.00010) : 0.0;
                EngineDetail::PopulateSeedTelemetry(eng, s, fundingHint);
                EngineDetail::SeedCandlesForInstrument(eng, (u32)idx, s.LastPrice);
                reseededInst[(u32)idx] = true;
            }

            u32 inWatchCount = 0;
            for (u32 i = 0; i < eng->InstrumentCount; i++)
                if (eng->Instruments[i].InWatchlist) inWatchCount++;
            if (inWatchCount == 0 && eng->InstrumentCount > 0) eng->Instruments[0].InWatchlist = true;
        }

        if (eng->SelectedBarIndex != 2)
        {
            for (u32 i = 0; i < eng->InstrumentCount; i++)
                if (!reseededInst[i]) EngineDetail::SeedCandlesForInstrument(eng, i, eng->Instruments[i].LastPrice);
        }

        // Resolve active instrument by InstId first (immune to tombstone compaction index shifts), then legacy index fallback
        bool resolvedSelection = false;
        if (const SChar* selInstId = Json::AsString(Json::Get(&root, S("selectedInstId"))); selInstId && selInstId[0])
        {
            const i32 byId = FindInstrumentIndex(eng, selInstId);
            if (byId >= 0 && eng->Instruments[byId].InWatchlist)
            {
                eng->SelectedInstrument = (u32)byId;
                resolvedSelection = true;
            }
        }
        if (!resolvedSelection)
        {
            const u32 selInst = Json::AsUInt(Json::Get(&root, S("selectedInstrument")), 0);
            if (selInst < eng->InstrumentCount && eng->Instruments[selInst].InWatchlist)
            {
                eng->SelectedInstrument = selInst;
                resolvedSelection = true;
            }
        }
        if (!resolvedSelection)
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
