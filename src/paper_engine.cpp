#include "loopui/loopui.h"
#include "paper_engine.h"
#include "ai_copilot.h"
#include <cmath>
#include <stdlib.h>
#include <string.h>

namespace Trade
{
    static_assert(__is_trivially_destructible(EngineState), "EngineState must stay trivially destructible");

    namespace
    {
        constexpr const SChar* c_bars[] = { S("1m"), S("5m"), S("15m"), S("1H"), S("4H"), S("1D") };

        constexpr const SChar* PickLang(const EngineState* eng, const SChar* zh, const SChar* en) noexcept
        {
            return (eng && eng->Language == UiLang::EnUS) ? en : zh;
        }

        void SyncLocalizedEngineNames(EngineState* eng)
        {
            SStr_Copy(eng->Ledgers[(u8)LedgerKind::Mirror].Name, LedgerDisplayName(LedgerKind::Mirror, eng->Language));
            SStr_Copy(eng->Ledgers[(u8)LedgerKind::Sandbox].Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));

            if (eng->RealOkx.Synced)
            {
                if (eng->Language == UiLang::EnUS)
                {
                    SStr_Format(eng->RealOkx.StatusNote,
                        S("OKX LIVE READ-ONLY // ASSETS: %u | POS: %u | NET: %.2f USDT [mode: live]"),
                        eng->RealOkx.BalanceCount, eng->RealOkx.PositionCount, eng->RealOkx.TotalValuationUsdt);
                }
                else
                {
                    SStr_Format(eng->RealOkx.StatusNote,
                        S("OKX 实盘只读已同步 // 资产: %u | 持仓: %u | 净值: %.2f USDT [实时只读]"),
                        eng->RealOkx.BalanceCount, eng->RealOkx.PositionCount, eng->RealOkx.TotalValuationUsdt);
                }
            }
            else if (eng->RealOkx.CliLoggedIn)
            {
                SStr_Copy(eng->RealOkx.StatusNote,
                    PickLang(eng,
                        S("OKX OAuth 已登录 // 部分读取受限 — 请检查网络或会话"),
                        S("OKX OAUTH LOGGED IN // PARTIAL READ — CHECK NETWORK OR SESSION")));
            }
            else if (eng->RealOkx.LastSyncEpochSec > 0)
            {
                SStr_Copy(eng->RealOkx.StatusNote,
                    PickLang(eng,
                        S("OKX CLI 未登录 // 请在终端运行 `okx auth login`（当前使用本地种子行情）"),
                        S("OKX CLI NOT LOGGED IN // RUN `okx auth login` IN TERMINAL (USING LOCAL SEED)")));
            }
            else
            {
                SStr_Copy(eng->RealOkx.StatusNote,
                    PickLang(eng,
                        S("OKX CLI 就绪 // 点击 [同步 OKX] 获取实盘只读快照"),
                        S("OKX CLI READY // CLICK [SYNC OKX] FOR LIVE READ-ONLY SNAPSHOT")));
            }
        }

        void PushToast(EngineState* eng, u8 kind, const SChar* title, const SChar* msg)
        {
            eng->PendingToastKind = kind;
            SStr_Copy(eng->LastToastTitle, title ? title : PickLang(eng, S("系统通知"), S("SYSTEM")));
            SStr_Copy(eng->LastToastMsg, msg ? msg : S(""));
        }

        f64 Abs64(f64 v) { return v < 0.0 ? -v : v; }
        f64 Max64(f64 a, f64 b) { return a > b ? a : b; }
        f64 Min64(f64 a, f64 b) { return a < b ? a : b; }

        void PushEquityPoint(PaperLedger* ledger, f64 equity, f64 baseline)
        {
            if (equity <= 0.0) equity = 0.0;
            if (baseline <= 0.0) baseline = equity;
            if (ledger->CurveCount < MaxEquitySamples)
            {
                ledger->EquityCurve[ledger->CurveCount] = equity;
                ledger->BaselineCurve[ledger->CurveCount] = baseline;
                ledger->CurveCount++;
            }
            else
            {
                for (u32 i = 1; i < MaxEquitySamples; i++)
                {
                    ledger->EquityCurve[i - 1] = ledger->EquityCurve[i];
                    ledger->BaselineCurve[i - 1] = ledger->BaselineCurve[i];
                }
                ledger->EquityCurve[MaxEquitySamples - 1] = equity;
                ledger->BaselineCurve[MaxEquitySamples - 1] = baseline;
            }
        }

        void RecordFill(PaperLedger* ledger, const PaperOrder& filled)
        {
            if (ledger->FillCount >= MaxFills)
            {
                for (u32 i = 1; i < MaxFills; i++)
                    ledger->FillHistory[i - 1] = ledger->FillHistory[i];
                ledger->FillHistory[MaxFills - 1] = filled;
            }
            else
            {
                ledger->FillHistory[ledger->FillCount++] = filled;
            }
            ledger->TableRevision++;
        }

        void PopulateSeedTelemetry(InstrumentSpec& s, f64 fundingHint)
        {
            if (s.LastPrice <= 0.0) s.LastPrice = 100.0;
            s.Open24h = s.LastPrice / Max64(0.1, 1.0 + s.Change24hPct / 100.0);
            s.High24h = Max64(s.LastPrice, s.Open24h) * 1.024;
            s.Low24h = Min64(s.LastPrice, s.Open24h) * 0.968;
            s.MarkPrice = s.Type == InstType::Swap ? (s.LastPrice * 0.99992) : s.LastPrice;
            s.IndexPrice = s.Type == InstType::Swap ? (s.LastPrice * 0.99975) : s.LastPrice;
            s.VolBase24h = s.VolUsd24h / s.LastPrice;
            s.FundingRate = s.Type == InstType::Swap ? fundingHint : 0.0;
            s.NextFundingRate = s.Type == InstType::Swap ? (fundingHint * 0.90 + 0.000018) : 0.0;
            s.NextFundingTimeMs = s.Type == InstType::Swap ? 1796923200000ull : 0ull;
            s.OpenInterestUsd = s.Type == InstType::Swap ? (s.VolUsd24h * 0.42) : 0.0;
            s.OpenInterestBase = s.Type == InstType::Swap ? (s.OpenInterestUsd / s.LastPrice) : 0.0;
        }

        void SeedCandlesForInstrument(EngineState* eng, u32 idx, f64 anchorPrice)
        {
            constexpr u32 count = 360;
            eng->CandleCounts[idx] = count;
            eng->CandleHistoryLoading[idx] = false;
            eng->CandleHistoryExhausted[idx] = false;

            u32 rng = 0x9E3779B9u ^ (idx * 2654435761u + 17u);
            auto nextRand = [&]() -> f64
            {
                rng ^= rng << 13;
                rng ^= rng >> 17;
                rng ^= rng << 5;
                return (f64)(rng & 0xFFFFu) / 65535.0;
            };

            SArenaTemp scratch = SArena_BeginScratch();
            f64* closes = SArena_PushArrayRaw<f64>(scratch.Arena, count);

            // Generate 360 bars backwards so bar[count - 1].Close lands near anchorPrice
            closes[count - 1] = anchorPrice;
            const f64 volStep = anchorPrice * 0.0036;
            for (i32 i = (i32)count - 2; i >= 0; i--)
            {
                const f64 drift = (nextRand() - 0.493) * volStep;
                const f64 fastWave = sin((f64)i * 0.16 + (f64)idx) * (volStep * 0.34);
                const f64 macroWave = cos((f64)i * 0.042 + (f64)(idx * 2)) * (volStep * 0.28);
                closes[i] = Max64(anchorPrice * 0.38, closes[i + 1] - drift - fastWave - macroWave);
            }

            const u64 nowMs = 1796894400000ull;
            const f64 unitVolScale = 1000.0 / Max64(1e-6, anchorPrice * 0.01);
            for (u32 i = 0; i < count; i++)
            {
                CandleBar& b = eng->Candles[idx][i];
                b.TimestampMs = nowMs - (u64)(count - 1 - i) * 900000ull;
                b.Open = i == 0 ? closes[0] * 0.998 : closes[i - 1];
                b.Close = closes[i];
                const f64 hiBase = Max64(b.Open, b.Close);
                const f64 loBase = Min64(b.Open, b.Close);
                const f64 wickUp = nextRand() * volStep * 0.78;
                const f64 wickDn = nextRand() * volStep * 0.78;
                b.High = hiBase + wickUp;
                b.Low = Max64(anchorPrice * 0.25, loBase - wickDn);
                const f64 impulse = 1.0 + Min64(2.2, Abs64(b.Close - b.Open) / Max64(1e-12, volStep));
                b.Volume = (45.0 + nextRand() * 240.0) * impulse * unitVolScale;
            }

            SArena_EndScratch(scratch);
            RecomputeTechnicals(eng, idx);
            SynthesizeOrderBookFromPrice(eng, idx);
        }

        f64 ComputeBookWalkFillPrice(const EngineState* eng, u32 instIdx, OrderSide side, f64 qty)
        {
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const BookLevel* levels = (side == OrderSide::Buy) ? book.Asks : book.Bids;
            const u32 count = (side == OrderSide::Buy) ? book.AskCount : book.BidCount;

            if (count == 0 || spec.LastPrice <= 0.0)
                return spec.LastPrice;

            f64 remaining = qty;
            f64 cost = 0.0;
            f64 lastLvlPx = levels[0].Price;
            for (u32 i = 0; i < count && remaining > 1e-9; i++)
            {
                if (levels[i].Price <= 0.0 || levels[i].Size <= 0.0) continue;
                const f64 take = Min64(remaining, levels[i].Size);
                cost += take * levels[i].Price;
                remaining -= take;
                lastLvlPx = levels[i].Price;
            }
            if (remaining > 1e-9)
            {
                const f64 slip = side == OrderSide::Buy ? 1.0005 : 0.9995;
                cost += remaining * (lastLvlPx * slip);
            }
            return qty > 1e-9 ? (cost / qty) : levels[0].Price;
        }

        f64 LookupFeeRate(const EngineState* eng, InstType type, bool isMaker)
        {
            if (type == InstType::Spot)
                return isMaker ? eng->RealOkx.SpotMakerFee : eng->RealOkx.SpotTakerFee;
            return isMaker ? eng->RealOkx.SwapMakerFee : eng->RealOkx.SwapTakerFee;
        }

        f64 OrderLockedCash(const PaperOrder& ord)
        {
            if (ord.ReduceOnly) return 0.0;
            if (ord.Type == InstType::Spot)
                return ord.Side == OrderSide::Buy ? (ord.Price * ord.Quantity) : 0.0;
            return (ord.Price * ord.Quantity) / Max64(1.0, ord.Leverage);
        }

