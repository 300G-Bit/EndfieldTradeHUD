#include "loopui/loopui.h"
#include "services/ai/ai_internal.h"

#include <cmath>

namespace Trade::Ai
{
    namespace Detail
    {
        f64 RoundToTick(f64 px, f64 tick)
        {
            if (tick <= 0.0) return px;
            return round(px / tick) * tick;
        }

        const SChar* LocalizeCustomSourceTag(const SChar* customNote, bool zh)
        {
            if (!customNote || !customNote[0]) return zh ? S("本地量化战术 // 实时") : S("QUANT TACTICAL // LOCAL");
            if (SStr_CompareIgnoreCaseAscii(customNote, S("QUANT // MIRROR LEDGER")) == 0)
                return zh ? S("量化引擎 // 实盘镜像账本") : customNote;
            if (SStr_CompareIgnoreCaseAscii(customNote, S("QUANT // SANDBOX LEDGER")) == 0)
                return zh ? S("量化引擎 // 100K 独立沙盒") : customNote;
            if (SStr_CompareIgnoreCaseAscii(customNote, S("QUANT ENGINE // READY")) == 0)
                return zh ? S("量化战术引擎 // 就绪") : customNote;
            if (SStr_CompareIgnoreCaseAscii(customNote, S("QUANT TACTICAL // LOCAL")) == 0)
                return zh ? S("本地量化战术 // 实时") : customNote;
            return customNote;
        }
    } // namespace Detail

    void RunLocalQuantAnalysis(EngineState* eng, const SChar* customNote)
    {
        const bool zh = (eng->Language == UiLang::ZhCN);
        SStr_Copy(eng->Ledgers[(u8)LedgerKind::Mirror].Name, LedgerDisplayName(LedgerKind::Mirror, eng->Language));
        SStr_Copy(eng->Ledgers[(u8)LedgerKind::Sandbox].Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));
        if (!eng->RealOkx.Synced && !eng->RealOkx.CliLoggedIn && eng->RealOkx.LastSyncEpochSec == 0)
        {
            SStr_Copy(eng->RealOkx.StatusNote, zh ? S("OKX CLI 就绪 // 点击 [同步 OKX] 获取实盘只读快照")
                                                  : S("OKX CLI READY // CLICK [SYNC OKX] FOR LIVE READ-ONLY SNAPSHOT"));
        }

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        RecomputeTechnicals(eng, instIdx);

        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const TechnicalSnapshot& tech = eng->Technicals[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];
        const PaperLedger& ledger = ActiveLedger(eng);

        const f64 px = spec.LastPrice;
        const f64 atr = Detail::MaxD(spec.TickSize * 5.0, tech.Atr14);
        const bool emaBull = tech.Ema9 >= tech.Ema21;
        const bool obiBull = book.ImbalancePct >= 0.0;
        const f64 rsi = tech.Rsi14;

        // Score directional conviction (-100 .. +100)
        f64 score = (emaBull ? 28.0 : -28.0) + (px >= tech.Vwap ? 16.0 : -16.0) + (book.ImbalancePct * 0.45) + ((50.0 - rsi) * -0.35);
        if (rsi > 74.0) score -= 22.0; // Overbought caution
        if (rsi < 26.0) score += 22.0; // Oversold bounce

        const bool preferLong = (spec.Type == InstType::Spot) ? true : (score >= 0.0);
        const u32 conf = (u32)Detail::MinD(92.0, Detail::MaxD(56.0, 58.0 + fabs(score) * 0.55));

        AiCopilotState& st = eng->AiState;
        st.Busy = false;
        SStr_Copy(st.LastSourceLabel, Detail::LocalizeCustomSourceTag(customNote, zh));

        if (emaBull && obiBull)
        {
            if (zh)
                SStr_Format(st.MarketRegime, S("多头趋势 // RSI %.0f | 盘口偏多 +%.0f%%"), rsi, book.ImbalancePct);
            else
                SStr_Format(st.MarketRegime, S("BULL TREND // RSI %.0f | OBI +%.0f%%"), rsi, book.ImbalancePct);
        }
        else if (!emaBull && !obiBull)
        {
            if (zh)
                SStr_Format(st.MarketRegime, S("空头承压 // RSI %.0f | 盘口偏空 %.0f%%"), rsi, book.ImbalancePct);
            else
                SStr_Format(st.MarketRegime, S("BEAR PRESSURE // RSI %.0f | OBI %.0f%%"), rsi, book.ImbalancePct);
        }
        else
        {
            if (zh)
                SStr_Format(st.MarketRegime, S("震荡盘整 // RSI %.0f | 盘口均衡"), rsi);
            else
                SStr_Format(st.MarketRegime, S("RANGE CONSOLIDATION // RSI %.0f"), rsi);
        }

