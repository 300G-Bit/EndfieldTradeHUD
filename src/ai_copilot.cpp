#include "loopui/loopui.h"
#include "ai_copilot.h"
#include <cmath>
#include <stdlib.h>
#include <string.h>

namespace Trade::Ai
{
    namespace
    {
        struct CopilotRuntime
        {
            EngineState* Engine;
            Http::RequestId ActiveReq;
            u32 TargetInstIdx;
            char* RequestBodyUtf8;
            SArena* RequestArena;
        };

        CopilotRuntime* g_ai = nullptr;

        f64 MaxD(f64 a, f64 b) { return a > b ? a : b; }
        f64 MinD(f64 a, f64 b) { return a < b ? a : b; }
        f64 RoundToTick(f64 px, f64 tick)
        {
            if (tick <= 0.0) return px;
            return round(px / tick) * tick;
        }

        f64 ReadNumFlex(const Json::Value* v, f64 fallback)
        {
            if (!v) return fallback;
            if (Json::IsNumber(v)) return Json::AsNumber(v, fallback);
            if (Json::IsString(v) && v->StringValue.Chars && v->StringValue.Length > 0)
            {
                char tmp[64] = {};
                const u32 n = v->StringValue.Length < 60 ? v->StringValue.Length : 60;
                for (u32 i = 0; i < n; i++) tmp[i] = v->StringValue.Chars[i] < 128 ? (char)v->StringValue.Chars[i] : ' ';
                tmp[n] = '\0';
                char* endp = nullptr;
                const f64 d = strtod(tmp, &endp);
                if (endp != tmp && Json::IsFinite(&d)) return d;
            }
            return fallback;
        }

        const SChar* ExtractJsonObjectSlice(SArena* arena, const SChar* raw, u32* outLen)
        {
            *outLen = 0;
            if (!raw || !raw[0]) return nullptr;
            const u32 n = SStr_Length(raw);
            i32 firstBrace = -1;
            i32 lastBrace = -1;
            for (u32 i = 0; i < n; i++)
            {
                if (raw[i] == u'{')
                {
                    if (firstBrace < 0) firstBrace = (i32)i;
                }
                else if (raw[i] == u'}')
                {
                    lastBrace = (i32)i;
                }
            }
            if (firstBrace < 0 || lastBrace <= firstBrace) return nullptr;
            const u32 sliceLen = (u32)(lastBrace - firstBrace + 1);
            SChar* copy = SArena_PushArrayRaw<SChar>(arena, sliceLen + 1);
            SStr_CopyCounted(copy, sliceLen + 1, raw + firstBrace, sliceLen);
            *outLen = sliceLen;
            return copy;
        }

