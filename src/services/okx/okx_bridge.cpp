#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <cmath>
#include <stdint.h>
#include <string.h>
#include <time.h>

namespace Trade::Bridge
{
    namespace
    {
        Detail::WsBridgeState* g_ws = nullptr;
        u64 g_maxLiveMarketTsMs = 0;
        u64 g_maxLiveMarketAnchorUs = 0;
        u64 g_lastLiveAutoSyncUs = 0;
        bool g_wasLiveMode = false;
        bool g_initialLiveAutoSyncTried = false;
        u8 g_lastAutoSyncAuthSig = 0xFFu;

        void SubSetAddUnique(Detail::WsSubSet* set, const char* channel, const SChar* instIdSChar)
        {
            if (!set || set->Count >= Detail::MaxWsSubArgs || !channel || !channel[0] || !instIdSChar || !instIdSChar[0]) return;
            Detail::WsSubArg candidate = {};
            u32 cLen = 0;
            Detail::AppendAscii(candidate.Channel, sizeof(candidate.Channel), &cLen, channel);
            Detail::CopySCharToSafeAscii(instIdSChar, candidate.InstId, sizeof(candidate.InstId));
            if (!candidate.InstId[0] || Detail::SubSetContains(*set, candidate)) return;
            set->Args[set->Count++] = candidate;
        }

        void OnWsUiWake(void*)
        {
            if (g_ws) SAtomicStore(&g_ws->WakePending, 0);
        }

        void MaybeAutoSyncLiveAccount(EngineState* eng, u64 frameTimeUs)
        {
            if (!eng || eng->Mode != TradingMode::Live)
            {
                g_wasLiveMode = false;
                return;
            }

            const bool justEnteredLive = !g_wasLiveMode;
            g_wasLiveMode = true;

            const u8 authSig =
                (u8)((u8)eng->Prefs.AuthMode | (u8)((u8)eng->Prefs.Site << 2) | (eng->RealOkx.HasSavedApiCreds ? 0x80u : 0u));
            const bool authChanged = (authSig != g_lastAutoSyncAuthSig);
            if (authChanged)
            {
                g_lastAutoSyncAuthSig = authSig;
                g_initialLiveAutoSyncTried = false;
            }

            const u64 recordedSyncUs = eng->RealOkx.LastSyncEpochSec * 1000000ull;
            if (recordedSyncUs > g_lastLiveAutoSyncUs && recordedSyncUs <= frameTimeUs)
            {
                g_lastLiveAutoSyncUs = recordedSyncUs;
            }

            if (IsOkxSyncInFlight() || IsOkxOAuthInFlight()) return;

            const bool authEligible = (eng->Prefs.AuthMode == OkxAuthMode::ApiKey && eng->RealOkx.HasSavedApiCreds) ||
                                      (eng->Prefs.AuthMode == OkxAuthMode::CliOAuth && !eng->RealOkx.OAuthLoginPending);
            if (!authEligible) return;

            constexpr u64 c_liveRefreshIntervalUs = 30000000ull; // 30s periodic read-only refresh / retry

            if (!eng->RealOkx.Synced && !g_initialLiveAutoSyncTried)
            {
                const u64 sinceLastTryUs = frameTimeUs >= g_lastLiveAutoSyncUs ? (frameTimeUs - g_lastLiveAutoSyncUs) : 0ull;
                if (authChanged || g_lastLiveAutoSyncUs == 0 || (justEnteredLive && sinceLastTryUs >= c_liveRefreshIntervalUs))
                {
                    g_initialLiveAutoSyncTried = true;
                    g_lastLiveAutoSyncUs = frameTimeUs;
                    RequestOkxAccountSync(eng);
                    return;
                }
            }

            const u64 elapsedUs = frameTimeUs >= g_lastLiveAutoSyncUs ? (frameTimeUs - g_lastLiveAutoSyncUs) : 0ull;
            if (elapsedUs >= c_liveRefreshIntervalUs)
            {
                g_initialLiveAutoSyncTried = true;
                g_lastLiveAutoSyncUs = frameTimeUs;
                if (eng->Prefs.AuthMode == OkxAuthMode::ApiKey)
                    Detail::ApiRequestAccountSync(eng, true);
                else
                    Detail::CliRequestReadOnlySync(eng, true);
            }
            else
            {
                UI::RequestFrameAfter(c_liveRefreshIntervalUs - elapsedUs);
            }
        }

