#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <stdint.h>
#include <string.h>

namespace Trade::Bridge
{
    namespace
    {
        constexpr u64 c_minValidEpochMs = 1000000000000ull; // 2001-09-09 UTC (rejects relative uptime ms)
        Detail::WsBridgeState* g_ws = nullptr;
        u64 g_maxLiveMarketTsMs = 0;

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

        u32 DrainStagedWsEvents(EngineState* eng, u64 frameTimeUs)
        {
            if (!g_ws) return 0;
            Detail::MarketPollContext* mkt = Detail::GetMarketPollContext();

            u32 drained = 0;
            u64 latestTsMs = 0;
            bool touchedTech[MaxInstruments] = {};

            for (;;)
            {
                Detail::WsEvent batch[32];
                u32 batchCount = 0;

                SLockAcquire(&g_ws->QueueLock);
                while (batchCount < 32 && g_ws->QueueHead != g_ws->QueueTail)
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
                    if (ev.Kind != Detail::WsEventKind::Candle && ev.TsMs >= c_minValidEpochMs && ev.TsMs > latestTsMs)
                    {
                        latestTsMs = ev.TsMs;
                    }

                    switch (ev.Kind)
                    {
                    case Detail::WsEventKind::Ticker:
                    {
                        bool touchedSel = false;
                        Detail::ApplyTickerToEngine(eng, ev.InstId, ev.IsSwap, ev.Ticker.Last, ev.Ticker.Open24h, ev.Ticker.High24h,
                                                    ev.Ticker.Low24h, ev.Ticker.Vol24hRaw, ev.Ticker.VolCcy24hRaw, true, &touchedSel);
                        if (touchedSel && eng->SelectedInstrument < MaxInstruments) touchedTech[eng->SelectedInstrument] = true;
                        break;
                    }
                    case Detail::WsEventKind::Book5:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            OrderBookSnapshot& book = eng->Books[idx];
                            const f64 ctFactor = eng->Instruments[idx].Type == InstType::Swap
                                                     ? (eng->Instruments[idx].ContractVal > 0.0 ? eng->Instruments[idx].ContractVal : 1.0)
                                                     : 1.0;

                            book.AskCount = 0;
                            f64 cumAsk = 0.0;
                            for (u32 i = 0; i < ev.Book5.AskCount && book.AskCount < MaxBookLevels; i++)
                            {
                                const f64 sz = ev.Book5.AskRawSz[i] * ctFactor;
                                cumAsk += sz;
                                book.Asks[book.AskCount++] = {ev.Book5.AskPx[i], sz, cumAsk};
                            }

                            book.BidCount = 0;
                            f64 cumBid = 0.0;
                            for (u32 i = 0; i < ev.Book5.BidCount && book.BidCount < MaxBookLevels; i++)
                            {
                                const f64 sz = ev.Book5.BidRawSz[i] * ctFactor;
                                cumBid += sz;
                                book.Bids[book.BidCount++] = {ev.Book5.BidPx[i], sz, cumBid};
                            }

                            Detail::FinalizeOrderBookMetrics(eng, (u32)idx, ev.TsMs, false);
                        }
                        break;
                    }
                    case Detail::WsEventKind::MarkPrice:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0 && ev.Aux.Val1 > 0.0) eng->Instruments[idx].MarkPrice = ev.Aux.Val1;
                        break;
                    }
                    case Detail::WsEventKind::IndexPrice:
                    {
                        if (ev.Aux.Val1 > 0.0)
                        {
                            for (u32 i = 0; i < eng->InstrumentCount; i++)
                            {
                                SChar indexPair[32];
                                SStr_Format(indexPair, S("%s-USDT"), eng->Instruments[i].BaseCcy);
                                if (SStr_CompareIgnoreCaseAscii(indexPair, ev.InstId) == 0) eng->Instruments[i].IndexPrice = ev.Aux.Val1;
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
                            if (ev.Aux.TimeMs >= c_minValidEpochMs) s.NextFundingTimeMs = ev.Aux.TimeMs;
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
                        InstrumentSpec& s = eng->Instruments[instIdx];
                        if (ev.Candle.Close > 0.0)
                        {
                            s.LastPrice = ev.Candle.Close;
                            if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = ev.Candle.Close;
                        }

                        u32 cc = eng->CandleCounts[instIdx];
                        if (mkt && mkt->HasLiveCandles[instIdx] && cc > 0)
                        {
                            CandleBar& tip = eng->Candles[instIdx][cc - 1];
                            if (ev.Candle.TimestampMs == tip.TimestampMs)
                            {
                                tip = ev.Candle;
                                touchedTech[instIdx] = true;
                            }
                            else if (ev.Candle.TimestampMs > tip.TimestampMs)
                            {
                                if (cc < MaxCandles)
                                {
                                    eng->Candles[instIdx][cc] = ev.Candle;
                                    eng->CandleCounts[instIdx] = cc + 1;
                                }
                                else
                                {
                                    memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][1], (MaxCandles - 1) * sizeof(CandleBar));
                                    eng->Candles[instIdx][MaxCandles - 1] = ev.Candle;
                                }
                                touchedTech[instIdx] = true;
                            }
                            else if (cc >= 2 && ev.Candle.TimestampMs == eng->Candles[instIdx][cc - 2].TimestampMs)
                            {
                                eng->Candles[instIdx][cc - 2] = ev.Candle;
                                touchedTech[instIdx] = true;
                            }
                        }
                        else if (cc > 0)
                        {
                            // Smoothly track price on synthetic seed tip while initial 300-bar REST snapshot is in flight
                            CandleBar& tip = eng->Candles[instIdx][cc - 1];
                            tip.Close = ev.Candle.Close;
                            if (ev.Candle.Close > tip.High) tip.High = ev.Candle.Close;
                            if (ev.Candle.Close < tip.Low) tip.Low = ev.Candle.Close;
                            touchedTech[instIdx] = true;
                        }
                        break;
                    }
                    }
                }
            }

            if (drained > 0)
            {
                eng->WsTickCount += drained;
                if (latestTsMs > g_maxLiveMarketTsMs) g_maxLiveMarketTsMs = latestTsMs;
                if (g_maxLiveMarketTsMs > 0) eng->LastMarketUpdateMs = g_maxLiveMarketTsMs;
                for (u32 i = 0; i < eng->InstrumentCount; i++)
                {
                    if (touchedTech[i]) RecomputeTechnicals(eng, i);
                }
                StepMarketAndMatching(eng, frameTimeUs / 1000000ull);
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

            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist || i == selIdx) SubSetAddUnique(outPub, "tickers", eng->Instruments[i].InstId);
            }

            const InstrumentSpec& sel = eng->Instruments[selIdx];
            SubSetAddUnique(outPub, "books5", sel.InstId);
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

            char candleChan[24] = {};
            u32 chanLen = 0;
            AppendAscii(candleChan, sizeof(candleChan), &chanLen, "candle");
            char barAscii[12] = {};
            CopySCharToSafeAscii(BarIntervalName(eng->SelectedBarIndex), barAscii, sizeof(barAscii));
            AppendAscii(candleChan, sizeof(candleChan), &chanLen, barAscii);
            SubSetAddUnique(outBiz, candleChan, sel.InstId);
        }

        void NotifyWsUiThread(WsBridgeState* ws)
        {
            if (!ws || SAtomicLoad(&ws->StopRequested) != 0) return;
            EventQueue::Queue* q = ws->UiQueue;
            if (q && SAtomicCompareExchange(&ws->WakePending, 0, 1)) EventQueue::Call(q, OnWsUiWake, nullptr);
        }

        void EnqueueWsEvent(const WsEvent& ev)
        {
            if (!g_ws || SAtomicLoad(&g_ws->StopRequested) != 0) return;
            SLockAcquire(&g_ws->QueueLock);
            const u32 nextTail = (g_ws->QueueTail + 1) % MaxStagedWsEvents;
            if (nextTail == g_ws->QueueHead) g_ws->QueueHead = (g_ws->QueueHead + 1) % MaxStagedWsEvents;
            g_ws->Queue[g_ws->QueueTail] = ev;
            g_ws->QueueTail = nextTail;
            SLockRelease(&g_ws->QueueLock);
            NotifyWsUiThread(g_ws);
        }
    } // namespace Detail

    void Initialize(SArena* permanentArena, EngineState* eng)
    {
        Detail::CliInitialize(permanentArena, eng);
        Detail::ApiInitialize(permanentArena, eng);
        Detail::RestInitialize(permanentArena, eng);

        g_ws = SArena_Push<Detail::WsBridgeState>(permanentArena);
        g_ws->Engine = eng;
        g_maxLiveMarketTsMs = 0;

        if (UI::IsAutomated())
        {
            eng->MarketStreamMode = StreamMode::OfflineSim;
            return;
        }

        eng->MarketStreamMode = StreamMode::RestPolling;
        g_ws->UiQueue = EventQueue::Current();

        Detail::BuildDesiredSubscriptions(eng, &g_ws->DesiredPub, &g_ws->DesiredBiz);
        g_ws->CachedDesiredPub = g_ws->DesiredPub;
        g_ws->CachedDesiredBiz = g_ws->DesiredBiz;
        g_ws->DesiredGen = 1;

        Detail::WsPlatformInitialize(permanentArena, g_ws);

        RequestCatalogRefresh(eng);
        RequestMarketRefresh(eng, true);
    }

    void Shutdown()
    {
        Detail::CliBeginShutdownCancel();
        Detail::ApiBeginShutdownCancel();

        if (g_ws)
        {
            SAtomicStore(&g_ws->StopRequested, 1);
            g_ws->UiQueue = nullptr;
            SEventSignal(&g_ws->ControlWakeEvent);
            Detail::WsPlatformShutdown(g_ws);
        }

        Detail::CliFinishShutdown();
        Detail::ApiFinishShutdown();
        Detail::RestShutdown();
        g_maxLiveMarketTsMs = 0;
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
            return;
        }

        // Sync desired WebSocket subscriptions whenever SelectedInstrument, SelectedBarIndex, or Watchlist changes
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
        if (g_maxLiveMarketTsMs > 0 && eng->LastMarketUpdateMs < g_maxLiveMarketTsMs)
        {
            eng->LastMarketUpdateMs = g_maxLiveMarketTsMs;
        }

        const bool wsLive = IsWebSocketConnected();
        eng->MarketStreamMode = wsLive ? StreamMode::WebSocketLive : StreamMode::RestPolling;

        const bool barChanged = (mkt->LastPolledBar != UINT32_MAX && mkt->LastPolledBar != eng->SelectedBarIndex);
        if (barChanged) Detail::RestOnBarChanged(eng);

        const bool symbolOrBarChanged = (mkt->LastPolledInst != eng->SelectedInstrument) || (mkt->LastPolledBar != eng->SelectedBarIndex);

        if (symbolOrBarChanged)
        {
            mkt->LastPolledInst = eng->SelectedInstrument;
            mkt->LastPolledBar = eng->SelectedBarIndex;
            mkt->LastFastPollUs = frameTimeUs;
            mkt->LastCandlePollUs = frameTimeUs;
            const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
            const bool needCandleSnapshot = !mkt->HasLiveCandles[selIdx] || barChanged;
            RequestMarketRefresh(eng, needCandleSnapshot);
            return;
        }

        // True 0% idle CPU when WebSocket is connected: no periodic REST polling timers!
        if (wsLive)
        {
            // If /ws/v5/business is still handshaking or reconnecting, refresh candles lightly only when needed
            if (g_ws && !Detail::WsPlatformIsBusinessConnected(g_ws) && frameTimeUs - mkt->LastCandlePollUs >= 15000000ull)
            {
                mkt->LastCandlePollUs = frameTimeUs;
                RequestMarketRefresh(eng, true);
            }
            return;
        }

        // Fallback REST polling every 2.5s only while WebSocket is disconnected
        if (frameTimeUs - mkt->LastFastPollUs >= 2500000ull)
        {
            mkt->LastFastPollUs = frameTimeUs;
            const bool dueCandles = (frameTimeUs - mkt->LastCandlePollUs >= 12000000ull);
            if (dueCandles) mkt->LastCandlePollUs = frameTimeUs;
            RequestMarketRefresh(eng, dueCandles);
        }
        else
        {
            UI::RequestFrameAfter(2500000ull - (frameTimeUs - mkt->LastFastPollUs));
        }
    }

    void RequestOkxAccountSync(EngineState* eng)
    {
        if (!eng) return;
        if (eng->Prefs.AuthMode == OkxAuthMode::ApiKey)
            Detail::ApiRequestAccountSync(eng);
        else
            Detail::CliRequestReadOnlySync(eng);
    }

    void RequestOkxCliReadOnlySync(EngineState* eng)
    {
        Detail::CliRequestReadOnlySync(eng);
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