        const SChar* LocalizeCustomSourceTag(const SChar* customNote, bool zh)
        {
            if (!customNote || !customNote[0])
                return zh ? S("本地量化战术 // 实时") : S("QUANT TACTICAL // LOCAL");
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

        bool ApplyParsedAiJson(SArena* arena, EngineState* eng, u32 instIdx, const SChar* jsonText, u32 jsonLen, const SChar* sourceBadge)
        {
            bool ok = false;
            const Json::Value root = Json::Parse(arena, jsonText, jsonLen, &ok);
            if (!ok || !Json::IsObject(&root)) return false;

            const bool zh = (eng->Language == UiLang::ZhCN);
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            AiCopilotState& st = eng->AiState;

            SStr_Copy(st.LastSourceLabel, sourceBadge);
            if (const SChar* reg = Json::AsString(Json::Get(&root, S("regime"))); reg && reg[0])
                SStr_Copy(st.MarketRegime, reg);
            if (const SChar* sum = Json::AsString(Json::Get(&root, S("summary"))); sum && sum[0])
                SStr_Copy(st.Summary, sum);

            if (const Json::Value* sigArr = Json::Get(&root, S("signals")); Json::IsArray(sigArr) && sigArr->ArrayValue.Count > 0)
            {
                st.SignalCount = 0;
                for (u32 i = 0; i < sigArr->ArrayValue.Count && st.SignalCount < MaxAiSignals; i++)
                {
                    const Json::Value* js = &sigArr->ArrayValue.Items[i];
                    if (!Json::IsObject(js)) continue;

                    AiSignalCard& card = st.Signals[st.SignalCount++];
                    card = {};
                    card.Valid = true;
                    SStr_Copy(card.InstId, spec.InstId);
                    card.Type = spec.Type;

                    const SChar* title = Json::AsString(Json::Get(js, S("title")),
                        zh ? S("AI 战术策略") : S("AI TACTICAL SETUP"));
                    SStr_Copy(card.Title, title);

                    const SChar* biasStr = Json::AsString(Json::Get(js, S("bias")), S("LONG"));
                    if (SStr_CompareIgnoreCaseAscii(biasStr, S("SHORT")) == 0 || SStr_Compare(biasStr, S("做空")) == 0)
                        card.Bias = SignalBias::Short;
                    else if (SStr_CompareIgnoreCaseAscii(biasStr, S("HEDGE")) == 0 || SStr_Compare(biasStr, S("对冲")) == 0)
                        card.Bias = SignalBias::Hedge;
                    else if (SStr_CompareIgnoreCaseAscii(biasStr, S("NEUTRAL")) == 0 || SStr_Compare(biasStr, S("中性")) == 0)
                        card.Bias = SignalBias::Neutral;
                    else
                        card.Bias = SignalBias::Long;

                    const SChar* sideStr = Json::AsString(Json::Get(js, S("side")), card.Bias == SignalBias::Short ? S("SELL") : S("BUY"));
                    card.Side = (SStr_CompareIgnoreCaseAscii(sideStr, S("SELL")) == 0 || SStr_Compare(sideStr, S("卖出")) == 0)
                        ? OrderSide::Sell
                        : OrderSide::Buy;

                    const SChar* ordStr = Json::AsString(Json::Get(js, S("ordType")), S("LIMIT"));
                    card.OrdType = (SStr_CompareIgnoreCaseAscii(ordStr, S("MARKET")) == 0 || SStr_Compare(ordStr, S("市价")) == 0)
                        ? OrderType::Market
                        : OrderType::Limit;

                    card.ConfidencePct = Json::AsUInt(Json::Get(js, S("confidence")), 74);
                    if (card.ConfidencePct > 99) card.ConfidencePct = 99;

                    card.EntryPrice = RoundToTick(ReadNumFlex(Json::Get(js, S("entry")), spec.LastPrice), spec.TickSize);
                    card.Quantity = MaxD(spec.LotSize, ReadNumFlex(Json::Get(js, S("qty")), MaxD(spec.LotSize, 1000.0 / MaxD(1.0, spec.LastPrice))));
                    card.Leverage = spec.Type == InstType::Spot ? 1.0 : MaxD(1.0, MinD(20.0, ReadNumFlex(Json::Get(js, S("leverage")), 3.0)));
                    card.TpPrice = RoundToTick(MaxD(0.0, ReadNumFlex(Json::Get(js, S("tp")), 0.0)), spec.TickSize);
                    card.SlPrice = RoundToTick(MaxD(0.0, ReadNumFlex(Json::Get(js, S("sl")), 0.0)), spec.TickSize);
                    card.RiskEquityPct = MaxD(0.1, MinD(25.0, ReadNumFlex(Json::Get(js, S("riskPct")), 1.0)));

                    SStr_Copy(card.Rationale, Json::AsString(Json::Get(js, S("rationale")),
                        zh ? S("基于多周期均线结构与盘口流动性失衡推演。")
                           : S("Signal derived from multi-timeframe structure & orderbook liquidity.")));
                    SStr_Copy(card.RiskNote, Json::AsString(Json::Get(js, S("risk")),
                        zh ? S("严格执行硬止损纪律，避免高杠杆过度暴露。")
                           : S("Respect hard stop-loss and avoid over-leveraging.")));
                }
            }

            st.UpdatedSec = UI::GetFrameTimeUs() / 1000000ull;
            return st.SignalCount > 0;
        }

        void OnLlmHttpResponse(Http::Response* resp)
        {
            CopilotRuntime* rt = (CopilotRuntime*)resp->UserData;
            rt->ActiveReq = Http::InvalidRequestId;
            EngineState* eng = rt->Engine;
            eng->AiState.Busy = false;
            const bool zh = (eng->Language == UiLang::ZhCN);

            const u32 instIdx = rt->TargetInstIdx < eng->InstrumentCount ? rt->TargetInstIdx : eng->SelectedInstrument;

            if (!resp || !resp->Succeeded() || !resp->Body || resp->BodyLengthBytes == 0 || resp->BodyLengthBytes > (2ull << 20))
            {
                SChar fallbackNote[128];
                if (zh)
                    SStr_Format(fallbackNote, S("LLM HTTP %u // 已切换本地量化引擎"), resp ? resp->StatusCode : 0u);
                else
                    SStr_Format(fallbackNote, S("LLM HTTP %u // FALLBACK TO QUANT ENGINE"), resp ? resp->StatusCode : 0u);
                RunLocalQuantAnalysis(eng, fallbackNote);
                UI::RequestNextFrame(UI::FrameReason::Animation);
                return;
            }

            SArena* a = resp->Arena;
            const u32 len8 = (u32)resp->BodyLengthBytes;
            SChar* u16 = SArena_PushArrayRaw<SChar>(a, len8 + 2);
            const u32 len16 = SStr_FromUtf8((const char*)resp->Body, len8, u16, len8 + 2);

            bool ok = false;
            const Json::Value envelope = Json::Parse(a, u16, len16, &ok);
            const SChar* contentText = nullptr;

            if (ok && Json::IsObject(&envelope))
            {
                // 1. OpenAI compatible: choices[0].message.content
                if (const Json::Value* choices = Json::Get(&envelope, S("choices")); Json::IsArray(choices) && choices->ArrayValue.Count > 0)
                {
                    const Json::Value* first = &choices->ArrayValue.Items[0];
                    if (const Json::Value* msg = Json::Get(first, S("message")); Json::IsObject(msg))
                        contentText = Json::AsString(Json::Get(msg, S("content")), nullptr);
                }
                // 2. Gemini native: candidates[0].content.parts[0].text
                if (!contentText)
                {
                    if (const Json::Value* cands = Json::Get(&envelope, S("candidates")); Json::IsArray(cands) && cands->ArrayValue.Count > 0)
                    {
                        const Json::Value* first = &cands->ArrayValue.Items[0];
                        if (const Json::Value* cObj = Json::Get(first, S("content")); Json::IsObject(cObj))
                        {
                            if (const Json::Value* parts = Json::Get(cObj, S("parts")); Json::IsArray(parts) && parts->ArrayValue.Count > 0)
                                contentText = Json::AsString(Json::Get(&parts->ArrayValue.Items[0], S("text")), nullptr);
                        }
                    }
                }
            }

            if (contentText && contentText[0])
            {
                u32 sliceLen = 0;
                const SChar* slice = ExtractJsonObjectSlice(a, contentText, &sliceLen);
                const SChar* badge = eng->AiCfg.Protocol == AiProtocol::GeminiNative
                    ? (zh ? S("GEMINI 接口 // 实时") : S("GEMINI API // LIVE"))
                    : (zh ? S("OPENAI 接口 // 实时") : S("OPENAI API // LIVE"));
                if (slice && ApplyParsedAiJson(a, eng, instIdx, slice, sliceLen, badge))
                {
                    eng->PendingToastKind = 2;
                    SStr_Copy(eng->LastToastTitle, zh ? S("AI 战术简报已就绪") : S("AI TACTICAL BRIEF READY"));
                    SStr_Copy(eng->LastToastMsg, eng->AiState.MarketRegime);
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                    return;
                }
            }

            RunLocalQuantAnalysis(eng, zh ? S("LLM 解析回退 // 本地量化") : S("LLM PARSE FALLBACK // LOCAL QUANT"));
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }
    }

