#include "loopui/loopui.h"
#include "services/ai/ai_internal.h"

#include <stdlib.h>
#include <type_traits>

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

        static_assert(std::is_trivially_destructible_v<CopilotRuntime>, "CopilotRuntime must remain POD");

        CopilotRuntime* g_ai = nullptr;

        f64 ReadNumFlex(const Json::Value* v, f64 fallback)
        {
            if (!v) return fallback;
            if (Json::IsNumber(v)) return Json::AsNumber(v, fallback);
            if (Json::IsString(v) && v->StringValue.Chars && v->StringValue.Length > 0)
            {
                char tmp[64] = {};
                const u32 n = v->StringValue.Length < 60 ? v->StringValue.Length : 60;
                for (u32 i = 0; i < n; i++)
                    tmp[i] = v->StringValue.Chars[i] < 128 ? (char)v->StringValue.Chars[i] : ' ';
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

        bool ApplyParsedAiJson(SArena* arena, EngineState* eng, u32 instIdx, const SChar* jsonText, u32 jsonLen, const SChar* sourceBadge)
        {
            bool ok = false;
            const Json::Value root = Json::Parse(arena, jsonText, jsonLen, &ok);
            if (!ok || !Json::IsObject(&root)) return false;

            const bool zh = (eng->Language == UiLang::ZhCN);
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            AiCopilotState& st = eng->AiState;

            SStr_Copy(st.LastSourceLabel, sourceBadge);
            if (const SChar* reg = Json::AsString(Json::Get(&root, S("regime"))); reg && reg[0]) SStr_Copy(st.MarketRegime, reg);
            if (const SChar* sum = Json::AsString(Json::Get(&root, S("summary"))); sum && sum[0]) SStr_Copy(st.Summary, sum);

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

                    const SChar* title = Json::AsString(Json::Get(js, S("title")), zh ? S("AI 战术策略") : S("AI TACTICAL SETUP"));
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

                    card.EntryPrice = Detail::RoundToTick(ReadNumFlex(Json::Get(js, S("entry")), spec.LastPrice), spec.TickSize);
                    card.Quantity =
                        Detail::MaxD(spec.LotSize, ReadNumFlex(Json::Get(js, S("qty")),
                                                               Detail::MaxD(spec.LotSize, 1000.0 / Detail::MaxD(1.0, spec.LastPrice))));
                    card.Leverage = spec.Type == InstType::Spot
                                        ? 1.0
                                        : Detail::MaxD(1.0, Detail::MinD(20.0, ReadNumFlex(Json::Get(js, S("leverage")), 3.0)));
                    card.TpPrice = Detail::RoundToTick(Detail::MaxD(0.0, ReadNumFlex(Json::Get(js, S("tp")), 0.0)), spec.TickSize);
                    card.SlPrice = Detail::RoundToTick(Detail::MaxD(0.0, ReadNumFlex(Json::Get(js, S("sl")), 0.0)), spec.TickSize);
                    card.RiskEquityPct = Detail::MaxD(0.1, Detail::MinD(25.0, ReadNumFlex(Json::Get(js, S("riskPct")), 1.0)));

                    SStr_Copy(card.Rationale,
                              Json::AsString(Json::Get(js, S("rationale")),
                                             zh ? S("基于多周期均线结构与盘口流动性失衡推演。")
                                                : S("Signal derived from multi-timeframe structure & orderbook liquidity.")));
                    SStr_Copy(card.RiskNote,
                              Json::AsString(Json::Get(js, S("risk")), zh ? S("严格执行硬止损纪律，避免高杠杆过度暴露。")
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
                if (const Json::Value* choices = Json::Get(&envelope, S("choices"));
                    Json::IsArray(choices) && choices->ArrayValue.Count > 0)
                {
                    const Json::Value* first = &choices->ArrayValue.Items[0];
                    if (const Json::Value* msg = Json::Get(first, S("message")); Json::IsObject(msg))
                        contentText = Json::AsString(Json::Get(msg, S("content")), nullptr);
                }
                // 2. Gemini native: candidates[0].content.parts[0].text
                if (!contentText)
                {
                    if (const Json::Value* cands = Json::Get(&envelope, S("candidates"));
                        Json::IsArray(cands) && cands->ArrayValue.Count > 0)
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
    } // namespace

    void Initialize(SArena* permanentArena, EngineState* eng)
    {
        g_ai = SArena_Push<CopilotRuntime>(permanentArena);
        g_ai->Engine = eng;
        g_ai->ActiveReq = Http::InvalidRequestId;
        g_ai->RequestArena = SArena_Create({.Name = "ai_http_payload", .Reserve = 4ull << 20});

        RunLocalQuantAnalysis(eng, eng->Language == UiLang::ZhCN ? S("量化战术引擎 // 就绪") : S("QUANT ENGINE // READY"));
    }

    void Shutdown()
    {
        if (g_ai)
        {
            if (g_ai->ActiveReq != Http::InvalidRequestId) Http::Cancel(g_ai->ActiveReq);
            if (g_ai->RequestArena) SArena_Release(g_ai->RequestArena);
            g_ai = nullptr;
        }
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

        if (g_ai->ActiveReq != Http::InvalidRequestId) return;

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
                          "请仅返回严格合法的 JSON（不要 Markdown 代码块），其中 regime、summary、title、rationale、risk "
                          "必须使用专业精炼的简体中文撰写，"
                          "而枚举字段 bias (LONG|SHORT|HEDGE)、side (BUY|SELL)、ordType (LIMIT|MARKET) 必须严格保持大写英文枚举值不变："
                          "{\"regime\":\"简短中文市场状态标签\",\"summary\":\"两句精炼的机构级中文研判\","
                          "\"signals\":[{\"title\":\"01 // 中文策略名称\",\"bias\":\"LONG|SHORT|HEDGE\",\"side\":\"BUY|SELL\","
                          "\"ordType\":\"LIMIT|MARKET\",\"confidence\":78,\"entry\":0.0,\"qty\":0.0,\"leverage\":3,\"tp\":0.0,\"sl\":0.0,"
                          "\"riskPct\":1.0,\"rationale\":\"一句中文逻辑依据\",\"risk\":\"一句中文风控纪律\"}]}"),
                        spec.InstId, spec.Type == InstType::Swap ? S("SWAP") : S("SPOT"), spec.LastPrice, spec.Change24hPct, book.SpreadBps,
                        book.ImbalancePct, tech.Ema9, tech.Ema21, tech.Rsi14, tech.Atr14, tech.Vwap, ledger.Name, ledger.TotalEquityUsdt,
                        ledger.CashUsdt, ledger.PositionCount, ledger.TotalUnrealizedPnl,
                        (userPrompt && userPrompt[0]) ? userPrompt
                                                      : S("请给出 2 组经过风险校准的模拟交易策略（含入场价、仓位、止盈与止损）。"));
        }
        else
        {
            SStr_Format(
                prompt,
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
                spec.InstId, spec.Type == InstType::Swap ? S("SWAP") : S("SPOT"), spec.LastPrice, spec.Change24hPct, book.SpreadBps,
                book.ImbalancePct, tech.Ema9, tech.Ema21, tech.Rsi14, tech.Atr14, tech.Vwap, ledger.Name, ledger.TotalEquityUsdt,
                ledger.CashUsdt, ledger.PositionCount, ledger.TotalUnrealizedPnl,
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
                        eng->AiCfg.ModelName[0] ? eng->AiCfg.ModelName : S("gemini-2.5-flash"), eng->AiCfg.ApiKey);

            headers[headerCount++] = {S("Content-Type"), S("application/json")};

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

            headers[headerCount++] = {S("Content-Type"), S("application/json")};
            if (eng->AiCfg.ApiKey[0])
            {
                SChar* authVal = SArena_PushArrayRaw<SChar>(a, 240);
                SStr_Format(authVal, 240, S("Bearer %s"), eng->AiCfg.ApiKey);
                headers[headerCount++] = {S("Authorization"), authVal};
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
} // namespace Trade::Ai