        void RefreshLedgerValuation(EngineState* eng, PaperLedger* ledger)
        {
            f64 totalMargin = 0.0;
            f64 totalSpotVal = 0.0;
            f64 totalUpnl = 0.0;

            for (u32 i = 0; i < ledger->PositionCount; i++)
            {
                PaperPosition& pos = ledger->Positions[i];
                const i32 idx = FindInstrumentIndex(eng, pos.InstId);
                if (idx >= 0)
                {
                    const f64 px = eng->Instruments[idx].MarkPrice > 0.0
                        ? eng->Instruments[idx].MarkPrice
                        : eng->Instruments[idx].LastPrice;
                    if (px > 0.0) pos.MarkPrice = px;
                }

                if (pos.Type == InstType::Spot)
                {
                    const f64 mktVal = pos.Quantity * pos.MarkPrice;
                    const f64 costVal = pos.Quantity * pos.AvgEntry;
                    pos.UnrealizedPnl = mktVal - costVal;
                    pos.MarginUsed = costVal;
                    pos.UnrealizedRoePct = costVal > 1e-6 ? (pos.UnrealizedPnl / costVal) * 100.0 : 0.0;
                    pos.EstLiqPrice = 0.0;
                    totalSpotVal += mktVal;
                    totalUpnl += pos.UnrealizedPnl;
                }
                else
                {
                    const f64 lev = Max64(1.0, pos.Leverage);
                    const f64 notional = pos.Quantity * pos.MarkPrice;
                    const f64 entryNotional = pos.Quantity * pos.AvgEntry;
                    pos.MarginUsed = entryNotional / lev;
                    pos.UnrealizedPnl = (pos.Side == PosSide::Long)
                        ? (notional - entryNotional)
                        : (entryNotional - notional);
                    pos.UnrealizedRoePct = pos.MarginUsed > 1e-6 ? (pos.UnrealizedPnl / pos.MarginUsed) * 100.0 : 0.0;
                    // Maintenance margin ~ 0.5% approx
                    const f64 maintFactor = Max64(0.01, (1.0 / lev) - 0.005);
                    pos.EstLiqPrice = (pos.Side == PosSide::Long)
                        ? Max64(0.0, pos.AvgEntry * (1.0 - maintFactor))
                        : (pos.AvgEntry * (1.0 + maintFactor));
                    totalMargin += pos.MarginUsed;
                    totalUpnl += pos.UnrealizedPnl;
                }
            }

            // Include locked cash/margin in resting open orders
            f64 lockedOpenOrders = 0.0;
            for (u32 i = 0; i < ledger->OpenOrderCount; i++)
            {
                lockedOpenOrders += OrderLockedCash(ledger->OpenOrders[i]);
            }

            ledger->TotalMarginUsed = totalMargin + lockedOpenOrders;
            ledger->TotalSpotValue = totalSpotVal;
            ledger->TotalUnrealizedPnl = totalUpnl;
            ledger->TotalEquityUsdt = ledger->CashUsdt + totalSpotVal + totalMargin + lockedOpenOrders + totalUpnl;
        }

        void ApplyFillToPositions(EngineState* eng, PaperLedger* ledger, PaperOrder* ord)
        {
            const f64 fillPx = ord->FilledPrice;
            const f64 qty = ord->Quantity;
            const f64 lev = ord->Type == InstType::Spot ? 1.0 : Max64(1.0, ord->Leverage);

            // Locate existing position for this InstId
            i32 existingIdx = -1;
            for (u32 i = 0; i < ledger->PositionCount; i++)
            {
                if (SStr_Compare(ledger->Positions[i].InstId, ord->InstId) == 0 && ledger->Positions[i].Type == ord->Type)
                {
                    existingIdx = (i32)i;
                    break;
                }
            }

            if (ord->Type == InstType::Spot)
            {
                if (ord->Side == OrderSide::Buy)
                {
                    const f64 cost = fillPx * qty + ord->FeeUsdt;
                    ledger->CashUsdt -= cost;
                    if (existingIdx >= 0)
                    {
                        PaperPosition& p = ledger->Positions[existingIdx];
                        const f64 totalQty = p.Quantity + qty;
                        p.AvgEntry = (p.AvgEntry * p.Quantity + fillPx * qty) / totalQty;
                        p.Quantity = totalQty;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                    }
                    else if (ledger->PositionCount < MaxPositions)
                    {
                        PaperPosition& p = ledger->Positions[ledger->PositionCount++];
                        p = {};
                        p.Id = ledger->NextPositionId++;
                        SStr_Copy(p.InstId, ord->InstId);
                        p.Type = InstType::Spot;
                        p.Side = PosSide::Long;
                        p.Quantity = qty;
                        p.AvgEntry = fillPx;
                        p.MarkPrice = fillPx;
                        p.Leverage = 1.0;
                        p.TpPrice = ord->TpPrice;
                        p.SlPrice = ord->SlPrice;
                    }
                }
                else // SPOT Sell
                {
                    if (existingIdx >= 0)
                    {
                        PaperPosition& p = ledger->Positions[existingIdx];
                        const f64 closeQty = Min64(p.Quantity, qty);
                        const f64 grossProceeds = closeQty * fillPx;
                        const f64 pnl = (fillPx - p.AvgEntry) * closeQty - ord->FeeUsdt;
                        ledger->CashUsdt += grossProceeds - ord->FeeUsdt;
                        ledger->RealizedPnlUsdt += pnl;
                        ord->RealizedPnl = pnl;
                        ledger->ClosedTrades++;
                        if (pnl > 0.0) ledger->WinningTrades++;

                        p.Quantity -= closeQty;
                        if (p.Quantity <= 1e-7)
                        {
                            for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                ledger->Positions[k - 1] = ledger->Positions[k];
                            ledger->PositionCount--;
                        }
                    }
                }
            }
            else // SWAP (Net-mode perpetual futures)
            {
                const PosSide orderDir = (ord->Side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
                if (existingIdx < 0)
                {
                    if (!ord->ReduceOnly && ledger->PositionCount < MaxPositions)
                    {
                        const f64 margin = (fillPx * qty) / lev;
                        ledger->CashUsdt -= (margin + ord->FeeUsdt);
                        PaperPosition& p = ledger->Positions[ledger->PositionCount++];
                        p = {};
                        p.Id = ledger->NextPositionId++;
                        SStr_Copy(p.InstId, ord->InstId);
                        p.Type = InstType::Swap;
                        p.Side = orderDir;
                        p.Quantity = qty;
                        p.AvgEntry = fillPx;
                        p.MarkPrice = fillPx;
                        p.Leverage = lev;
                        p.MarginUsed = margin;
                        p.TpPrice = ord->TpPrice;
                        p.SlPrice = ord->SlPrice;
                    }
                }
                else
                {
                    PaperPosition& p = ledger->Positions[existingIdx];
                    if (p.Side == orderDir)
                    {
                        // Add to same-side position
                        const f64 addMargin = (fillPx * qty) / lev;
                        ledger->CashUsdt -= (addMargin + ord->FeeUsdt);
                        const f64 newQty = p.Quantity + qty;
                        p.AvgEntry = (p.AvgEntry * p.Quantity + fillPx * qty) / newQty;
                        p.Quantity = newQty;
                        p.Leverage = lev;
                        p.MarginUsed += addMargin;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                    }
                    else
                    {
                        // Reduce or flip opposite-side position
                        const f64 closeQty = Min64(p.Quantity, qty);
                        const f64 releasedMargin = p.MarginUsed * (closeQty / Max64(1e-9, p.Quantity));
                        const f64 rawPnl = (p.Side == PosSide::Long)
                            ? (fillPx - p.AvgEntry) * closeQty
                            : (p.AvgEntry - fillPx) * closeQty;
                        const f64 netPnl = rawPnl - ord->FeeUsdt;

                        ledger->CashUsdt += releasedMargin + rawPnl - ord->FeeUsdt;
                        ledger->RealizedPnlUsdt += netPnl;
                        ord->RealizedPnl = netPnl;
                        ledger->ClosedTrades++;
                        if (netPnl > 0.0) ledger->WinningTrades++;

                        p.Quantity -= closeQty;
                        p.MarginUsed -= releasedMargin;

                        const f64 remFlip = ord->ReduceOnly ? 0.0 : (qty - closeQty);
                        if (p.Quantity <= 1e-7)
                        {
                            if (remFlip > 1e-7)
                            {
                                const f64 flipMargin = (fillPx * remFlip) / lev;
                                ledger->CashUsdt -= flipMargin;
                                p.Side = orderDir;
                                p.Quantity = remFlip;
                                p.AvgEntry = fillPx;
                                p.Leverage = lev;
                                p.MarginUsed = flipMargin;
                                p.RealBaseQty = 0.0;
                                p.TpPrice = ord->TpPrice;
                                p.SlPrice = ord->SlPrice;
                            }
                            else
                            {
                                for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                    ledger->Positions[k - 1] = ledger->Positions[k];
                                ledger->PositionCount--;
                            }
                        }
                    }
                }
            }

            ledger->TotalFeesUsdt += ord->FeeUsdt;
            ledger->TableRevision++;
            RefreshLedgerValuation(eng, ledger);
        }
    }

    const SChar* BarIntervalName(u32 barIndex)
    {
        return barIndex < 6 ? c_bars[barIndex] : c_bars[2];
    }

    const SChar* LedgerDisplayName(LedgerKind kind, UiLang lang)
    {
        const bool zh = (lang == UiLang::ZhCN);
        if (kind == LedgerKind::Sandbox)
            return zh ? S("02 / 100K 独立沙盒") : S("02 / SANDBOX 100K");
        return zh ? S("01 / OKX 实盘镜像") : S("01 / OKX MIRROR");
    }

    void SetLanguage(EngineState* eng, UiLang lang)
    {
        if (!eng) return;
        eng->Language = lang;
        SyncLocalizedEngineNames(eng);
        if (!eng->AiState.Busy && !Ai::IsRequestInFlight())
            Ai::RunLocalQuantAnalysis(eng);
        SaveEngineState(eng);
    }

    void ToggleLanguage(EngineState* eng)
    {
        if (!eng) return;
        SetLanguage(eng, eng->Language == UiLang::ZhCN ? UiLang::EnUS : UiLang::ZhCN);
    }

    PaperLedger& ActiveLedger(EngineState* eng)
    {
        return eng->Ledgers[(u8)eng->ActiveLedger];
    }

    const PaperLedger& ActiveLedger(const EngineState* eng)
    {
        return eng->Ledgers[(u8)eng->ActiveLedger];
    }

    const InstrumentSpec& ActiveInstrument(const EngineState* eng)
    {
        return eng->Instruments[eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0];
    }