    void Initialize(SArena* permanentArena, EngineState* eng)
    {
        g_ai = SArena_Push<CopilotRuntime>(permanentArena);
        g_ai->Engine = eng;
        g_ai->ActiveReq = Http::InvalidRequestId;
        g_ai->RequestArena = SArena_Create({ .Name = "ai_http_payload", .Reserve = 4ull << 20 });

        RunLocalQuantAnalysis(eng,
            eng->Language == UiLang::ZhCN ? S("量化战术引擎 // 就绪") : S("QUANT ENGINE // READY"));
    }

    void Shutdown()
    {
        if (g_ai)
        {
            if (g_ai->ActiveReq != Http::InvalidRequestId)
                Http::Cancel(g_ai->ActiveReq);
            if (g_ai->RequestArena)
                SArena_Release(g_ai->RequestArena);
            g_ai = nullptr;
        }
    }

    void RunLocalQuantAnalysis(EngineState* eng, const SChar* customNote)
    {
        const bool zh = (eng->Language == UiLang::ZhCN);
        SStr_Copy(eng->Ledgers[(u8)LedgerKind::Mirror].Name, LedgerDisplayName(LedgerKind::Mirror, eng->Language));
        SStr_Copy(eng->Ledgers[(u8)LedgerKind::Sandbox].Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));
        if (!eng->RealOkx.Synced && !eng->RealOkx.CliLoggedIn && eng->RealOkx.LastSyncEpochSec == 0)
        {
            SStr_Copy(eng->RealOkx.StatusNote,
                zh ? S("OKX CLI 就绪 // 点击 [同步 OKX] 获取实盘只读快照")
                   : S("OKX CLI READY // CLICK [SYNC OKX] FOR LIVE READ-ONLY SNAPSHOT"));
        }

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        RecomputeTechnicals(eng, instIdx);

        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const TechnicalSnapshot& tech = eng->Technicals[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];
        const PaperLedger& ledger = ActiveLedger(eng);