        u32 DrainStagedWsEvents(EngineState* eng, u64 frameTimeUs)
        {
            if (!g_ws) return 0;
            Detail::MarketPollContext* mkt = Detail::GetMarketPollContext();

            u32 drained = 0;
            u64 latestTsMs = 0;
            bool touchedTech[MaxInstruments] = {};

            for (;;)
            {
                Detail::WsEvent batch[8];
                u32 batchCount = 0;

                SLockAcquire(&g_ws->QueueLock);
                while (batchCount < 8 && g_ws->QueueHead != g_ws->QueueTail)
                {
                    batch[batchCount++] = g_ws->Queue[g_ws->QueueHead];
                    g_ws->QueueHead = (g_ws->QueueHead + 1) % Detail::MaxStagedWsEvents;
                }
                SLockRelease(&g_ws->QueueLock);

                if (batchCount == 0) break;

                for (u32 b = 0; b < batchCount; b++)
                {
                    const Detail::WsEvent& ev = batch[b];
                    drained++;
                    if (ev.Kind != Detail::WsEventKind::Candle && ev.TsMs >= Detail::MinValidEpochMs && ev.TsMs > latestTsMs)
                    {
                        latestTsMs = ev.TsMs;
                    }

                    switch (ev.Kind)
                    {
                    case Detail::WsEventKind::Ticker:
                    {
                        bool touchedSel = false;
                        Detail::ApplyTickerToEngine(eng, ev.InstId, ev.IsSwap, ev.Ticker.Last, ev.Ticker.Open24h, ev.Ticker.High24h,
                                                    ev.Ticker.Low24h, ev.Ticker.Vol24hRaw, ev.Ticker.VolCcy24hRaw, ev.TsMs, true,
                                                    &touchedSel);
                        if (touchedSel && eng->SelectedInstrument < MaxInstruments) touchedTech[eng->SelectedInstrument] = true;
                        break;
                    }
                    case Detail::WsEventKind::Book:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            Detail::ApplyRawBookToEngine(eng, (u32)idx, ev.Book.AskPx, ev.Book.AskRawSz, ev.Book.AskCount, ev.Book.BidPx,
                                                         ev.Book.BidRawSz, ev.Book.BidCount, ev.TsMs, false);
                        }
                        break;
                    }
                    case Detail::WsEventKind::Trade:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            bool touchedCandles = false;
                            Detail::ApplyLiveTradeToEngine(eng, (u32)idx, ev.Trade.Price, ev.Trade.RawSize, ev.Trade.Side, ev.TsMs,
                                                           ev.Trade.TradeId, true, &touchedCandles);
                            if (touchedCandles) touchedTech[idx] = true;
                        }
                        break;
                    }
                    case Detail::WsEventKind::MarkPrice:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0 && ev.Aux.Val1 > 0.0)
                        {
                            Detail::SyncMarketPollSlot(mkt, eng, (u32)idx);
                            eng->Instruments[idx].MarkPrice = ev.Aux.Val1;
                            if (mkt) mkt->HasLiveMarkPrice[idx] = true;
                        }
                        break;
                    }
                    case Detail::WsEventKind::IndexPrice:
                    {
                        if (ev.Aux.Val1 > 0.0)
                        {
                            SChar idxBase[16] = {};
                            Detail::ExtractBaseBeforeDash(ev.InstId, idxBase, 16);
                            if (idxBase[0])
                            {
                                for (u32 i = 0; i < eng->InstrumentCount; i++)
                                {
                                    if (SStr_CompareIgnoreCaseAscii(eng->Instruments[i].BaseCcy, idxBase) == 0)
                                    {
                                        Detail::SyncMarketPollSlot(mkt, eng, i);
                                        eng->Instruments[i].IndexPrice = ev.Aux.Val1;
                                        if (mkt) mkt->HasLiveIndexPrice[i] = true;
                                    }
                                }
                            }
                        }
                        break;
                    }
                    case Detail::WsEventKind::FundingRate:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            InstrumentSpec& s = eng->Instruments[idx];
                            s.FundingRate = ev.Aux.Val1;
                            s.NextFundingRate = ev.HasAux2 ? ev.Aux.Val2 : ev.Aux.Val1;
                            if (ev.Aux.TimeMs >= Detail::MinValidEpochMs) s.NextFundingTimeMs = ev.Aux.TimeMs;
                            if (mkt) mkt->HasLiveSwapAux[idx] = true;
                        }
                        break;
                    }
                    case Detail::WsEventKind::OpenInterest:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            InstrumentSpec& s = eng->Instruments[idx];
                            const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
                            const f64 oiBase = ev.Aux.Val1 > 0.0 ? ev.Aux.Val1 : (ev.Aux.Val3 * ctVal);
                            if (oiBase > 0.0)
                            {
                                s.OpenInterestBase = oiBase;
                                s.OpenInterestUsd = ev.Aux.Val2 > 0.0 ? ev.Aux.Val2 : (oiBase * s.LastPrice);
                                if (mkt) mkt->HasLiveSwapAux[idx] = true;
                            }
                        }
                        break;
                    }
                    case Detail::WsEventKind::Candle:
                    {
                        if (SStr_Compare(ev.BarName, BarIntervalName(eng->SelectedBarIndex)) != 0) break;
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx < 0) break;

                        const u32 instIdx = (u32)idx;
                        Detail::SyncMarketPollSlot(mkt, eng, instIdx);
                        InstrumentSpec& s = eng->Instruments[instIdx];
                        CandleBar bar = ev.Candle;
                        if (s.Type == InstType::Swap && !ev.HasAux2)
                        {
                            const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
                            bar.Volume *= ctVal;
                        }

                        u32 cc = eng->CandleCounts[instIdx];
                        if (mkt && mkt->HasLiveCandles[instIdx] && eng->HasLiveCandles[instIdx] && cc > 0)
                        {
                            CandleBar& tip = eng->Candles[instIdx][cc - 1];
                            const bool freshWsTrade = mkt->LastWsTradeUs[instIdx] > 0 && (frameTimeUs >= mkt->LastWsTradeUs[instIdx]) &&
                                                      (frameTimeUs - mkt->LastWsTradeUs[instIdx] < 2000000ull);
                            if (bar.TimestampMs == tip.TimestampMs)
                            {
                                tip.Open = bar.Open;
                                tip.High = Detail::MaxF64(bar.High, tip.High);
                                tip.Low = (tip.Low > 0.0) ? Detail::MinF64(bar.Low, tip.Low) : bar.Low;
                                tip.Volume = Detail::MaxF64(bar.Volume, tip.Volume);
                                if (!freshWsTrade && bar.Close > 0.0)
                                {
                                    tip.Close = bar.Close;
                                    s.LastPrice = bar.Close;
                                    if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = bar.Close;
                                }
                                touchedTech[instIdx] = true;
                            }
                            else if (bar.TimestampMs > tip.TimestampMs)
                            {
                                if (!freshWsTrade && bar.Close > 0.0)
                                {
                                    s.LastPrice = bar.Close;
                                    if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = bar.Close;
                                }
                                if (cc < MaxCandles)
                                {
                                    eng->Candles[instIdx][cc] = bar;
                                    eng->CandleCounts[instIdx] = cc + 1;
                                }
                                else
                                {
                                    memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][1], (MaxCandles - 1) * sizeof(CandleBar));
                                    eng->Candles[instIdx][MaxCandles - 1] = bar;
                                }
                                touchedTech[instIdx] = true;
                            }
                            else if (cc >= 2 && bar.TimestampMs == eng->Candles[instIdx][cc - 2].TimestampMs)
                            {
                                eng->Candles[instIdx][cc - 2] = bar;
                                touchedTech[instIdx] = true;
                            }
                        }
                        else if (mkt && !eng->HasLiveCandles[instIdx])
                        {
                            if (bar.Close > 0.0 && !mkt->HasLiveTicker[instIdx] && !eng->HasLiveBook[instIdx] &&
                                !mkt->HasLiveTrades[instIdx])
                            {
                                s.LastPrice = bar.Close;
                                if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = bar.Close;
                            }
                            if (instIdx == eng->SelectedInstrument && mkt->CandleReq == Http::InvalidRequestId)
                            {
                                const u64 elapsedCandleUs =
                                    frameTimeUs >= mkt->LastCandlePollUs ? (frameTimeUs - mkt->LastCandlePollUs) : 0ull;
                                if (elapsedCandleUs >= 3000000ull)
                                {
                                    mkt->LastCandlePollUs = frameTimeUs;
                                    Detail::StartCandleSnapshotRequest(mkt, eng, s);
                                }
                                else
                                {
                                    UI::RequestFrameAfter(3000000ull - elapsedCandleUs);
                                }
                            }
                        }
                        break;
                    }
                    }
                }
            }

            if (drained > 0)
            {
                eng->WsTickCount += drained;
                Detail::NoteLiveMarketTimestampMs(eng, latestTsMs);
                const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0u;
                if (mkt && selIdx < eng->InstrumentCount && mkt->LastMomUpdateUs[selIdx] > 0 &&
                    frameTimeUs > mkt->LastMomUpdateUs[selIdx] + 250000ull)
                {
                    const f64 dtSec = Detail::MinF64(10.0, (f64)(frameTimeUs - mkt->LastMomUpdateUs[selIdx]) * 1e-6);
                    const f64 decay = std::exp(-dtSec / 1.8);
                    mkt->LastMomUpdateUs[selIdx] = frameTimeUs;
                    eng->Instruments[selIdx].MomentumBps = (f32)((f64)eng->Instruments[selIdx].MomentumBps * decay);
                    eng->Instruments[selIdx].TradeRateTps = (f32)((f64)eng->Instruments[selIdx].TradeRateTps * decay);
                    mkt->MomBuyVol[selIdx] *= decay;
                    mkt->MomSellVol[selIdx] *= decay;
                }
                for (u32 i = 0; i < eng->InstrumentCount; i++)
                {
                    if (touchedTech[i]) RecomputeTechnicals(eng, i);
                }
                StepMarketAndMatching(eng, Detail::EffectiveMarketNowSec(frameTimeUs));
            }
            else
            {
                SAtomicExchange(&g_ws->StatusChanged, 0);
            }

            return drained;
        }
    } // namespace

    namespace Detail
    {
        bool SubArgEquals(const WsSubArg& a, const WsSubArg& b)
        {
            return strcmp(a.Channel, b.Channel) == 0 && strcmp(a.InstId, b.InstId) == 0;
        }

        bool SubSetContains(const WsSubSet& set, const WsSubArg& arg)
        {
            for (u32 i = 0; i < set.Count; i++)
            {
                if (SubArgEquals(set.Args[i], arg)) return true;
            }
            return false;
        }

        bool SubSetEquals(const WsSubSet& a, const WsSubSet& b)
        {
            if (a.Count != b.Count) return false;
            for (u32 i = 0; i < a.Count; i++)
            {
                if (!SubArgEquals(a.Args[i], b.Args[i])) return false;
            }
            return true;
        }

        void BuildDesiredSubscriptions(const EngineState* eng, WsSubSet* outPub, WsSubSet* outBiz)
        {
            *outPub = {};
            *outBiz = {};
            if (!eng || eng->InstrumentCount == 0) return;

            const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
            const InstrumentSpec& sel = eng->Instruments[selIdx];

            // 1. Highest priority: SelectedInstrument live channels (10ms BBO + 50-level L2 books + public trades tape + tickers + mark/index)
            SubSetAddUnique(outPub, "tickers", sel.InstId);
            SubSetAddUnique(outPub, "bbo-tbt", sel.InstId);
            SubSetAddUnique(outPub, "books", sel.InstId);
            SubSetAddUnique(outPub, "trades", sel.InstId);
            SubSetAddUnique(outPub, "mark-price", sel.InstId);

            SChar indexId[32];
            if (sel.BaseCcy[0])
                SStr_Format(indexId, S("%s-USDT"), sel.BaseCcy);
            else
            {
                SChar extracted[16];
                ExtractBaseBeforeDash(sel.InstId, extracted, 16);
                SStr_Format(indexId, S("%s-USDT"), extracted);
            }
            SubSetAddUnique(outPub, "index-tickers", indexId);

            if (sel.Type == InstType::Swap)
            {
                SubSetAddUnique(outPub, "funding-rate", sel.InstId);
                SubSetAddUnique(outPub, "open-interest", sel.InstId);
            }

            // 2. Second priority: keep active SimLedger open positions & resting limit orders live even if removed from watchlist
            for (u32 p = 0; p < eng->SimLedger.PositionCount; p++)
            {
                const PaperPosition& pos = eng->SimLedger.Positions[p];
                SubSetAddUnique(outPub, "tickers", pos.InstId);
                if (pos.Type == InstType::Swap) SubSetAddUnique(outPub, "mark-price", pos.InstId);
            }
            for (u32 o = 0; o < eng->SimLedger.OpenOrderCount; o++)
            {
                const PaperOrder& ord = eng->SimLedger.OpenOrders[o];
                if (ord.Status == OrderStatus::Open) SubSetAddUnique(outPub, "tickers", ord.InstId);
            }

            // 3. Third priority: all watchlist instruments
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist) SubSetAddUnique(outPub, "tickers", eng->Instruments[i].InstId);
            }

            char candleChan[24] = {};
            u32 chanLen = 0;
            AppendAscii(candleChan, sizeof(candleChan), &chanLen, "candle");
            char barAscii[12] = {};
            CopySCharToSafeAscii(BarIntervalName(eng->SelectedBarIndex), barAscii, sizeof(barAscii));
            AppendAscii(candleChan, sizeof(candleChan), &chanLen, barAscii);
            SubSetAddUnique(outBiz, candleChan, sel.InstId);
        }

        void RetainWsBridgeState(WsBridgeState* ws)
        {
            if (ws) SAtomicFetchAdd(&ws->StateRefs, 1u);
        }

        void ReleaseWsBridgeState(WsBridgeState* ws)
        {
            if (!ws) return;
            if (SAtomicFetchAdd(&ws->StateRefs, ~0u) == 1u)
            {
                SArena* stateArena = ws->StateArena;
                if (stateArena) SArena_Release(stateArena);
            }
        }

        void NotifyWsUiThread(WsBridgeState* ws)
        {
            if (!ws || SAtomicLoad(&ws->StopRequested) != 0) return;
            EventQueue::Queue* q = ws->UiQueue;
            if (q && SAtomicCompareExchange(&ws->WakePending, 0, 1)) EventQueue::Call(q, OnWsUiWake, nullptr);
        }

        void EnqueueWsEvent(WsBridgeState* ws, const WsEvent& ev)
        {
            if (!ws || SAtomicLoad(&ws->StopRequested) != 0) return;
            SLockAcquire(&ws->QueueLock);
            const u32 nextTail = (ws->QueueTail + 1) % MaxStagedWsEvents;
            if (nextTail == ws->QueueHead) ws->QueueHead = (ws->QueueHead + 1) % MaxStagedWsEvents;
            ws->Queue[ws->QueueTail] = ev;
            ws->QueueTail = nextTail;
            SLockRelease(&ws->QueueLock);
            NotifyWsUiThread(ws);
        }

        void NoteLiveMarketTimestampMs(EngineState* eng, u64 tsMs)
        {
            if (tsMs >= MinValidEpochMs && tsMs > g_maxLiveMarketTsMs)
            {
                g_maxLiveMarketTsMs = tsMs;
                g_maxLiveMarketAnchorUs = UI::GetFrameTimeUs();
            }
            if (eng && g_maxLiveMarketTsMs > 0)
            {
                eng->LastMarketUpdateMs = g_maxLiveMarketTsMs;
            }
        }

        u64 GetMaxLiveMarketTimestampMs()
        {
            return g_maxLiveMarketTsMs;
        }

        u64 EffectiveMarketNowSec(u64 fallbackFrameTimeUs)
        {
            if (!UI::IsAutomated())
            {
                if (g_maxLiveMarketTsMs >= MinValidEpochMs)
                {
                    const u64 deltaMs =
                        fallbackFrameTimeUs > g_maxLiveMarketAnchorUs ? (fallbackFrameTimeUs - g_maxLiveMarketAnchorUs) / 1000ull : 0ull;
                    return (g_maxLiveMarketTsMs + deltaMs) / 1000ull;
                }
                const time_t wallSec = ::time(nullptr);
                if (wallSec >= 1700000000) return (u64)wallSec;
            }
            return fallbackFrameTimeUs / 1000000ull;
        }

        void NoteLiveAccountSyncAttempt(u64 attemptTimeUs)
        {
            if (attemptTimeUs > g_lastLiveAutoSyncUs) g_lastLiveAutoSyncUs = attemptTimeUs;
        }

        void ResetLiveAutoSyncState()
        {
            g_initialLiveAutoSyncTried = false;
            g_lastAutoSyncAuthSig = 0xFFu;
            g_lastLiveAutoSyncUs = 0;
        }
    } // namespace Detail

    void Initialize(SArena* permanentArena, EngineState* eng)
    {
        Detail::CliInitialize(permanentArena, eng);
        Detail::ApiInitialize(permanentArena, eng);
        Detail::RestInitialize(permanentArena, eng);

        static_assert(sizeof(Detail::WsBridgeState) <= 2 * 1024 * 1024, "WsBridgeState must fit within okx_ws_state arena reserve");
        SArena* wsStateArena = SArena_Create({.Name = "okx_ws_state", .Reserve = 4 * 1024 * 1024, .Flags = SArenaFlag::Untracked});
        g_ws = SArena_Push<Detail::WsBridgeState>(wsStateArena);
        g_ws->StateArena = wsStateArena;
        g_ws->StateRefs = 1u;
        g_ws->Engine = eng;
        g_maxLiveMarketTsMs = 0;
        g_maxLiveMarketAnchorUs = 0;
        g_lastLiveAutoSyncUs = 0;
        g_wasLiveMode = false;
        g_initialLiveAutoSyncTried = false;
        g_lastAutoSyncAuthSig = 0xFFu;

        if (UI::IsAutomated())
        {
            eng->MarketStreamMode = StreamMode::OfflineSim;
            eng->LiveServerEpochMs = 0;
            return;
        }

        eng->MarketStreamMode = StreamMode::RestPolling;
        g_ws->UiQueue = EventQueue::Current();

        Detail::BuildDesiredSubscriptions(eng, &g_ws->DesiredPub, &g_ws->DesiredBiz);
        g_ws->CachedDesiredPub = g_ws->DesiredPub;
        g_ws->CachedDesiredBiz = g_ws->DesiredBiz;
        g_ws->DesiredGen = 1;

        Detail::WsPlatformInitialize(wsStateArena, g_ws);

        RequestCatalogRefresh(eng);
        RequestMarketRefresh(eng, true);
        if (Detail::MarketPollContext* mkt = Detail::GetMarketPollContext())
        {
            const u64 initTimeUs = UI::GetFrameTimeUs();
            mkt->LastPolledInst = eng->SelectedInstrument;
            mkt->LastPolledBar = eng->SelectedBarIndex;
            mkt->LastFastPollUs = initTimeUs;
            mkt->LastCandlePollUs = initTimeUs;
        }
    }

    void Shutdown()
    {
        Detail::CliBeginShutdownCancel();
        Detail::ApiBeginShutdownCancel();

        Detail::WsBridgeState* ws = g_ws;
        g_ws = nullptr;
        if (ws)
        {
            SAtomicStore(&ws->StopRequested, 1);
            SEventSignal(&ws->ControlWakeEvent);
            Detail::WsPlatformShutdown(ws);
            Detail::ReleaseWsBridgeState(ws);
        }

        Detail::CliFinishShutdown();
        Detail::ApiFinishShutdown();
        Detail::RestShutdown();
        g_maxLiveMarketTsMs = 0;
        g_maxLiveMarketAnchorUs = 0;
        g_lastLiveAutoSyncUs = 0;
        g_wasLiveMode = false;
        g_initialLiveAutoSyncTried = false;
        g_lastAutoSyncAuthSig = 0xFFu;
    }

    void RequestCatalogRefresh(EngineState* eng)
    {
        Detail::RestRequestCatalogRefresh(eng);
    }

    void RequestMarketRefresh(EngineState* eng, bool includeCandles)
    {
        Detail::RestRequestMarketRefresh(eng, includeCandles);
    }

    void RequestMoreHistory(EngineState* eng, u32 instIdx)
    {
        Detail::RestRequestMoreHistory(eng, instIdx);
    }

    void Tick(EngineState* eng, u64 frameTimeUs)
    {
        if (!eng) return;
        Detail::MarketPollContext* mkt = Detail::GetMarketPollContext();
        if (UI::IsAutomated() || !mkt)
        {
            eng->MarketStreamMode = StreamMode::OfflineSim;
            eng->LiveServerEpochMs = 0;
            return;
        }

        // Sync desired WebSocket subscriptions whenever SelectedInstrument, SelectedBarIndex, Ledger, or Watchlist changes
        if (g_ws)
        {
            Detail::WsSubSet desiredPub = {};
            Detail::WsSubSet desiredBiz = {};
            Detail::BuildDesiredSubscriptions(eng, &desiredPub, &desiredBiz);

            if (!Detail::SubSetEquals(desiredPub, g_ws->CachedDesiredPub) || !Detail::SubSetEquals(desiredBiz, g_ws->CachedDesiredBiz))
            {
                g_ws->CachedDesiredPub = desiredPub;
                g_ws->CachedDesiredBiz = desiredBiz;

                SLockAcquire(&g_ws->SubLock);
                g_ws->DesiredPub = desiredPub;
                g_ws->DesiredBiz = desiredBiz;
                g_ws->DesiredGen++;
                SLockRelease(&g_ws->SubLock);

                SEventSignal(&g_ws->ControlWakeEvent);
            }
        }

        DrainStagedWsEvents(eng, frameTimeUs);
        if (g_ws && SAtomicExchange(&g_ws->BookRestRefreshNeeded, 0u) != 0)
        {
            Detail::RestRequestSelectedBook(eng);
        }
        if (g_maxLiveMarketTsMs > 0)
        {
            eng->LastMarketUpdateMs = g_maxLiveMarketTsMs;
        }
        eng->LiveServerEpochMs =
            g_maxLiveMarketTsMs > 0
                ? (g_maxLiveMarketTsMs + (frameTimeUs > g_maxLiveMarketAnchorUs ? (frameTimeUs - g_maxLiveMarketAnchorUs) / 1000ull : 0ull))
                : ((u64)::time(nullptr) * 1000ull);

        // Seamless read-only Live mode initial auto-connect + 30s background account refresh
        MaybeAutoSyncLiveAccount(eng, frameTimeUs);

        const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const bool wsLive = IsWebSocketConnected();
        if (wsLive)
        {
            const bool wasOfflineFallback = mkt->OfflineFallbackActive;
            mkt->OfflineFallbackActive = false;
            eng->MarketStreamMode = StreamMode::WebSocketLive;
            if (eng->InstrumentCount > 0 && !eng->HasLiveCandles[selIdx] && mkt->CandleReq == Http::InvalidRequestId)
            {
                const u64 elapsedCandleUs = frameTimeUs >= mkt->LastCandlePollUs ? (frameTimeUs - mkt->LastCandlePollUs) : 0ull;
                if (wasOfflineFallback || elapsedCandleUs >= 3000000ull)
                {
                    mkt->LastCandlePollUs = frameTimeUs;
                    Detail::StartCandleSnapshotRequest(mkt, eng, eng->Instruments[selIdx]);
                }
                else
                {
                    UI::RequestFrameAfter(3000000ull - elapsedCandleUs);
                }
            }
        }
        else if (mkt->OfflineFallbackActive && !eng->HasLiveCandles[selIdx])
        {
            eng->MarketStreamMode = StreamMode::OfflineSim;
        }
        else
        {
            eng->MarketStreamMode = StreamMode::RestPolling;
        }

        const bool barChanged = (mkt->LastPolledBar != UINT32_MAX && mkt->LastPolledBar != eng->SelectedBarIndex);
        if (barChanged) Detail::RestOnBarChanged(eng);

        const bool symbolOrBarChanged = (mkt->LastPolledInst != eng->SelectedInstrument) || (mkt->LastPolledBar != eng->SelectedBarIndex);

        if (symbolOrBarChanged)
        {
            mkt->LastPolledInst = eng->SelectedInstrument;
            mkt->LastPolledBar = eng->SelectedBarIndex;
            mkt->LastFastPollUs = frameTimeUs;
            mkt->LastCandlePollUs = frameTimeUs;
            RequestMarketRefresh(eng, true);
            return;
        }

        if (wsLive)
        {
            if (g_ws && !Detail::WsPlatformIsBusinessConnected(g_ws) && frameTimeUs - mkt->LastCandlePollUs >= 15000000ull)
            {
                mkt->LastCandlePollUs = frameTimeUs;
                RequestMarketRefresh(eng, true);
            }
            return;
        }

        if (frameTimeUs - mkt->LastFastPollUs >= 1000000ull)
        {
            mkt->LastFastPollUs = frameTimeUs;
            const bool dueCandles = (frameTimeUs - mkt->LastCandlePollUs >= 12000000ull);
            if (dueCandles) mkt->LastCandlePollUs = frameTimeUs;
            RequestMarketRefresh(eng, dueCandles);
        }
        else
        {
            UI::RequestFrameAfter(1000000ull - (frameTimeUs - mkt->LastFastPollUs));
        }
    }

    void RequestOkxAccountSync(EngineState* eng)
    {
        if (!eng) return;
        if (eng->Prefs.AuthMode == OkxAuthMode::ApiKey)
            Detail::ApiRequestAccountSync(eng, false);
        else
            Detail::CliRequestReadOnlySync(eng, false);
    }

    void RequestOkxCliReadOnlySync(EngineState* eng)
    {
        Detail::CliRequestReadOnlySync(eng, false);
    }

    bool SaveOkxApiCredentials(EngineState* eng, const SChar* apiKey, const SChar* secretKey, const SChar* passphrase)
    {
        return Detail::ApiSaveCredentials(eng, apiKey, secretKey, passphrase);
    }

    void ClearOkxApiCredentials(EngineState* eng)
    {
        Detail::ApiClearCredentials(eng);
    }

    void StartOkxOAuthLogin(EngineState* eng, OkxSite site)
    {
        Detail::CliStartOAuthLogin(eng, site);
    }

    void OpenUrlInBrowser(const SChar* url)
    {
        Detail::PlatformOpenUrlInBrowser(url);
    }

    bool IsWebSocketConnected()
    {
        return !UI::IsAutomated() && Detail::WsPlatformIsPublicConnected(g_ws);
    }

    bool IsOkxSyncInFlight()
    {
        return Detail::CliIsSyncInFlight() || Detail::ApiIsSyncInFlight();
    }

    bool IsOkxOAuthInFlight()
    {
        return Detail::CliIsOAuthInFlight();
    }

    bool IsMarketPollInFlight()
    {
        return Detail::RestIsMarketPollInFlight();
    }
} // namespace Trade::Bridge