        // Check existing base-currency exposure in active ledger for smart hedge awareness
        f64 netBaseExposure = 0.0;
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            const PaperPosition& p = ledger.Positions[i];
            if (SStr_CompareIgnoreCaseAscii(p.InstId, spec.InstId) == 0 ||
                (p.InstId[0] == spec.BaseCcy[0] && p.InstId[1] == spec.BaseCcy[1] && p.InstId[2] == spec.BaseCcy[2]))
            {
                netBaseExposure += (p.Type == InstType::Spot || p.Side == PosSide::Long) ? p.Quantity : -p.Quantity;
            }
        }

        SChar pxStr[24], vwapStr[24], atrStr[24];
        FormatPrice(pxStr, 24, px, spec.TickSize);
        FormatPrice(vwapStr, 24, tech.Vwap, spec.TickSize);
        FormatPrice(atrStr, 24, atr, spec.TickSize);
        if (zh)
        {
            SStr_Format(st.Summary,
                        S("%s 现价 %s USDT（%s VWAP %s，ATR14 %s）。当前账本 [%s] 净值 %.2f USDT，可用 %.2f USDT；下方策略按单笔约 1.0%% "
                          "净值止损风险定仓。"),
                        spec.InstId, pxStr, px >= tech.Vwap ? S("高于") : S("低于"), vwapStr, atrStr, ledger.Name, ledger.TotalEquityUsdt,
                        ledger.CashUsdt);
        }
        else
        {
            SStr_Format(st.Summary,
                        S("%s @ %s USDT (%s VWAP %s, ATR14 %s). Active ledger [%s] equity %.2f USDT, cash %.2f USDT. Sized below at ~1.0%% "
                          "equity stop risk."),
                        spec.InstId, pxStr, px >= tech.Vwap ? S("above") : S("below"), vwapStr, atrStr, ledger.Name, ledger.TotalEquityUsdt,
                        ledger.CashUsdt);
        }

        st.SignalCount = 0;

        // Card 1: Primary ATR-Sized Pullback Limit Setup
        {
            AiSignalCard& c1 = st.Signals[st.SignalCount++];
            c1 = {};
            c1.Valid = true;
            SStr_Copy(c1.InstId, spec.InstId);
            c1.Type = spec.Type;
            c1.Bias = preferLong ? SignalBias::Long : SignalBias::Short;
            c1.Side = preferLong ? OrderSide::Buy : OrderSide::Sell;
            c1.OrdType = OrderType::Limit;
            c1.ConfidencePct = conf;
            c1.Leverage = spec.Type == InstType::Spot ? 1.0 : 3.0;

            const f64 entryOffset = atr * 0.25;
            c1.EntryPrice = Detail::RoundToTick(preferLong ? (px - entryOffset) : (px + entryOffset), spec.TickSize);
            const f64 stopDist = Detail::MaxD(spec.TickSize * 4.0, atr * 1.45);
            c1.SlPrice = Detail::RoundToTick(preferLong ? (c1.EntryPrice - stopDist) : (c1.EntryPrice + stopDist), spec.TickSize);
            c1.TpPrice = Detail::RoundToTick(
                preferLong ? (c1.EntryPrice + stopDist * 2.2) : Detail::MaxD(spec.TickSize, c1.EntryPrice - stopDist * 2.2), spec.TickSize);

            const f64 equity = Detail::MaxD(200.0, ledger.TotalEquityUsdt);
            const f64 riskBudget = equity * 0.01; // 1.0% equity risk
            f64 rawQty = riskBudget / stopDist;
            const f64 maxAffordQty = (Detail::MaxD(50.0, ledger.CashUsdt * 0.45) * c1.Leverage) / Detail::MaxD(1e-6, c1.EntryPrice);
            if (rawQty > maxAffordQty) rawQty = maxAffordQty;
            c1.Quantity = Detail::MaxD(spec.LotSize, rawQty);
            c1.RiskEquityPct = Detail::MinD(5.0, ((c1.Quantity * stopDist) / equity) * 100.0);

            if (zh)
            {
                SStr_Copy(c1.Title, preferLong ? S("01 // ATR 回踩做多策略") : S("01 // ATR 反弹做空策略"));
                SStr_Format(c1.Rationale, S("EMA9/21 %s排列叠加 %.0f%% 盘口深度倾斜；限价挂单捕捉 0.25x ATR 回撤入场，盈亏比 1:2.2。"),
                            emaBull ? S("多头") : S("空头"), book.ImbalancePct);
                SStr_Copy(c1.RiskNote, S("硬止损设于 1.45x ATR 处；单笔最大净值回撤控制在 ~1.0% 以内。"));
            }
            else
            {
                SStr_Copy(c1.Title, preferLong ? S("01 // ATR PULLBACK LONG") : S("01 // ATR REJECTION SHORT"));
                SStr_Format(c1.Rationale,
                            S("EMA9/21 %s alignment + %.0f%% OBI depth skew; limit entry captures 0.25x ATR pullback with 1:2.2 R/R."),
                            emaBull ? S("bullish") : S("bearish"), book.ImbalancePct);
                SStr_Copy(c1.RiskNote, S("Hard SL placed at 1.45x ATR; max ~1.0% total equity drawdown."));
            }
        }

        // Card 2: Portfolio Delta-Hedge (if holding long base exposure & SWAP available) OR Momentum Breakout Market Entry
        {
            AiSignalCard& c2 = st.Signals[st.SignalCount++];
            c2 = {};
            c2.Valid = true;

            if (netBaseExposure > 1e-5 && spec.Type == InstType::Swap)
            {
                SStr_Copy(c2.Title, zh ? S("02 // 现货底仓合约对冲") : S("02 // PORTFOLIO DELTA HEDGE"));
                SStr_Copy(c2.InstId, spec.InstId);
                c2.Type = InstType::Swap;
                c2.Bias = SignalBias::Hedge;
                c2.Side = OrderSide::Sell;
                c2.OrdType = OrderType::Market;
                c2.ConfidencePct = 81;
                c2.Leverage = 2.0;
                c2.EntryPrice = px;
                c2.Quantity = Detail::MaxD(spec.LotSize, netBaseExposure * 0.50);
                c2.SlPrice = Detail::RoundToTick(px + atr * 1.6, spec.TickSize);
                c2.TpPrice = Detail::RoundToTick(Detail::MaxD(spec.TickSize, px - atr * 2.4), spec.TickSize);
                c2.RiskEquityPct = 0.65;
                if (zh)
                {
                    SStr_Format(c2.Rationale, S("检测到当前账本持有 %.4f %s 净多头敞口；以 50%% 仓位 2x 永续空单对冲下行尾部风险。"),
                                netBaseExposure, spec.BaseCcy);
                    SStr_Copy(c2.RiskNote, S("保护性对冲仓位：若价格放量突破阶段前高，应及时上移收紧止损。"));
                }
                else
                {
                    SStr_Format(
                        c2.Rationale,
                        S("Detected %.4f %s net long exposure in active ledger; 50%% 2x SWAP short neutralizes downside tail risk."),
                        netBaseExposure, spec.BaseCcy);
                    SStr_Copy(c2.RiskNote, S("Protective hedge: tighten SL above period high if breakout resumes."));
                }
            }
            else
            {
                const bool brkLong = (spec.Type == InstType::Spot) ? true : emaBull;
                if (zh)
                    SStr_Copy(c2.Title, brkLong ? S("02 // 动量突破跟随") : S("02 // 破位动量顺势做空"));
                else
                    SStr_Copy(c2.Title, brkLong ? S("02 // MOMENTUM BREAKOUT EXEC") : S("02 // BREAKDOWN MOMENTUM EXEC"));
                SStr_Copy(c2.InstId, spec.InstId);
                c2.Type = spec.Type;
                c2.Bias = brkLong ? SignalBias::Long : SignalBias::Short;
                c2.Side = brkLong ? OrderSide::Buy : OrderSide::Sell;
                c2.OrdType = OrderType::Market;
                c2.ConfidencePct = conf > 6 ? (conf - 6) : 60;
                c2.Leverage = spec.Type == InstType::Spot ? 1.0 : 5.0;
                c2.EntryPrice = px;
                const f64 stopDist = Detail::MaxD(spec.TickSize * 4.0, atr * 1.15);
                c2.SlPrice = Detail::RoundToTick(brkLong ? (px - stopDist) : (px + stopDist), spec.TickSize);
                c2.TpPrice =
                    Detail::RoundToTick(brkLong ? (px + stopDist * 2.0) : Detail::MaxD(spec.TickSize, px - stopDist * 2.0), spec.TickSize);
                const f64 equity = Detail::MaxD(200.0, ledger.TotalEquityUsdt);
                const f64 maxQty = (Detail::MaxD(40.0, ledger.CashUsdt * 0.25) * c2.Leverage) / Detail::MaxD(1e-6, px);
                c2.Quantity = Detail::MaxD(spec.LotSize, Detail::MinD(maxQty, (equity * 0.0075) / stopDist));
                c2.RiskEquityPct = 0.75;
                if (zh)
                {
                    SStr_Copy(c2.Rationale, S("市价扫盘顺应当前动量脉冲即时入场，配合 1.15x ATR 紧凑动态止损。"));
                    SStr_Copy(c2.RiskNote, S("计入吃单手续费与盘口深度滑点；单笔风险敞口严格控制在 <= 0.75% 净值。"));
                }
                else
                {
                    SStr_Copy(c2.Rationale, S("Immediate market book-walk entry riding current impulse with tighter 1.15x ATR stop."));
                    SStr_Copy(c2.RiskNote, S("Taker fee + book depth slippage apply; keep size <= 0.75% equity risk."));
                }
            }
        }

        st.UpdatedSec = UI::GetFrameTimeUs() / 1000000ull;
    }
} // namespace Trade::Ai