        const f64 px = spec.LastPrice;
        const f64 atr = MaxD(spec.TickSize * 5.0, tech.Atr14);
        const bool emaBull = tech.Ema9 >= tech.Ema21;
        const bool obiBull = book.ImbalancePct >= 0.0;
        const f64 rsi = tech.Rsi14;

        // Score directional conviction (-100 .. +100)
        f64 score = (emaBull ? 28.0 : -28.0)
            + (px >= tech.Vwap ? 16.0 : -16.0)
            + (book.ImbalancePct * 0.45)
            + ((50.0 - rsi) * -0.35);
        if (rsi > 74.0) score -= 22.0; // Overbought caution
        if (rsi < 26.0) score += 22.0; // Oversold bounce

        const bool preferLong = (spec.Type == InstType::Spot) ? true : (score >= 0.0);
        const u32 conf = (u32)MinD(92.0, MaxD(56.0, 58.0 + fabs(score) * 0.55));

        AiCopilotState& st = eng->AiState;
        st.Busy = false;
        SStr_Copy(st.LastSourceLabel, LocalizeCustomSourceTag(customNote, zh));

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
            if (SStr_CompareIgnoreCaseAscii(p.InstId, spec.InstId) == 0
                || (p.InstId[0] == spec.BaseCcy[0] && p.InstId[1] == spec.BaseCcy[1] && p.InstId[2] == spec.BaseCcy[2]))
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
                S("%s 现价 %s USDT（%s VWAP %s，ATR14 %s）。当前账本 [%s] 净值 %.2f USDT，可用 %.2f USDT；下方策略按单笔约 1.0%% 净值止损风险定仓。"),
                spec.InstId, pxStr, px >= tech.Vwap ? S("高于") : S("低于"), vwapStr, atrStr,
                ledger.Name, ledger.TotalEquityUsdt, ledger.CashUsdt);
        }
        else
        {
            SStr_Format(st.Summary,
                S("%s @ %s USDT (%s VWAP %s, ATR14 %s). Active ledger [%s] equity %.2f USDT, cash %.2f USDT. Sized below at ~1.0%% equity stop risk."),
                spec.InstId, pxStr, px >= tech.Vwap ? S("above") : S("below"), vwapStr, atrStr,
                ledger.Name, ledger.TotalEquityUsdt, ledger.CashUsdt);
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
            c1.EntryPrice = RoundToTick(preferLong ? (px - entryOffset) : (px + entryOffset), spec.TickSize);
            const f64 stopDist = MaxD(spec.TickSize * 4.0, atr * 1.45);
            c1.SlPrice = RoundToTick(preferLong ? (c1.EntryPrice - stopDist) : (c1.EntryPrice + stopDist), spec.TickSize);
            c1.TpPrice = RoundToTick(preferLong ? (c1.EntryPrice + stopDist * 2.2) : MaxD(spec.TickSize, c1.EntryPrice - stopDist * 2.2), spec.TickSize);

            const f64 equity = MaxD(200.0, ledger.TotalEquityUsdt);
            const f64 riskBudget = equity * 0.01; // 1.0% equity risk
            f64 rawQty = riskBudget / stopDist;
            const f64 maxAffordQty = (MaxD(50.0, ledger.CashUsdt * 0.45) * c1.Leverage) / MaxD(1e-6, c1.EntryPrice);
            if (rawQty > maxAffordQty) rawQty = maxAffordQty;
            c1.Quantity = MaxD(spec.LotSize, rawQty);
            c1.RiskEquityPct = MinD(5.0, ((c1.Quantity * stopDist) / equity) * 100.0);

            if (zh)
            {
                SStr_Copy(c1.Title, preferLong ? S("01 // ATR 回踩做多策略") : S("01 // ATR 反弹做空策略"));
                SStr_Format(c1.Rationale,
                    S("EMA9/21 %s排列叠加 %.0f%% 盘口深度倾斜；限价挂单捕捉 0.25x ATR 回撤入场，盈亏比 1:2.2。"),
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
                c2.Quantity = MaxD(spec.LotSize, netBaseExposure * 0.50);
                c2.SlPrice = RoundToTick(px + atr * 1.6, spec.TickSize);
                c2.TpPrice = RoundToTick(MaxD(spec.TickSize, px - atr * 2.4), spec.TickSize);
                c2.RiskEquityPct = 0.65;
                if (zh)
                {
                    SStr_Format(c2.Rationale,
                        S("检测到当前账本持有 %.4f %s 净多头敞口；以 50%% 仓位 2x 永续空单对冲下行尾部风险。"),
                        netBaseExposure, spec.BaseCcy);
                    SStr_Copy(c2.RiskNote, S("保护性对冲仓位：若价格放量突破阶段前高，应及时上移收紧止损。"));
                }
                else
                {
                    SStr_Format(c2.Rationale,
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
                const f64 stopDist = MaxD(spec.TickSize * 4.0, atr * 1.15);
                c2.SlPrice = RoundToTick(brkLong ? (px - stopDist) : (px + stopDist), spec.TickSize);
                c2.TpPrice = RoundToTick(brkLong ? (px + stopDist * 2.0) : MaxD(spec.TickSize, px - stopDist * 2.0), spec.TickSize);
                const f64 equity = MaxD(200.0, ledger.TotalEquityUsdt);
                const f64 maxQty = (MaxD(40.0, ledger.CashUsdt * 0.25) * c2.Leverage) / MaxD(1e-6, px);
                c2.Quantity = MaxD(spec.LotSize, MinD(maxQty, (equity * 0.0075) / stopDist));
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

    void RequestAnalysis(EngineState* eng, const SChar* userPrompt)
    {
        if (!g_ai) return;
        const bool zh = (eng->Language == UiLang::ZhCN);

        const bool isCloudUrl =
            (SStr_CompareIgnoreCaseAscii(eng->AiCfg.BaseUrl, S("https://api.openai.com/v1")) == 0) ||
            (SStr_CompareIgnoreCaseAscii(eng->AiCfg.BaseUrl, S("https://generativelanguage.googleapis.com/v1beta")) == 0);
        const bool missingCloudKey = isCloudUrl && eng->AiCfg.ApiKey[0] == u'\0';

        if (UI::IsAutomated() || eng->AiCfg.Protocol == AiProtocol::LocalQuantOnly || missingCloudKey)
        {
            RunLocalQuantAnalysis(eng, missingCloudKey
                ? (zh ? S("本地量化（配置 API Key 可启用大模型）") : S("QUANT ENGINE (SET API KEY FOR LLM)"))
                : (zh ? S("本地量化战术 // 实时") : S("QUANT TACTICAL // LOCAL")));
            eng->PendingToastKind = 1;
            SStr_Copy(eng->LastToastTitle, zh ? S("战术策略卡已更新") : S("TACTICAL CARDS UPDATED"));
            SStr_Copy(eng->LastToastMsg, eng->AiState.MarketRegime);
            return;
        }

        if (g_ai->ActiveReq != Http::InvalidRequestId)
            return;

        SArena_Reset(g_ai->RequestArena);
        SArena* a = g_ai->RequestArena;

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        RecomputeTechnicals(eng, instIdx);
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const TechnicalSnapshot& tech = eng->Technicals[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];
        const PaperLedger& ledger = ActiveLedger(eng);

        g_ai->TargetInstIdx = instIdx;

        SChar prompt[2560];
        if (zh)
        {
            SStr_Format(prompt,
                S("你是终末地风格 OKX 量化模拟终端中的机构级加密衍生品与现货风控战术顾问。"
                  "分析标的: instId=%s, type=%s, last=%.4f, chg24h=%.2f%%, spreadBps=%.2f, orderbookImbalance=%.1f%%, "
                  "EMA9=%.4f, EMA21=%.4f, RSI14=%.1f, ATR14=%.4f, VWAP=%.4f。"
                  "当前模拟账本 (%s): totalEquity=%.2f USDT, freeCash=%.2f USDT, openPositions=%u, unrealizedPnl=%.2f USDT。"
                  "交易员需求: %s。"
                  "请仅返回严格合法的 JSON（不要 Markdown 代码块），其中 regime、summary、title、rationale、risk 必须使用专业精炼的简体中文撰写，"
                  "而枚举字段 bias (LONG|SHORT|HEDGE)、side (BUY|SELL)、ordType (LIMIT|MARKET) 必须严格保持大写英文枚举值不变："
                  "{\"regime\":\"简短中文市场状态标签\",\"summary\":\"两句精炼的机构级中文研判\","
                  "\"signals\":[{\"title\":\"01 // 中文策略名称\",\"bias\":\"LONG|SHORT|HEDGE\",\"side\":\"BUY|SELL\","
                  "\"ordType\":\"LIMIT|MARKET\",\"confidence\":78,\"entry\":0.0,\"qty\":0.0,\"leverage\":3,\"tp\":0.0,\"sl\":0.0,"
                  "\"riskPct\":1.0,\"rationale\":\"一句中文逻辑依据\",\"risk\":\"一句中文风控纪律\"}]}"),
                spec.InstId,
                spec.Type == InstType::Swap ? S("SWAP") : S("SPOT"),
                spec.LastPrice, spec.Change24hPct, book.SpreadBps, book.ImbalancePct,
                tech.Ema9, tech.Ema21, tech.Rsi14, tech.Atr14, tech.Vwap,
                ledger.Name, ledger.TotalEquityUsdt, ledger.CashUsdt, ledger.PositionCount, ledger.TotalUnrealizedPnl,
                (userPrompt && userPrompt[0]) ? userPrompt : S("请给出 2 组经过风险校准的模拟交易策略（含入场价、仓位、止盈与止损）。"));
        }
        else
        {
            SStr_Format(prompt,
                S("You are an institutional crypto derivatives & spot risk copilot inside an Endfield-style OKX paper-trading terminal. "
                  "Analyze Market: instId=%s, type=%s, last=%.4f, chg24h=%.2f%%, spreadBps=%.2f, orderbookImbalance=%.1f%%, "
                  "EMA9=%.4f, EMA21=%.4f, RSI14=%.1f, ATR14=%.4f, VWAP=%.4f. "
                  "Portfolio (%s): totalEquity=%.2f USDT, freeCash=%.2f USDT, openPositions=%u, unrealizedPnl=%.2f USDT. "
                  "Trader request: %s. "
                  "Return STRICT JSON ONLY with schema: "
                  "{\"regime\":\"SHORT UPPERCASE TAG\",\"summary\":\"2 concise sentences\","
                  "\"signals\":[{\"title\":\"01 // SETUP NAME\",\"bias\":\"LONG|SHORT|HEDGE\",\"side\":\"BUY|SELL\","
                  "\"ordType\":\"LIMIT|MARKET\",\"confidence\":78,\"entry\":0.0,\"qty\":0.0,\"leverage\":3,\"tp\":0.0,\"sl\":0.0,"
                  "\"riskPct\":1.0,\"rationale\":\"1 sentence\",\"risk\":\"1 sentence\"}]}"),
                spec.InstId,
                spec.Type == InstType::Swap ? S("SWAP") : S("SPOT"),
                spec.LastPrice, spec.Change24hPct, book.SpreadBps, book.ImbalancePct,
                tech.Ema9, tech.Ema21, tech.Rsi14, tech.Atr14, tech.Vwap,
                ledger.Name, ledger.TotalEquityUsdt, ledger.CashUsdt, ledger.PositionCount, ledger.TotalUnrealizedPnl,
                (userPrompt && userPrompt[0]) ? userPrompt : S("Propose 2 risk-calibrated simulated setups with entry, TP and SL."));
        }

        SChar* url = SArena_PushArrayRaw<SChar>(a, 512);
        Http::Header* headers = SArena_PushArray<Http::Header>(a, 3);
        u32 headerCount = 0;

        Json::Value bodyObj = Json::MakeObject(a, 6);

        if (eng->AiCfg.Protocol == AiProtocol::GeminiNative)
        {
            SStr_Format(url, 512, S("%s/models/%s:generateContent?key=%s"),
                eng->AiCfg.BaseUrl[0] ? eng->AiCfg.BaseUrl : S("https://generativelanguage.googleapis.com/v1beta"),
                eng->AiCfg.ModelName[0] ? eng->AiCfg.ModelName : S("gemini-2.5-flash"),
                eng->AiCfg.ApiKey);

            headers[headerCount++] = { S("Content-Type"), S("application/json") };

            Json::Value part = Json::MakeObject(a, 2);
            Json::ObjectSet(a, &part, S("text"), Json::MakeString(a, prompt));
            Json::Value parts = Json::MakeArray(a, 1);
            Json::ArrayPush(a, &parts, part);
            Json::Value content = Json::MakeObject(a, 2);
            Json::ObjectSet(a, &content, S("parts"), parts);
            Json::Value contents = Json::MakeArray(a, 1);
            Json::ArrayPush(a, &contents, content);
            Json::ObjectSet(a, &bodyObj, S("contents"), contents);

            Json::Value genCfg = Json::MakeObject(a, 2);
            Json::ObjectSet(a, &genCfg, S("responseMimeType"), Json::MakeString(a, S("application/json")));
            Json::ObjectSet(a, &genCfg, S("temperature"), Json::MakeNumber(0.25));
            Json::ObjectSet(a, &bodyObj, S("generationConfig"), genCfg);
        }
        else
        {
            // Strip trailing slash from BaseUrl if present
            SChar cleanBase[192];
            SStr_Copy(cleanBase, eng->AiCfg.BaseUrl[0] ? eng->AiCfg.BaseUrl : S("https://api.openai.com/v1"));
            const u32 bLen = SStr_Length(cleanBase);
            if (bLen > 1 && cleanBase[bLen - 1] == u'/') cleanBase[bLen - 1] = u'\0';
            SStr_Format(url, 512, S("%s/chat/completions"), cleanBase);

            headers[headerCount++] = { S("Content-Type"), S("application/json") };
            if (eng->AiCfg.ApiKey[0])
            {
                SChar* authVal = SArena_PushArrayRaw<SChar>(a, 240);
                SStr_Format(authVal, 240, S("Bearer %s"), eng->AiCfg.ApiKey);
                headers[headerCount++] = { S("Authorization"), authVal };
            }

            Json::ObjectSet(a, &bodyObj, S("model"),
                Json::MakeString(a, eng->AiCfg.ModelName[0] ? eng->AiCfg.ModelName : S("gpt-4o-mini")));
            Json::ObjectSet(a, &bodyObj, S("temperature"), Json::MakeNumber(0.25));

            Json::Value msg = Json::MakeObject(a, 2);
            Json::ObjectSet(a, &msg, S("role"), Json::MakeString(a, S("user")));
            Json::ObjectSet(a, &msg, S("content"), Json::MakeString(a, prompt));
            Json::Value msgs = Json::MakeArray(a, 1);
            Json::ArrayPush(a, &msgs, msg);
            Json::ObjectSet(a, &bodyObj, S("messages"), msgs);
        }

        const SChar* json16 = Json::Serialize(a, bodyObj, false);
        const u32 len16 = SStr_Length(json16);
        const u32 cap8 = len16 * 3 + 16;
        g_ai->RequestBodyUtf8 = SArena_PushArrayRaw<char>(a, cap8);
        const u32 len8 = SStr_ToUtf8(json16, len16, g_ai->RequestBodyUtf8, cap8);

        Http::Request req = {};
        req.Method = Http::Method::Post;
        req.Url = url;
        req.Headers = headers;
        req.HeaderCount = headerCount;
        req.Body = g_ai->RequestBodyUtf8;
        req.BodyLengthBytes = len8;
        req.ResponseCallback = OnLlmHttpResponse;
        req.UserData = g_ai;

        eng->AiState.Busy = true;
        SStr_Copy(eng->AiState.LastSourceLabel, zh ? S("推演中 // 大模型请求在途") : S("SCANNING // LLM IN FLIGHT"));
        g_ai->ActiveReq = Http::Start(req);
        if (g_ai->ActiveReq == Http::InvalidRequestId)
        {
            eng->AiState.Busy = false;
            RunLocalQuantAnalysis(eng, zh ? S("HTTP 初始化回退 // 本地量化") : S("HTTP INIT FALLBACK // LOCAL QUANT"));
        }
    }

    bool IsRequestInFlight()
    {
        return g_ai && g_ai->ActiveReq != Http::InvalidRequestId;
    }
}