    i32 FindInstrumentIndex(const EngineState* eng, const SChar* instId)
    {
        if (!instId || !instId[0]) return -1;
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            if (SStr_CompareIgnoreCaseAscii(eng->Instruments[i].InstId, instId) == 0)
                return (i32)i;
        }
        return -1;
    }

    i32 FindCatalogIndex(const EngineState* eng, const SChar* instId)
    {
        if (!eng || !instId || !instId[0]) return -1;
        for (u32 i = 0; i < eng->CatalogCount; i++)
        {
            if (SStr_CompareIgnoreCaseAscii(eng->Catalog[i].InstId, instId) == 0)
                return (i32)i;
        }
        return -1;
    }

    i32 EnsureInstrument(EngineState* eng, const SChar* instId, InstType type, f64 priceHint)
    {
        const i32 found = FindInstrumentIndex(eng, instId);
        if (found >= 0) return found;
        if (eng->InstrumentCount >= MaxInstruments) return -1;

        const i32 catIdx = FindCatalogIndex(eng, instId);
        const u32 idx = eng->InstrumentCount++;
        InstrumentSpec& s = eng->Instruments[idx];
        s = {};

        if (catIdx >= 0)
        {
            const CatalogInstrument& c = eng->Catalog[catIdx];
            SStr_Copy(s.InstId, c.InstId);
            SStr_Copy(s.BaseCcy, c.BaseCcy);
            SStr_Copy(s.QuoteCcy, c.QuoteCcy[0] ? c.QuoteCcy : S("USDT"));
            s.Type = c.Type;
            s.TickSize = c.TickSize > 0.0 ? c.TickSize : 0.01;
            s.LotSize = c.LotSize > 0.0 ? c.LotSize : 0.001;
            s.ContractVal = c.ContractVal > 0.0 ? c.ContractVal : 1.0;
            s.LastPrice = priceHint > 0.0 ? priceHint : (c.LastPrice > 0.0 ? c.LastPrice : 100.0);
            s.Change24hPct = c.Change24hPct;
            s.VolUsd24h = c.VolUsd24h > 0.0 ? c.VolUsd24h : 48000000.0;
        }
        else
        {
            SStr_Copy(s.InstId, instId);
            u32 dash = 0;
            while (instId[dash] && instId[dash] != u'-' && dash < 11)
            {
                s.BaseCcy[dash] = instId[dash];
                dash++;
            }
            s.BaseCcy[dash] = u'\0';
            SStr_Copy(s.QuoteCcy, S("USDT"));
            s.Type = type;
            const f64 px = priceHint > 0.0 ? priceHint : 100.0;
            s.TickSize = px >= 1000.0 ? 0.1 : (px >= 1.0 ? 0.001 : (px >= 0.005 ? 0.00001 : 0.00000001));
            s.LotSize = px >= 1000.0 ? 0.001 : (px >= 1.0 ? 0.01 : 1.0);
            s.ContractVal = 1.0;
            s.LastPrice = px;
            s.Change24hPct = 1.52;
            s.VolUsd24h = 48000000.0;
        }

        s.InWatchlist = true;
        s.IsFavorite = false;
        PopulateSeedTelemetry(s, s.Type == InstType::Swap ? 0.00010 : 0.0);
        SeedCandlesForInstrument(eng, idx, s.LastPrice);
        return (i32)idx;
    }

    void ToggleFavoriteInstrument(EngineState* eng, u32 instIdx)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        InstrumentSpec& s = eng->Instruments[instIdx];
        s.IsFavorite = !s.IsFavorite;
        if (s.IsFavorite) s.InWatchlist = true;
        SaveEngineState(eng);
    }

    i32 AddCatalogInstrumentToWatchlist(EngineState* eng, u32 catalogIdx, bool markFavorite, bool selectNow)
    {
        if (!eng || catalogIdx >= eng->CatalogCount) return -1;
        const CatalogInstrument& c = eng->Catalog[catalogIdx];

        i32 idx = FindInstrumentIndex(eng, c.InstId);
        if (idx < 0)
        {
            if (eng->InstrumentCount >= MaxInstruments)
            {
                PushToast(eng, 3,
                    PickLang(eng, S("自选列表已满"), S("WATCHLIST FULL")),
                    PickLang(eng, S("最多同时监控 48 个交易标的，请先移除不常用标的。"), S("Maximum 48 watchlist instruments reached; remove unused symbols first.")));
                return -1;
            }
            idx = EnsureInstrument(eng, c.InstId, c.Type, c.LastPrice);
            if (idx < 0) return -1;
        }

        InstrumentSpec& s = eng->Instruments[idx];
        s.InWatchlist = true;
        if (markFavorite) s.IsFavorite = true;
        if (selectNow) eng->SelectedInstrument = (u32)idx;

        SaveEngineState(eng);
        PushToast(eng, 2,
            PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")),
            s.InstId);
        return idx;
    }

    i32 AddSymbolByIdToWatchlist(EngineState* eng, const SChar* instId, bool markFavorite, bool selectNow)
    {
        if (!eng || !instId) return -1;

        // Trim whitespace and uppercase ASCII characters
        u32 start = 0;
        while (instId[start] == u' ' || instId[start] == u'\t') start++;
        u32 end = SStr_Length(instId);
        while (end > start && (instId[end - 1] == u' ' || instId[end - 1] == u'\t')) end--;
        if (end <= start)
        {
            PushToast(eng, 3,
                PickLang(eng, S("无效标的代码"), S("INVALID SYMBOL")),
                PickLang(eng, S("请输入有效的 OKX 标的代码（如 DOGE-USDT-SWAP 或 PEPE）。"), S("Enter a valid OKX symbol (e.g. DOGE-USDT-SWAP or PEPE).")));
            return -1;
        }

        SChar cleanId[32] = {};
        const u32 copyLen = (end - start) < 31 ? (end - start) : 31;
        bool hasDash = false;
        for (u32 i = 0; i < copyLen; i++)
        {
            SChar ch = instId[start + i];
            if (ch >= u'a' && ch <= u'z') ch = (SChar)(ch - u'a' + u'A');
            if (ch == u'/') ch = u'-';
            if (ch == u'-') hasDash = true;
            cleanId[i] = ch;
        }
        cleanId[copyLen] = u'\0';

        // 1. Exact catalog match
        const i32 exactCat = FindCatalogIndex(eng, cleanId);
        if (exactCat >= 0)
            return AddCatalogInstrumentToWatchlist(eng, (u32)exactCat, markFavorite, selectNow);

        // 2. Existing instrument match
        const i32 existing = FindInstrumentIndex(eng, cleanId);
        if (existing >= 0)
        {
            InstrumentSpec& s = eng->Instruments[existing];
            s.InWatchlist = true;
            if (markFavorite) s.IsFavorite = true;
            if (selectNow) eng->SelectedInstrument = (u32)existing;
            SaveEngineState(eng);
            PushToast(eng, 2, PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")), s.InstId);
            return existing;
        }

        // 3. Bare base ticker (e.g. "PEPE", "SUI", "DOGE") -> prefer SWAP in catalog, then SPOT
        if (!hasDash)
        {
            SChar trySwap[32], trySpot[32];
            SStr_Format(trySwap, S("%s-USDT-SWAP"), cleanId);
            const i32 swapCat = FindCatalogIndex(eng, trySwap);
            if (swapCat >= 0)
                return AddCatalogInstrumentToWatchlist(eng, (u32)swapCat, markFavorite, selectNow);

            SStr_Format(trySpot, S("%s-USDT"), cleanId);
            const i32 spotCat = FindCatalogIndex(eng, trySpot);
            if (spotCat >= 0)
                return AddCatalogInstrumentToWatchlist(eng, (u32)spotCat, markFavorite, selectNow);

            SStr_Copy(cleanId, trySwap);
        }

        if (eng->InstrumentCount >= MaxInstruments)
        {
            PushToast(eng, 3,
                PickLang(eng, S("自选列表已满"), S("WATCHLIST FULL")),
                PickLang(eng, S("最多同时监控 48 个交易标的，请先移除不常用标的。"), S("Maximum 48 watchlist instruments reached; remove unused symbols first.")));
            return -1;
        }

        const u32 cLen = SStr_Length(cleanId);
        const bool isSwap = (cLen > 5 && SStr_CompareIgnoreCaseAscii(cleanId + (cLen - 5), S("-SWAP")) == 0);
        const i32 added = EnsureInstrument(eng, cleanId, isSwap ? InstType::Swap : InstType::Spot, 10.0);
        if (added < 0) return -1;

        eng->Instruments[added].InWatchlist = true;
        if (markFavorite) eng->Instruments[added].IsFavorite = true;
        if (selectNow) eng->SelectedInstrument = (u32)added;
        SaveEngineState(eng);
        PushToast(eng, 2, PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")), eng->Instruments[added].InstId);
        return added;
    }

    bool RemoveInstrumentFromWatchlist(EngineState* eng, u32 instIdx)
    {
        if (!eng || instIdx >= eng->InstrumentCount || !eng->Instruments[instIdx].InWatchlist)
            return false;

        u32 watchCount = 0;
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            if (eng->Instruments[i].InWatchlist) watchCount++;
        }
        if (watchCount <= 1)
        {
            PushToast(eng, 3,
                PickLang(eng, S("无法移除最后标的"), S("CANNOT REMOVE LAST SYMBOL")),
                PickLang(eng, S("自选列表中至少需保留 1 个活跃标的。"), S("Keep at least one active instrument in watchlist.")));
            return false;
        }

        eng->Instruments[instIdx].InWatchlist = false;
        eng->Instruments[instIdx].IsFavorite = false;

        if (eng->SelectedInstrument == instIdx || !eng->Instruments[eng->SelectedInstrument].InWatchlist)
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

        SaveEngineState(eng);
        PushToast(eng, 1, PickLang(eng, S("已移出自选"), S("REMOVED FROM WATCHLIST")), eng->Instruments[instIdx].InstId);
        return true;
    }

    void RecomputeTechnicals(EngineState* eng, u32 instIdx)
    {
        if (instIdx >= eng->InstrumentCount) return;
        const u32 n = eng->CandleCounts[instIdx];
        TechnicalSnapshot& t = eng->Technicals[instIdx];
        if (n == 0)
        {
            const f64 p = eng->Instruments[instIdx].LastPrice;
            t = { p, p, 50.0, p * 0.008, p, p, p };
            return;
        }

        const CandleBar* bars = eng->Candles[instIdx];
        f64 ema9 = bars[0].Close;
        f64 ema21 = bars[0].Close;
        const f64 k9 = 2.0 / 10.0;
        const f64 k21 = 2.0 / 22.0;

        f64 gainSum = 0.0, lossSum = 0.0;
        f64 trSum = 0.0;
        u32 atrCount = 0;
        f64 pvSum = 0.0, volSum = 0.0;
        f64 pHigh = bars[0].High;
        f64 pLow = bars[0].Low;

        const u32 lookbackStart = n > 40 ? (n - 40) : 0;
        const u32 rsiStart = n > 15 ? (n - 15) : 1;

        for (u32 i = 0; i < n; i++)
        {
            const f64 c = bars[i].Close;
            if (i > 0)
            {
                ema9 = c * k9 + ema9 * (1.0 - k9);
                ema21 = c * k21 + ema21 * (1.0 - k21);
            }
            if (i >= lookbackStart)
            {
                if (bars[i].High > pHigh) pHigh = bars[i].High;
                if (bars[i].Low < pLow) pLow = bars[i].Low;
                const f64 typ = (bars[i].High + bars[i].Low + c) / 3.0;
                pvSum += typ * bars[i].Volume;
                volSum += bars[i].Volume;
            }
            if (i >= rsiStart && i > 0)
            {
                const f64 diff = c - bars[i - 1].Close;
                if (diff >= 0.0) gainSum += diff;
                else lossSum += -diff;

                const f64 hl = bars[i].High - bars[i].Low;
                const f64 hc = Abs64(bars[i].High - bars[i - 1].Close);
                const f64 lc = Abs64(bars[i].Low - bars[i - 1].Close);
                trSum += Max64(hl, Max64(hc, lc));
                atrCount++;
            }
        }

        t.Ema9 = ema9;
        t.Ema21 = ema21;
        if (gainSum + lossSum < 1e-9) t.Rsi14 = 50.0;
        else t.Rsi14 = 100.0 * (gainSum / (gainSum + lossSum));
        t.Atr14 = atrCount > 0 ? (trSum / (f64)atrCount) : (bars[n - 1].Close * 0.006);
        t.Vwap = volSum > 1e-9 ? (pvSum / volSum) : bars[n - 1].Close;
        t.PeriodHigh = pHigh;
        t.PeriodLow = pLow;
    }

    void SynthesizeOrderBookFromPrice(EngineState* eng, u32 instIdx)
    {
        if (instIdx >= eng->InstrumentCount) return;
        const InstrumentSpec& s = eng->Instruments[instIdx];
        OrderBookSnapshot& b = eng->Books[instIdx];
        SStr_Copy(b.InstId, s.InstId);
        const f64 mid = s.LastPrice > 0.0 ? s.LastPrice : 100.0;
        const f64 step = Max64(s.TickSize, mid * 0.00018);

        b.AskCount = 10;
        b.BidCount = 10;
        f64 cumAsk = 0.0, cumBid = 0.0;
        const f64 unitBase = Max64(0.05, 8500.0 / mid);

        for (u32 i = 0; i < 10; i++)
        {
            const f64 waveA = 0.65 + 0.55 * sin((f64)(i * 3 + instIdx) * 1.1);
            const f64 waveB = 0.72 + 0.58 * cos((f64)(i * 2 + instIdx) * 1.3);

            b.Asks[i].Price = mid + step * (0.5 + (f64)i);
            b.Asks[i].Size = unitBase * Max64(0.2, waveA) * (1.0 + (f64)i * 0.16);
            cumAsk += b.Asks[i].Size;
            b.Asks[i].CumSize = cumAsk;

            b.Bids[i].Price = Max64(s.TickSize, mid - step * (0.5 + (f64)i));
            b.Bids[i].Size = unitBase * Max64(0.2, waveB) * (1.0 + (f64)i * 0.16);
            cumBid += b.Bids[i].Size;
            b.Bids[i].CumSize = cumBid;
        }
        b.Spread = b.Asks[0].Price - b.Bids[0].Price;
        b.SpreadBps = mid > 0.0 ? (b.Spread / mid) * 10000.0 : 0.0;
        b.ImbalancePct = (cumBid + cumAsk) > 1e-9 ? ((cumBid - cumAsk) / (cumBid + cumAsk)) * 100.0 : 0.0;
    }

    void InitializeEngine(EngineState* eng, const SChar* appDataDir)
    {
        // Zero in-place via memset — NEVER materialize a ~5 MB EngineState{} temporary on the stack!
        memset(eng, 0, sizeof(EngineState));
        eng->Language = UiLang::ZhCN;
        eng->MarketStreamMode = StreamMode::OfflineSim;
        eng->LastMarketUpdateMs = 1796894400000ull;

        if (appDataDir && appDataDir[0])
        {
            FileSystem::MakeDirectory(appDataDir);
            FileSystem::JoinPath(appDataDir, S("endfield_paper_state.json"), eng->PersistFilePath, FileSystem::MaxPathLength);
        }

        // Default fee assumptions (updated live when okx account fees syncs)
        eng->RealOkx.SpotMakerFee = 0.0008;
        eng->RealOkx.SpotTakerFee = 0.0010;
        eng->RealOkx.SwapMakerFee = 0.0002;
        eng->RealOkx.SwapTakerFee = 0.0005;
        SStr_Copy(eng->RealOkx.StatusNote, S("OKX CLI 就绪 // 点击 [同步 OKX] 获取实盘只读快照"));

        struct Preset
        {
            const SChar* Id;
            const SChar* Base;
            InstType Type;
            f64 Tick;
            f64 Lot;
            f64 CtVal;
            f64 Price;
            f64 ChgPct;
            f64 VolM;
            f64 Funding;
        };
        // First 8 = initial Watchlist (first 5 starred as Favorites); 48 total pre-seeded into OKX Catalog
        constexpr Preset c_catalogPresets[] = {
            // --- Initial 8 Active Watchlist Instruments ---
            { S("BTC-USDT-SWAP"),   S("BTC"),   InstType::Swap, 0.1,        0.001,    0.01,       96840.0,     +2.34, 6840.0, +0.00012 },
            { S("ETH-USDT-SWAP"),   S("ETH"),   InstType::Swap, 0.01,       0.01,     0.1,         3642.5,     +3.18, 3920.0, +0.00015 },
            { S("SOL-USDT-SWAP"),   S("SOL"),   InstType::Swap, 0.01,       0.1,      1.0,          218.4,     -1.26, 1840.0, -0.00004 },
            { S("BTC-USDT"),        S("BTC"),   InstType::Spot, 0.1,        0.0001,   1.0,        96815.0,     +2.31, 2410.0,  0.0     },
            { S("ETH-USDT"),        S("ETH"),   InstType::Spot, 0.01,       0.001,    1.0,         3640.2,     +3.12, 1620.0,  0.0     },
            { S("SOL-USDT"),        S("SOL"),   InstType::Spot, 0.01,       0.01,     1.0,          218.2,     -1.29,  890.0,  0.0     },
            { S("OKB-USDT"),        S("OKB"),   InstType::Spot, 0.01,       0.01,     1.0,           54.8,     +0.94,  125.0,  0.0     },
            { S("DOGE-USDT"),       S("DOGE"),  InstType::Spot, 0.00001,    1.0,      1.0,         0.3845,     +4.62,  960.0,  0.0     },
            // --- Extended Major OKX USDT SWAP & SPOT Catalog ---
            { S("DOGE-USDT-SWAP"),  S("DOGE"),  InstType::Swap, 0.00001,    10.0,     1000.0,      0.3848,     +4.68, 2180.0, +0.00018 },
            { S("XRP-USDT-SWAP"),   S("XRP"),   InstType::Swap, 0.0001,     1.0,      100.0,       2.4180,     +5.42, 2640.0, +0.00014 },
            { S("XRP-USDT"),        S("XRP"),   InstType::Spot, 0.0001,     0.1,      1.0,         2.4165,     +5.38, 1120.0,  0.0     },
            { S("BNB-USDT-SWAP"),   S("BNB"),   InstType::Swap, 0.1,        0.01,     0.01,         694.2,     +1.45,  540.0, +0.00008 },
            { S("BNB-USDT"),        S("BNB"),   InstType::Spot, 0.1,        0.001,    1.0,          693.8,     +1.42,  260.0,  0.0     },
            { S("SUI-USDT-SWAP"),   S("SUI"),   InstType::Swap, 0.0001,     1.0,      1.0,         4.2650,     +6.84, 1290.0, +0.00022 },
            { S("SUI-USDT"),        S("SUI"),   InstType::Spot, 0.0001,     0.1,      1.0,         4.2620,     +6.79,  580.0,  0.0     },
            { S("PEPE-USDT-SWAP"),  S("PEPE"),  InstType::Swap, 0.00000001, 100000.0, 10000000.0,  0.00001845, +8.92, 1460.0, +0.00026 },
            { S("PEPE-USDT"),       S("PEPE"),  InstType::Spot, 0.00000001, 10000.0,  1.0,         0.00001842, +8.85,  740.0,  0.0     },
            { S("LINK-USDT-SWAP"),  S("LINK"),  InstType::Swap, 0.001,      0.1,      1.0,         23.840,     +3.65,  690.0, +0.00011 },
            { S("LINK-USDT"),       S("LINK"),  InstType::Spot, 0.001,      0.01,     1.0,         23.825,     +3.61,  310.0,  0.0     },
            { S("AVAX-USDT-SWAP"),  S("AVAX"),  InstType::Swap, 0.01,       0.1,      1.0,          42.65,     -0.84,  520.0, +0.00006 },
            { S("AVAX-USDT"),       S("AVAX"),  InstType::Spot, 0.01,       0.01,     1.0,          42.62,     -0.86,  240.0,  0.0     },
            { S("ADA-USDT-SWAP"),   S("ADA"),   InstType::Swap, 0.0001,     10.0,     100.0,       1.0840,     +2.14,  610.0, +0.00010 },
            { S("ADA-USDT"),        S("ADA"),   InstType::Spot, 0.0001,     1.0,      1.0,         1.0832,     +2.11,  290.0,  0.0     },
            { S("TON-USDT-SWAP"),   S("TON"),   InstType::Swap, 0.001,      0.1,      1.0,          5.642,     -1.12,  340.0, +0.00005 },
            { S("TON-USDT"),        S("TON"),   InstType::Spot, 0.001,      0.01,     1.0,          5.638,     -1.15,  180.0,  0.0     },
            { S("ARB-USDT-SWAP"),   S("ARB"),   InstType::Swap, 0.0001,     1.0,      10.0,        0.9420,     +1.88,  410.0, +0.00009 },
            { S("ARB-USDT"),        S("ARB"),   InstType::Spot, 0.0001,     0.1,      1.0,         0.9415,     +1.85,  195.0,  0.0     },
            { S("OP-USDT-SWAP"),    S("OP"),    InstType::Swap, 0.0001,     0.1,      1.0,         2.1240,     +2.46,  380.0, +0.00010 },
            { S("OP-USDT"),         S("OP"),    InstType::Spot, 0.0001,     0.1,      1.0,         2.1225,     +2.42,  165.0,  0.0     },
            { S("APT-USDT-SWAP"),   S("APT"),   InstType::Swap, 0.001,      0.1,      1.0,         11.480,     -0.62,  320.0, +0.00004 },
            { S("APT-USDT"),        S("APT"),   InstType::Spot, 0.001,      0.01,     1.0,         11.472,     -0.65,  145.0,  0.0     },
            { S("NEAR-USDT-SWAP"),  S("NEAR"),  InstType::Swap, 0.001,      0.1,      10.0,         6.285,     +3.04,  395.0, +0.00012 },
            { S("NEAR-USDT"),       S("NEAR"),  InstType::Spot, 0.001,      0.1,      1.0,          6.280,     +3.01,  175.0,  0.0     },
            { S("LTC-USDT-SWAP"),   S("LTC"),   InstType::Swap, 0.01,       0.01,     1.0,         118.40,     +1.76,  460.0, +0.00008 },
            { S("LTC-USDT"),        S("LTC"),   InstType::Spot, 0.01,       0.001,    1.0,         118.35,     +1.74,  210.0,  0.0     },
            { S("BCH-USDT-SWAP"),   S("BCH"),   InstType::Swap, 0.1,        0.01,     0.1,          512.6,     +0.92,  290.0, +0.00007 },
            { S("BCH-USDT"),        S("BCH"),   InstType::Spot, 0.1,        0.001,    1.0,          512.3,     +0.89,  135.0,  0.0     },
            { S("UNI-USDT-SWAP"),   S("UNI"),   InstType::Swap, 0.001,      0.1,      1.0,         14.260,     +4.15,  350.0, +0.00013 },
            { S("UNI-USDT"),        S("UNI"),   InstType::Spot, 0.001,      0.01,     1.0,         14.250,     +4.11,  160.0,  0.0     },
            { S("AAVE-USDT-SWAP"),  S("AAVE"),  InstType::Swap, 0.01,       0.01,     0.1,         342.80,     +5.64,  480.0, +0.00016 },
            { S("AAVE-USDT"),       S("AAVE"),  InstType::Spot, 0.01,       0.001,    1.0,         342.50,     +5.59,  220.0,  0.0     },
            { S("TRUMP-USDT-SWAP"), S("TRUMP"), InstType::Swap, 0.001,      0.1,      1.0,         28.450,     +7.32,  920.0, +0.00024 },
            { S("TRUMP-USDT"),      S("TRUMP"), InstType::Spot, 0.001,      0.01,     1.0,         28.420,     +7.26,  490.0,  0.0     },
            { S("HYPE-USDT-SWAP"),  S("HYPE"),  InstType::Swap, 0.001,      0.1,      1.0,         26.180,     +6.18,  780.0, +0.00019 },
            { S("WIF-USDT-SWAP"),   S("WIF"),   InstType::Swap, 0.0001,     1.0,      1.0,         2.3450,     -2.42,  640.0, -0.00006 },
            { S("WIF-USDT"),        S("WIF"),   InstType::Spot, 0.0001,     0.1,      1.0,         2.3430,     -2.45,  280.0,  0.0     },
            { S("ONDO-USDT-SWAP"),  S("ONDO"),  InstType::Swap, 0.0001,     1.0,      10.0,        1.6420,     +3.88,  310.0, +0.00011 },
            { S("ONDO-USDT"),       S("ONDO"),  InstType::Spot, 0.0001,     0.1,      1.0,         1.6405,     +3.84,  150.0,  0.0     },
        };

        constexpr u32 totalCatalogPresets = (u32)(sizeof(c_catalogPresets) / sizeof(c_catalogPresets[0]));
        eng->CatalogCount = totalCatalogPresets < MaxCatalogItems ? totalCatalogPresets : MaxCatalogItems;
        for (u32 c = 0; c < eng->CatalogCount; c++)
        {
            CatalogInstrument& cat = eng->Catalog[c];
            SStr_Copy(cat.InstId, c_catalogPresets[c].Id);
            SStr_Copy(cat.BaseCcy, c_catalogPresets[c].Base);
            SStr_Copy(cat.QuoteCcy, S("USDT"));
            cat.Type = c_catalogPresets[c].Type;
            cat.TickSize = c_catalogPresets[c].Tick;
            cat.LotSize = c_catalogPresets[c].Lot;
            cat.ContractVal = c_catalogPresets[c].CtVal;
            cat.LastPrice = c_catalogPresets[c].Price;
            cat.Change24hPct = c_catalogPresets[c].ChgPct;
            cat.VolUsd24h = c_catalogPresets[c].VolM * 1000000.0;
        }

        constexpr u32 initialWatchCount = 8;
        eng->InstrumentCount = initialWatchCount;
        eng->SelectedInstrument = 0;
        eng->SelectedBarIndex = 2; // 15m default

        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            InstrumentSpec& s = eng->Instruments[i];
            SStr_Copy(s.InstId, c_catalogPresets[i].Id);
            SStr_Copy(s.BaseCcy, c_catalogPresets[i].Base);
            SStr_Copy(s.QuoteCcy, S("USDT"));
            s.Type = c_catalogPresets[i].Type;
            s.TickSize = c_catalogPresets[i].Tick;
            s.LotSize = c_catalogPresets[i].Lot;
            s.ContractVal = c_catalogPresets[i].CtVal;
            s.LastPrice = c_catalogPresets[i].Price;
            s.Change24hPct = c_catalogPresets[i].ChgPct;
            s.VolUsd24h = c_catalogPresets[i].VolM * 1000000.0;
            s.InWatchlist = true;
            s.IsFavorite = (i < 5);
            PopulateSeedTelemetry(s, c_catalogPresets[i].Funding);
            SeedCandlesForInstrument(eng, i, s.LastPrice);
        }

        // Initialize Mirror & Sandbox Ledgers
        PaperLedger& mirror = eng->Ledgers[(u8)LedgerKind::Mirror];
        memset(&mirror, 0, sizeof(PaperLedger));
        mirror.Kind = LedgerKind::Mirror;
        SStr_Copy(mirror.Name, LedgerDisplayName(LedgerKind::Mirror, eng->Language));
        mirror.InitialEquityUsdt = 25000.0;
        mirror.CashUsdt = 25000.0;
        mirror.NextOrderId = 1001;
        mirror.NextPositionId = 1;
        mirror.TableRevision = 1;
        for (u32 k = 0; k < 24; k++) PushEquityPoint(&mirror, 25000.0, 25000.0);
        RefreshLedgerValuation(eng, &mirror);

        PaperLedger& sandbox = eng->Ledgers[(u8)LedgerKind::Sandbox];
        memset(&sandbox, 0, sizeof(PaperLedger));
        sandbox.Kind = LedgerKind::Sandbox;
        SStr_Copy(sandbox.Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));
        sandbox.InitialEquityUsdt = 100000.0;
        sandbox.CashUsdt = 100000.0;
        sandbox.NextOrderId = 5001;
        sandbox.NextPositionId = 1;
        sandbox.TableRevision = 1;
        for (u32 k = 0; k < 24; k++) PushEquityPoint(&sandbox, 100000.0, 100000.0);
        RefreshLedgerValuation(eng, &sandbox);

        eng->ActiveLedger = LedgerKind::Mirror;

        // Default AI Config (OpenAI / Gemini Dual Protocol + Env Auto-Probe)
        eng->AiCfg.Protocol = AiProtocol::OpenAiCompatible;
        SStr_Copy(eng->AiCfg.BaseUrl, S("https://api.openai.com/v1"));
        SStr_Copy(eng->AiCfg.ModelName, S("gpt-4o-mini"));
        eng->AiCfg.ApiKey[0] = u'\0';

        auto copyEnvVar = [](const char* name, SChar* dest, u32 cap) -> bool
        {
#if defined(_WIN32)
            char* val = nullptr;
            size_t len = 0;
            if (_dupenv_s(&val, &len, name) == 0 && val && val[0])
            {
                SStr_FromUtf8(val, (u32)strlen(val), dest, cap);
                free(val);
                return true;
            }
            if (val) free(val);
            return false;
#else
            if (const char* v = getenv(name); v && v[0])
            {
                SStr_FromUtf8(v, (u32)strlen(v), dest, cap);
                return true;
            }
            return false;
#endif
        };

        if (copyEnvVar("GEMINI_API_KEY", eng->AiCfg.ApiKey, 192))
        {
            eng->AiCfg.Protocol = AiProtocol::GeminiNative;
            SStr_Copy(eng->AiCfg.BaseUrl, S("https://generativelanguage.googleapis.com/v1beta"));
            SStr_Copy(eng->AiCfg.ModelName, S("gemini-2.5-flash"));
        }
        else if (copyEnvVar("OPENAI_API_KEY", eng->AiCfg.ApiKey, 192))
        {
            eng->AiCfg.Protocol = AiProtocol::OpenAiCompatible;
            copyEnvVar("OPENAI_BASE_URL", eng->AiCfg.BaseUrl, 192);
        }

        LoadEngineState(eng);
        SyncLocalizedEngineNames(eng);

        SStr_Copy(eng->AiState.LastSourceLabel,
            PickLang(eng, S("待命 // 本地量化 + LLM"), S("STANDBY // QUANT + LLM")));
        SStr_Copy(eng->AiState.MarketRegime,
            PickLang(eng, S("趋势与盘口深度就绪"), S("TREND + DEPTH READY")));
        SStr_Copy(eng->AiState.Summary,
            PickLang(eng,
                S("AI 战术副驾已就绪。同步 OKX 只读实盘资产或点击 [战术分析]，即可生成含入场位、仓位、止盈止损与一键模拟执行的终末地矿物策略卡。"),
                S("AI Tactical Copilot ready. Sync your OKX read-only portfolio or click [ANALYZE] to generate Endfield mineral strategy cards with entry, size, TP/SL, and 1-click simulated execution.")));
    }

    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType,
        f64 limitPrice, f64 quantity, f64 leverage, f64 tpPrice, f64 slPrice,
        bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec)
    {
        if (instIdx >= eng->InstrumentCount || quantity <= 0.0)
        {
            PushToast(eng, 4,
                PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                PickLang(eng, S("委托数量必须大于 0。"), S("Quantity must be greater than zero.")));
            return false;
        }
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 refPx = (ordType == OrderType::Limit && limitPrice > 0.0) ? limitPrice : spec.LastPrice;
        if (refPx <= 0.0)
        {
            PushToast(eng, 4,
                PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                PickLang(eng, S("参考价格不可用。"), S("Reference price unavailable.")));
            return false;
        }

        const f64 lev = (spec.Type == InstType::Spot) ? 1.0 : Max64(1.0, leverage);
        const f64 notional = refPx * quantity;
        const f64 estMargin = notional / lev;
        const f64 feeRate = LookupFeeRate(eng, spec.Type, ordType == OrderType::Limit);
        const f64 estFee = notional * feeRate;

        const PaperLedger& ledger = ActiveLedger(eng);
        if (!reduceOnly)
        {
            if (spec.Type == InstType::Spot && side == OrderSide::Sell)
            {
                f64 held = 0.0;
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    if (ledger.Positions[i].Type == InstType::Spot
                        && SStr_Compare(ledger.Positions[i].InstId, spec.InstId) == 0)
                        held += ledger.Positions[i].Quantity;
                }
                if (held + 1e-7 < quantity)
                {
                    PushToast(eng, 4,
                        PickLang(eng, S("现货持仓不足"), S("INSUFFICIENT SPOT ASSET")),
                        PickLang(eng, S("当前模拟账本可用现货数量低于卖出委托量。"), S("Simulated spot holdings are lower than sell size.")));
                    return false;
                }
            }
            else if (ledger.CashUsdt + 1e-4 < (estMargin + estFee))
            {
                PushToast(eng, 4,
                    PickLang(eng, S("模拟保证金不足"), S("INSUFFICIENT SIM MARGIN")),
                    PickLang(eng, S("可用模拟 USDT 低于所需保证金与手续费之和。"), S("Available simulated USDT is below required margin + fee.")));
                return false;
            }
        }

        if (requireConfirm)
        {
            PendingConfirmOrder& c = eng->Confirm;
            c = {};
            c.Active = true;
            SStr_Copy(c.InstId, spec.InstId);
            c.Type = spec.Type;
            c.Side = side;
            c.OrdType = ordType;
            c.Source = source;
            c.Price = refPx;
            c.Quantity = quantity;
            c.Leverage = lev;
            c.TpPrice = tpPrice;
            c.SlPrice = slPrice;
            c.ReduceOnly = reduceOnly;
            c.EstNotional = notional;
            c.EstMargin = estMargin;
            c.EstFee = estFee;
            return true;
        }

        return ExecuteOrderNow(eng, instIdx, side, ordType, refPx, quantity, lev, tpPrice, slPrice, reduceOnly, source, nowSec);
    }

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType,
        f64 limitPrice, f64 quantity, f64 leverage, f64 tpPrice, f64 slPrice,
        bool reduceOnly, OrderSource source, u64 nowSec)
    {
        if (instIdx >= eng->InstrumentCount || quantity <= 0.0) return false;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];
        PaperLedger& ledger = ActiveLedger(eng);

        const f64 lev = (spec.Type == InstType::Spot) ? 1.0 : Max64(1.0, leverage);
        const f64 bestAsk = (book.AskCount > 0 && book.Asks[0].Price > 0.0) ? book.Asks[0].Price : spec.LastPrice;
        const f64 bestBid = (book.BidCount > 0 && book.Bids[0].Price > 0.0) ? book.Bids[0].Price : spec.LastPrice;

        const bool marketableLimit = (ordType == OrderType::Limit)
            && ((side == OrderSide::Buy && limitPrice >= bestAsk)
                || (side == OrderSide::Sell && limitPrice <= bestBid));

        PaperOrder ord = {};
        ord.OrderId = ledger.NextOrderId++;
        SStr_Copy(ord.InstId, spec.InstId);
        ord.Type = spec.Type;
        ord.Side = side;
        ord.OrdType = ordType;
        ord.Source = source;
        ord.Price = limitPrice > 0.0 ? limitPrice : spec.LastPrice;
        ord.Quantity = quantity;
        ord.Leverage = lev;
        ord.TpPrice = tpPrice;
        ord.SlPrice = slPrice;
        ord.ReduceOnly = reduceOnly;
        ord.CreatedSec = nowSec;

        if (ordType == OrderType::Market || marketableLimit)
        {
            const f64 fillPx = ComputeBookWalkFillPrice(eng, instIdx, side, quantity);
            const f64 feeRate = LookupFeeRate(eng, spec.Type, false);
            ord.FilledPrice = fillPx;
            ord.FeeUsdt = fillPx * quantity * feeRate;
            ord.Status = OrderStatus::Filled;

            ApplyFillToPositions(eng, &ledger, &ord);
            RecordFill(&ledger, ord);
            PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
            SaveEngineState(eng);

            SChar msg[160];
            SChar pxBuf[32], qtyBuf[32];
            FormatPrice(pxBuf, 32, fillPx, spec.TickSize);
            FormatQty(qtyBuf, 32, quantity);
            if (eng->Language == UiLang::EnUS)
            {
                SStr_Format(msg, S("[SIM FILLED] %s %s %s @ %s USDT"),
                    side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, spec.InstId, pxBuf);
            }
            else
            {
                SStr_Format(msg, S("[模拟成交] %s %s %s @ %s USDT"),
                    side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf, spec.InstId, pxBuf);
            }
            PushToast(eng, 2, PickLang(eng, S("模拟撮合成交"), S("SIMULATED EXECUTION")), msg);
            return true;
        }

        // Queue resting limit order and lock its margin/cash out of free CashUsdt
        if (ledger.OpenOrderCount >= MaxOrders)
        {
            PushToast(eng, 4,
                PickLang(eng, S("挂单队列已满"), S("ORDER QUEUE FULL")),
                PickLang(eng, S("请先撤销部分历史模拟挂单。"), S("Cancel old open simulated orders first.")));
            return false;
        }
        const f64 lockAmt = OrderLockedCash(ord);
        if (lockAmt > ledger.CashUsdt + 1e-4)
        {
            PushToast(eng, 4,
                PickLang(eng, S("可用资金不足"), S("INSUFFICIENT FREE CASH")),
                PickLang(eng, S("请先撤销占资挂单或下调限价委托数量。"), S("Cancel existing open orders or reduce limit size.")));
            return false;
        }
        ledger.CashUsdt -= lockAmt;
        ord.Status = OrderStatus::Open;
        ledger.OpenOrders[ledger.OpenOrderCount++] = ord;
        ledger.TableRevision++;
        RefreshLedgerValuation(eng, &ledger);
        PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        SaveEngineState(eng);

        SChar msg[160];
        SChar pxBuf[32], qtyBuf[32];
        FormatPrice(pxBuf, 32, ord.Price, spec.TickSize);
        FormatQty(qtyBuf, 32, quantity);
        if (eng->Language == UiLang::EnUS)
        {
            SStr_Format(msg, S("[SIM RESTING] LIMIT %s %s %s @ %s"),
                side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, spec.InstId, pxBuf);
        }
        else
        {
            SStr_Format(msg, S("[模拟挂单] 限价%s %s %s @ %s"),
                side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf, spec.InstId, pxBuf);
        }
        PushToast(eng, 1, PickLang(eng, S("限价委托已挂单"), S("LIMIT ORDER QUEUED")), msg);
        return true;
    }

    f64 SnapPriceToTick(f64 price, f64 tickSize)
    {
        if (price <= 0.0) return 0.0;
        if (tickSize <= 0.0) return price;
        const f64 snapped = round(price / tickSize) * tickSize;
        return snapped >= tickSize ? snapped : tickSize;
    }

    f64 SnapQtyToLot(f64 qty, f64 lotSize)
    {
        if (lotSize <= 0.0) return qty > 0.0 ? qty : 0.0;
        if (qty <= 0.0) return lotSize;
        const f64 snapped = round(qty / lotSize) * lotSize;
        return snapped >= lotSize ? snapped : lotSize;
    }

    bool AmendSimOrder(EngineState* eng, u64 orderId, f64 newLimitPrice, f64 newTpPrice, f64 newSlPrice, u64 nowSec)
    {
        if (!eng || newLimitPrice <= 0.0) return false;
        PaperLedger& ledger = ActiveLedger(eng);

        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            PaperOrder ord = ledger.OpenOrders[i];
            if (ord.OrderId != orderId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            const f64 tick = (instIdx >= 0 && eng->Instruments[instIdx].TickSize > 0.0)
                ? eng->Instruments[instIdx].TickSize
                : 0.01;
            const f64 snappedPx = SnapPriceToTick(newLimitPrice, tick);
            const f64 snappedTp = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
            const f64 snappedSl = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;

            const f64 oldLocked = OrderLockedCash(ord);
            PaperOrder updated = ord;
            updated.Price = snappedPx;
            updated.TpPrice = snappedTp;
            updated.SlPrice = snappedSl;
            const f64 newLocked = OrderLockedCash(updated);

            const f64 availAfterUnlock = ledger.CashUsdt + oldLocked;
            if (newLocked > availAfterUnlock + 1e-4)
            {
                PushToast(eng, 4,
                    PickLang(eng, S("改单保证金不足"), S("AMEND MARGIN INSUFFICIENT")),
                    PickLang(eng, S("可用模拟 USDT 不足以覆盖修改后的委托价格。"), S("Available simulated USDT is insufficient for amended limit price.")));
                return false;
            }

            // Check whether amended limit price crosses LastPrice / best contra book quote -> immediate fill
            bool crossesMarket = false;
            if (instIdx >= 0)
            {
                const InstrumentSpec& spec = eng->Instruments[instIdx];
                const OrderBookSnapshot& book = eng->Books[instIdx];
                const f64 bestAsk = (book.AskCount > 0 && book.Asks[0].Price > 0.0) ? book.Asks[0].Price : spec.LastPrice;
                const f64 bestBid = (book.BidCount > 0 && book.Bids[0].Price > 0.0) ? book.Bids[0].Price : spec.LastPrice;
                if (updated.Side == OrderSide::Buy)
                    crossesMarket = (spec.LastPrice > 0.0 && snappedPx >= spec.LastPrice) || (bestAsk > 0.0 && snappedPx >= bestAsk);
                else
                    crossesMarket = (spec.LastPrice > 0.0 && snappedPx <= spec.LastPrice) || (bestBid > 0.0 && snappedPx <= bestBid);

                if (crossesMarket)
                {
                    const f64 fillPx = ComputeBookWalkFillPrice(eng, (u32)instIdx, updated.Side, updated.Quantity);
                    const f64 feeRate = LookupFeeRate(eng, updated.Type, false);
                    const f64 feeUsdt = fillPx * updated.Quantity * feeRate;
                    const f64 lev = updated.Type == InstType::Spot ? 1.0 : Max64(1.0, updated.Leverage);
                    const f64 reqCash = updated.ReduceOnly
                        ? 0.0
                        : ((updated.Type == InstType::Spot && updated.Side == OrderSide::Sell)
                            ? 0.0
                            : ((fillPx * updated.Quantity) / lev + feeUsdt));

                    if (reqCash <= availAfterUnlock + 1e-4)
                    {
                        ledger.CashUsdt = availAfterUnlock;
                        for (u32 k = i + 1; k < ledger.OpenOrderCount; k++)
                            ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
                        ledger.OpenOrderCount--;

                        updated.FilledPrice = fillPx;
                        updated.FeeUsdt = feeUsdt;
                        updated.Status = OrderStatus::Filled;
                        updated.CreatedSec = nowSec;
                        ApplyFillToPositions(eng, &ledger, &updated);
                        RecordFill(&ledger, updated);
                        PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
                        SaveEngineState(eng);

                        SChar msg[160], pxBuf[32], qtyBuf[32];
                        FormatPrice(pxBuf, 32, fillPx, tick);
                        FormatQty(qtyBuf, 32, updated.Quantity);
                        if (eng->Language == UiLang::EnUS)
                        {
                            SStr_Format(msg, S("[AMEND FILLED] #%llu %s %s %s @ %s USDT"),
                                (unsigned long long)updated.OrderId,
                                updated.Side == OrderSide::Buy ? S("BUY") : S("SELL"),
                                qtyBuf, updated.InstId, pxBuf);
                        }
                        else
                        {
                            SStr_Format(msg, S("[改单即时成交] #%llu %s %s %s @ %s USDT"),
                                (unsigned long long)updated.OrderId,
                                updated.Side == OrderSide::Buy ? S("买入") : S("卖出"),
                                qtyBuf, updated.InstId, pxBuf);
                        }
                        PushToast(eng, 2, PickLang(eng, S("改单撮合成交"), S("AMENDED ORDER FILLED")), msg);
                        return true;
                    }
                }
            }

            // Update resting limit order in-place, strictly conserving CashUsdt + lockedOpenOrders
            ledger.CashUsdt = availAfterUnlock - newLocked;
            ledger.OpenOrders[i] = updated;
            ledger.TableRevision++;
            RefreshLedgerValuation(eng, &ledger);
            PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
            SaveEngineState(eng);

            SChar msg[160], pxBuf[32];
            FormatPrice(pxBuf, 32, updated.Price, tick);
            if (eng->Language == UiLang::EnUS)
            {
                SStr_Format(msg, S("#%llu %s -> %s USDT"),
                    (unsigned long long)updated.OrderId, updated.InstId, pxBuf);
            }
            else
            {
                SStr_Format(msg, S("#%llu %s 新限价 -> %s USDT"),
                    (unsigned long long)updated.OrderId, updated.InstId, pxBuf);
            }
            PushToast(eng, 1, PickLang(eng, S("限价挂单已修改"), S("LIMIT ORDER AMENDED")), msg);
            return true;
        }
        return false;
    }

    bool UpdatePositionTpSl(EngineState* eng, u64 posId, f64 newTpPrice, f64 newSlPrice)
    {
        if (!eng) return false;
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            PaperPosition& p = ledger.Positions[i];
            if (p.Id != posId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            const f64 tick = (instIdx >= 0 && eng->Instruments[instIdx].TickSize > 0.0)
                ? eng->Instruments[instIdx].TickSize
                : 0.01;
            p.TpPrice = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
            p.SlPrice = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;
            ledger.TableRevision++;
            SaveEngineState(eng);

            SChar tpBuf[32], slBuf[32], msg[160];
            if (p.TpPrice > 0.0) FormatPrice(tpBuf, 32, p.TpPrice, tick);
            else SStr_Copy(tpBuf, S("--"));
            if (p.SlPrice > 0.0) FormatPrice(slBuf, 32, p.SlPrice, tick);
            else SStr_Copy(slBuf, S("--"));

            if (eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("%s  TP: %s  |  SL: %s"), p.InstId, tpBuf, slBuf);
            else
                SStr_Format(msg, S("%s  止盈: %s  |  止损: %s"), p.InstId, tpBuf, slBuf);
            PushToast(eng, 2, PickLang(eng, S("持仓止盈止损已更新"), S("POSITION TP/SL UPDATED")), msg);
            return true;
        }
        return false;
    }

    bool CancelSimOrder(EngineState* eng, u64 orderId)
    {
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            if (ledger.OpenOrders[i].OrderId == orderId)
            {
                ledger.CashUsdt += OrderLockedCash(ledger.OpenOrders[i]);
                for (u32 k = i + 1; k < ledger.OpenOrderCount; k++)
                    ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
                ledger.OpenOrderCount--;
                ledger.TableRevision++;
                RefreshLedgerValuation(eng, &ledger);
                SaveEngineState(eng);
                PushToast(eng, 1,
                    PickLang(eng, S("委托已撤销"), S("ORDER CANCELLED")),
                    PickLang(eng, S("模拟限价挂单已移除并释放占用资金。"), S("Resting simulated limit order removed.")));
                return true;
            }
        }
        return false;
    }

    bool CloseSimPositionMarket(EngineState* eng, u64 posId, u64 nowSec)
    {
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            const PaperPosition& p = ledger.Positions[i];
            if (p.Id == posId)
            {
                const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
                if (instIdx < 0) return false;
                const OrderSide closeSide = (p.Type == InstType::Spot || p.Side == PosSide::Long)
                    ? OrderSide::Sell
                    : OrderSide::Buy;
                return ExecuteOrderNow(eng, (u32)instIdx, closeSide, OrderType::Market,
                    p.MarkPrice, p.Quantity, p.Leverage, 0.0, 0.0, true, OrderSource::Manual, nowSec);
            }
        }
        return false;
    }

    void StepMarketAndMatching(EngineState* eng, u64 nowSec)
    {
        bool changed = false;

        for (u32 lIdx = 0; lIdx < (u32)LedgerKind::Count; lIdx++)
        {
            PaperLedger& ledger = eng->Ledgers[lIdx];

            // 1. Check resting open limit orders
            for (i32 i = (i32)ledger.OpenOrderCount - 1; i >= 0; i--)
            {
                PaperOrder ord = ledger.OpenOrders[i];
                const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
                if (instIdx < 0) continue;

                const InstrumentSpec& spec = eng->Instruments[instIdx];
                const OrderBookSnapshot& book = eng->Books[instIdx];
                const f64 ask = (book.AskCount > 0 && book.Asks[0].Price > 0.0) ? book.Asks[0].Price : spec.LastPrice;
                const f64 bid = (book.BidCount > 0 && book.Bids[0].Price > 0.0) ? book.Bids[0].Price : spec.LastPrice;

                const bool hit = (ord.Side == OrderSide::Buy && ask > 0.0 && ask <= ord.Price)
                    || (ord.Side == OrderSide::Sell && bid > 0.0 && bid >= ord.Price);
                if (!hit) continue;

                // Remove from open orders and unlock reserved cash before applying fill
                ledger.CashUsdt += OrderLockedCash(ord);
                for (u32 k = (u32)i + 1; k < ledger.OpenOrderCount; k++)
                    ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
                ledger.OpenOrderCount--;

                ord.FilledPrice = ord.Price;
                ord.FeeUsdt = ord.Price * ord.Quantity * LookupFeeRate(eng, ord.Type, true);
                ord.Status = OrderStatus::Filled;
                ord.CreatedSec = nowSec;
                ApplyFillToPositions(eng, &ledger, &ord);
                RecordFill(&ledger, ord);
                changed = true;

                if (lIdx == (u32)eng->ActiveLedger)
                    PushToast(eng, 2, PickLang(eng, S("限价挂单已成交"), S("LIMIT ORDER FILLED")), ord.InstId);
            }

            // 2. Check TP / SL triggers on open positions
            for (i32 i = (i32)ledger.PositionCount - 1; i >= 0; i--)
            {
                const PaperPosition p = ledger.Positions[i];
                const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
                if (instIdx < 0) continue;
                const f64 px = eng->Instruments[instIdx].LastPrice;
                if (px <= 0.0) continue;

                bool tpHit = false;
                bool slHit = false;
                if (p.Type == InstType::Spot || p.Side == PosSide::Long)
                {
                    if (p.TpPrice > 0.0 && px >= p.TpPrice) tpHit = true;
                    if (p.SlPrice > 0.0 && px <= p.SlPrice) slHit = true;
                }
                else
                {
                    if (p.TpPrice > 0.0 && px <= p.TpPrice) tpHit = true;
                    if (p.SlPrice > 0.0 && px >= p.SlPrice) slHit = true;
                }

                if (tpHit || slHit)
                {
                    PaperOrder closeOrd = {};
                    closeOrd.OrderId = ledger.NextOrderId++;
                    SStr_Copy(closeOrd.InstId, p.InstId);
                    closeOrd.Type = p.Type;
                    closeOrd.Side = (p.Type == InstType::Spot || p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                    closeOrd.OrdType = OrderType::Market;
                    closeOrd.Source = OrderSource::TpSl;
                    closeOrd.Price = px;
                    closeOrd.FilledPrice = px;
                    closeOrd.Quantity = p.Quantity;
                    closeOrd.Leverage = p.Leverage;
                    closeOrd.ReduceOnly = true;
                    closeOrd.FeeUsdt = px * p.Quantity * LookupFeeRate(eng, p.Type, false);
                    closeOrd.Status = OrderStatus::Filled;
                    closeOrd.CreatedSec = nowSec;

                    ApplyFillToPositions(eng, &ledger, &closeOrd);
                    RecordFill(&ledger, closeOrd);
                    changed = true;

                    if (lIdx == (u32)eng->ActiveLedger)
                    {
                        PushToast(eng, tpHit ? 2 : 3,
                            tpHit ? PickLang(eng, S("止盈已触发"), S("TAKE-PROFIT TRIGGERED"))
                                  : PickLang(eng, S("止损已触发"), S("STOP-LOSS TRIGGERED")),
                            p.InstId);
                    }
                }
            }

            RefreshLedgerValuation(eng, &ledger);
            PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        }

        if (changed) SaveEngineState(eng);
    }

    void CloneRealAccountToMirror(EngineState* eng, u64 nowSec)
    {
        (void)nowSec;
        PaperLedger& mirror = eng->Ledgers[(u8)LedgerKind::Mirror];
        const OkxRealSnapshot& real = eng->RealOkx;

        mirror.OpenOrderCount = 0;
        mirror.PositionCount = 0;
        mirror.RealizedPnlUsdt = 0.0;
        mirror.TotalFeesUsdt = 0.0;
        mirror.WinningTrades = 0;
        mirror.ClosedTrades = 0;
        mirror.TableRevision++;

        f64 cashUsdt = 0.0;

        for (u32 i = 0; i < real.BalanceCount; i++)
        {
            const RealAssetItem& b = real.Balances[i];
            if (b.TotalBal <= 1e-8) continue;

            if (SStr_CompareIgnoreCaseAscii(b.Ccy, S("USDT")) == 0
                || SStr_CompareIgnoreCaseAscii(b.Ccy, S("USDC")) == 0
                || SStr_CompareIgnoreCaseAscii(b.Ccy, S("USDG")) == 0)
            {
                cashUsdt += b.TotalBal;
                continue;
            }

            // Map non-stablecoin spot holding into a simulated spot position
            SChar spotInst[32];
            SStr_Format(spotInst, S("%s-USDT"), b.Ccy);
            const f64 impliedPx = (b.UsdValue > 0.0 && b.TotalBal > 1e-8) ? (b.UsdValue / b.TotalBal) : 1.0;
            const i32 instIdx = EnsureInstrument(eng, spotInst, InstType::Spot, impliedPx);
            const f64 px = (instIdx >= 0 && eng->Instruments[instIdx].LastPrice > 0.0)
                ? eng->Instruments[instIdx].LastPrice
                : impliedPx;

            if (px * b.TotalBal < 0.50 || mirror.PositionCount >= MaxPositions) continue;

            PaperPosition& p = mirror.Positions[mirror.PositionCount++];
            p = {};
            p.Id = mirror.NextPositionId++;
            SStr_Copy(p.InstId, spotInst);
            p.Type = InstType::Spot;
            p.Side = PosSide::Long;
            p.Quantity = b.TotalBal;
            p.RealBaseQty = b.TotalBal;
            p.AvgEntry = px;
            p.MarkPrice = px;
            p.Leverage = 1.0;
        }

        // Import real SWAP / margin positions
        for (u32 i = 0; i < real.PositionCount && mirror.PositionCount < MaxPositions; i++)
        {
            const RealPositionItem& rp = real.Positions[i];
            if (rp.Quantity <= 1e-8) continue;

            EnsureInstrument(eng, rp.InstId, rp.Type, rp.MarkPrice > 0.0 ? rp.MarkPrice : rp.AvgEntry);

            PaperPosition& p = mirror.Positions[mirror.PositionCount++];
            p = {};
            p.Id = mirror.NextPositionId++;
            SStr_Copy(p.InstId, rp.InstId);
            p.Type = rp.Type;
            p.Side = rp.Side;
            p.Quantity = rp.Quantity;
            p.RealBaseQty = rp.Quantity;
            p.AvgEntry = rp.AvgEntry > 0.0 ? rp.AvgEntry : rp.MarkPrice;
            p.MarkPrice = rp.MarkPrice > 0.0 ? rp.MarkPrice : rp.AvgEntry;
            p.Leverage = Max64(1.0, rp.Leverage);
            p.MarginUsed = rp.MarginUsed;
        }

        // If the real account has 0 free USDT (e.g. funds in Earn or empty account), ensure usable cash or mirror exact valuation
        if (cashUsdt <= 0.01 && real.TotalValuationUsdt > 0.0 && mirror.PositionCount == 0)
            cashUsdt = real.TotalValuationUsdt;
        else if (cashUsdt <= 0.01 && !real.Synced)
            cashUsdt = 25000.0;

        mirror.CashUsdt = cashUsdt;
        RefreshLedgerValuation(eng, &mirror);
        mirror.InitialEquityUsdt = Max64(1.0, mirror.TotalEquityUsdt);
        mirror.CurveCount = 0;
        for (u32 k = 0; k < 24; k++)
            PushEquityPoint(&mirror, mirror.TotalEquityUsdt, mirror.InitialEquityUsdt);

        SyncLocalizedEngineNames(eng);
        SaveEngineState(eng);
        PushToast(eng, 2,
            PickLang(eng, S("实盘镜像已同步"), S("MIRROR LEDGER SYNCED")),
            PickLang(eng, S("已将 OKX 只读现货与合约持仓克隆至本地镜像账本。"), S("Cloned read-only OKX holdings & positions into local mirror ledger.")));
    }

    void ResetSandboxLedger(EngineState* eng, f64 initialUsdt, u64 nowSec)
    {
        (void)nowSec;
        PaperLedger& sb = eng->Ledgers[(u8)LedgerKind::Sandbox];
        const u64 nextOrd = sb.NextOrderId > 5001 ? sb.NextOrderId : 5001;
        memset(&sb, 0, sizeof(PaperLedger));
        sb.Kind = LedgerKind::Sandbox;
        SStr_Copy(sb.Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));
        sb.InitialEquityUsdt = Max64(100.0, initialUsdt);
        sb.CashUsdt = sb.InitialEquityUsdt;
        sb.NextOrderId = nextOrd;
        sb.NextPositionId = 1;
        sb.TableRevision = 1;
        for (u32 k = 0; k < 24; k++)
            PushEquityPoint(&sb, sb.InitialEquityUsdt, sb.InitialEquityUsdt);
        RefreshLedgerValuation(eng, &sb);
        SaveEngineState(eng);
        PushToast(eng, 1,
            PickLang(eng, S("沙盒账本已重置"), S("SANDBOX RESET")),
            PickLang(eng, S("独立虚拟沙盒账本已恢复为初始 USDT 资金。"), S("Standalone virtual ledger reset to initial USDT capital.")));
    }

    void SaveEngineState(const EngineState* eng)
    {
        if (!eng->PersistFilePath[0] || UI::IsAutomated()) return;

        SArenaTemp scratch = SArena_BeginScratch();
        SArena* a = scratch.Arena;

        Json::Value root = Json::MakeObject(a, 10);
        Json::ObjectSet(a, &root, S("activeLedger"), Json::MakeNumber((f64)(u8)eng->ActiveLedger));
        Json::ObjectSet(a, &root, S("selectedInstrument"), Json::MakeNumber((f64)eng->SelectedInstrument));
        Json::ObjectSet(a, &root, S("lang"), Json::MakeNumber((f64)(u8)eng->Language));

        // Watchlist & custom symbols persistence
        Json::Value watchArr = Json::MakeArray(a, eng->InstrumentCount);
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            const InstrumentSpec& s = eng->Instruments[i];
            Json::Value jw = Json::MakeObject(a, 8);
            Json::ObjectSet(a, &jw, S("instId"), Json::MakeString(a, s.InstId));
            Json::ObjectSet(a, &jw, S("type"), Json::MakeNumber((f64)(u8)s.Type));
            Json::ObjectSet(a, &jw, S("tickSize"), Json::MakeNumber(s.TickSize));
            Json::ObjectSet(a, &jw, S("lotSize"), Json::MakeNumber(s.LotSize));
            Json::ObjectSet(a, &jw, S("ctVal"), Json::MakeNumber(s.ContractVal));
            Json::ObjectSet(a, &jw, S("lastPrice"), Json::MakeNumber(s.LastPrice));
            Json::ObjectSet(a, &jw, S("fav"), Json::MakeBool(s.IsFavorite));
            Json::ObjectSet(a, &jw, S("inWatch"), Json::MakeBool(s.InWatchlist));
            Json::ArrayPush(a, &watchArr, jw);
        }
        Json::ObjectSet(a, &root, S("watchlist"), watchArr);

        // AI config (BaseUrl, Protocol, ModelName; ApiKey kept only if user typed it)
        Json::Value ai = Json::MakeObject(a, 4);
        Json::ObjectSet(a, &ai, S("protocol"), Json::MakeNumber((f64)(u8)eng->AiCfg.Protocol));
        Json::ObjectSet(a, &ai, S("baseUrl"), Json::MakeString(a, eng->AiCfg.BaseUrl));
        Json::ObjectSet(a, &ai, S("model"), Json::MakeString(a, eng->AiCfg.ModelName));
        Json::ObjectSet(a, &ai, S("apiKey"), Json::MakeString(a, eng->AiCfg.ApiKey));
        Json::ObjectSet(a, &root, S("ai"), ai);

        Json::Value ledgersArr = Json::MakeArray(a, 2);
        for (u32 l = 0; l < 2; l++)
        {
            const PaperLedger& pl = eng->Ledgers[l];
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
                Json::Value jp = Json::MakeObject(a, 10);
                Json::ObjectSet(a, &jp, S("instId"), Json::MakeString(a, p.InstId));
                Json::ObjectSet(a, &jp, S("type"), Json::MakeNumber((f64)(u8)p.Type));
                Json::ObjectSet(a, &jp, S("side"), Json::MakeNumber((f64)(u8)p.Side));
                Json::ObjectSet(a, &jp, S("qty"), Json::MakeNumber(p.Quantity));
                Json::ObjectSet(a, &jp, S("realBaseQty"), Json::MakeNumber(p.RealBaseQty));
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
            Json::ArrayPush(a, &ledgersArr, jl);
        }
        Json::ObjectSet(a, &root, S("ledgers"), ledgersArr);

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
        if (!eng->PersistFilePath[0] || UI::IsAutomated() || !FileSystem::Exists(eng->PersistFilePath))
            return false;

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

        const u32 activeL = Json::AsUInt(Json::Get(&root, S("activeLedger")), 0);
        if (activeL < 2) eng->ActiveLedger = (LedgerKind)activeL;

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
                const f64 tick = Json::AsNumber(Json::Get(jw, S("tickSize")), s.TickSize);
                const f64 lot = Json::AsNumber(Json::Get(jw, S("lotSize")), s.LotSize);
                const f64 ctVal = Json::AsNumber(Json::Get(jw, S("ctVal")), s.ContractVal);
                if (tick > 0.0) s.TickSize = tick;
                if (lot > 0.0) s.LotSize = lot;
                if (ctVal > 0.0) s.ContractVal = ctVal;
                s.IsFavorite = Json::AsBool(Json::Get(jw, S("fav")), s.IsFavorite);
                s.InWatchlist = Json::AsBool(Json::Get(jw, S("inWatch")), true);
            }

            // Guarantee at least one InWatchlist instrument
            u32 inWatchCount = 0;
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist) inWatchCount++;
            }
            if (inWatchCount == 0 && eng->InstrumentCount > 0)
                eng->Instruments[0].InWatchlist = true;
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
                eng->Language = (SStr_CompareIgnoreCaseAscii(ls, S("en")) == 0
                    || SStr_CompareIgnoreCaseAscii(ls, S("en-US")) == 0
                    || SStr_CompareIgnoreCaseAscii(ls, S("1")) == 0)
                    ? UiLang::EnUS
                    : UiLang::ZhCN;
            }
            else
            {
                const u32 langVal = Json::AsUInt(jLang, 0);
                eng->Language = (langVal == 1) ? UiLang::EnUS : UiLang::ZhCN;
            }
        }
        SyncLocalizedEngineNames(eng);

        if (const Json::Value* ai = Json::Get(&root, S("ai")); Json::IsObject(ai))
        {
            const u32 proto = Json::AsUInt(Json::Get(ai, S("protocol")), (u32)eng->AiCfg.Protocol);
            if (proto <= 2) eng->AiCfg.Protocol = (AiProtocol)proto;
            if (const SChar* s = Json::AsString(Json::Get(ai, S("baseUrl"))); s && s[0]) SStr_Copy(eng->AiCfg.BaseUrl, s);
            if (const SChar* s = Json::AsString(Json::Get(ai, S("model"))); s && s[0]) SStr_Copy(eng->AiCfg.ModelName, s);
            if (const SChar* s = Json::AsString(Json::Get(ai, S("apiKey"))); s && s[0]) SStr_Copy(eng->AiCfg.ApiKey, s);
        }

        if (const Json::Value* ledgersArr = Json::Get(&root, S("ledgers")); Json::IsArray(ledgersArr))
        {
            for (u32 l = 0; l < 2 && l < ledgersArr->ArrayValue.Count; l++)
            {
                const Json::Value* jl = &ledgersArr->ArrayValue.Items[l];
                if (!Json::IsObject(jl)) continue;
                PaperLedger& pl = eng->Ledgers[l];
                pl.InitialEquityUsdt = Json::AsNumber(Json::Get(jl, S("initialEquity")), pl.InitialEquityUsdt);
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
                        p.RealBaseQty = Json::AsNumber(Json::Get(jp, S("realBaseQty")), 0.0);
                        p.AvgEntry = entry;
                        p.MarkPrice = entry;
                        p.Leverage = Max64(1.0, Json::AsNumber(Json::Get(jp, S("leverage")), 1.0));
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
                        o.Leverage = Max64(1.0, Json::AsNumber(Json::Get(jo, S("leverage")), 1.0));
                        o.TpPrice = Json::AsNumber(Json::Get(jo, S("tp")), 0.0);
                        o.SlPrice = Json::AsNumber(Json::Get(jo, S("sl")), 0.0);
                        o.ReduceOnly = Json::AsBool(Json::Get(jo, S("reduceOnly")), false);
                    }
                }

                RefreshLedgerValuation(eng, &pl);
                pl.CurveCount = 0;
                for (u32 k = 0; k < 24; k++)
                    PushEquityPoint(&pl, pl.TotalEquityUsdt, pl.InitialEquityUsdt);
                pl.TableRevision++;
            }
        }

        SArena_EndScratch(scratch);
        return true;
    }
}
