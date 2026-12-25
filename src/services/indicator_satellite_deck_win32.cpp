#include "loopui/loopui.h"
#include "core/i18n.h"
#include "services/indicator_satellite_internal.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <cstring>

namespace Trade::Satellite
{
    using namespace Detail;

#if defined(_WIN32)
    namespace
    {
        bool LockShmDeck(void* mtx, DWORD ms = 30u)
        {
            if (!mtx) return false;
            const DWORD r = ::WaitForSingleObject((HANDLE)mtx, ms);
            return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED_0;
        }

        void UnlockShmDeck(void* mtx)
        {
            if (mtx) ::ReleaseMutex((HANDLE)mtx);
        }

        bool CopyIfChanged(void* dst, const void* src, size_t bytes)
        {
            if (bytes == 0 || memcmp(dst, src, bytes) == 0) return false;
            memcpy(dst, src, bytes);
            return true;
        }
    } // namespace

    namespace Detail
    {
        bool PopulateDeckPayloadIfChanged(SatelliteSharedBlock* shm, void* shmMutex, const EngineState* eng, bool okxSyncInFlight,
                                          u32* ioLastCatalogCount)
        {
            if (!shm || !eng || !LockShmDeck(shmMutex, 25u)) return false;

            bool deckChanged = (SAtomicLoad(&shm->MasterDeckGen) == 0u);
            MasterDeckPayload& dst = shm->Deck;
            const u32 instCnt = eng->InstrumentCount <= MaxInstruments ? eng->InstrumentCount : MaxInstruments;
            const u32 sel = (instCnt > 0 && eng->SelectedInstrument < instCnt) ? eng->SelectedInstrument : 0u;
            const u32 trCnt = (instCnt > 0 && eng->RecentTradeCounts[sel] <= MaxRecentTrades) ? eng->RecentTradeCounts[sel] : 0u;
            const u8 syncFlag = okxSyncInFlight ? 1u : 0u;

            if (dst.InstrumentCount != instCnt)
            {
                dst.InstrumentCount = instCnt;
                deckChanged = true;
            }
            if (dst.SelectedInstrument != sel)
            {
                dst.SelectedInstrument = sel;
                deckChanged = true;
            }
            if (dst.SelectedBarIndex != eng->SelectedBarIndex)
            {
                dst.SelectedBarIndex = eng->SelectedBarIndex;
                deckChanged = true;
            }
            if (dst.SelectedTradeCount != trCnt)
            {
                dst.SelectedTradeCount = trCnt;
                deckChanged = true;
            }
            if (dst.MarketStreamMode != eng->MarketStreamMode)
            {
                dst.MarketStreamMode = eng->MarketStreamMode;
                deckChanged = true;
            }
            if (dst.Mode != eng->Mode)
            {
                dst.Mode = eng->Mode;
                deckChanged = true;
            }
            if (dst.OkxSyncInFlight != syncFlag)
            {
                dst.OkxSyncInFlight = syncFlag;
                deckChanged = true;
            }
            if (dst.LastMarketUpdateMs != eng->LastMarketUpdateMs)
            {
                dst.LastMarketUpdateMs = eng->LastMarketUpdateMs;
                deckChanged = true;
            }
            if (dst.LiveServerEpochMs != eng->LiveServerEpochMs)
            {
                dst.LiveServerEpochMs = eng->LiveServerEpochMs;
                deckChanged = true;
            }

            if (instCnt > 0 && CopyIfChanged(dst.Instruments, eng->Instruments, (size_t)instCnt * sizeof(InstrumentSpec)))
                deckChanged = true;
            if (CopyIfChanged(dst.HasLiveBook, eng->HasLiveBook, sizeof(dst.HasLiveBook))) deckChanged = true;
            TopBboQuote bboSnap[MaxInstruments] = {};
            for (u32 bi = 0; bi < instCnt; bi++)
            {
                const OrderBookSnapshot& b = eng->Books[bi];
                if (b.BidCount > 0)
                {
                    bboSnap[bi].BidPx = b.Bids[0].Price;
                    bboSnap[bi].BidSz = b.Bids[0].Size;
                }
                if (b.AskCount > 0)
                {
                    bboSnap[bi].AskPx = b.Asks[0].Price;
                    bboSnap[bi].AskSz = b.Asks[0].Size;
                }
                bboSnap[bi].UpdatedMs = b.UpdatedMs;
            }
            if (instCnt > 0 && CopyIfChanged(dst.InstrumentBbo, bboSnap, (size_t)instCnt * sizeof(TopBboQuote))) deckChanged = true;
            if (instCnt > 0 && CopyIfChanged(&dst.SelectedBook, &eng->Books[sel], sizeof(OrderBookSnapshot))) deckChanged = true;
            if (instCnt > 0 && CopyIfChanged(&dst.SelectedDepletion, &eng->BookDepletion[sel], sizeof(BookDepletionOverlay)))
                deckChanged = true;
            if (trCnt > 0 && CopyIfChanged(dst.SelectedTrades, eng->RecentTrades[sel], (size_t)trCnt * sizeof(MarketTradeItem)))
                deckChanged = true;
            if (instCnt > 0 && CopyIfChanged(&dst.SelectedTechnicals, &eng->Technicals[sel], sizeof(TechnicalSnapshot))) deckChanged = true;
            if (CopyIfChanged(&dst.SimLedger, &eng->SimLedger, sizeof(PaperLedger))) deckChanged = true;
            if (CopyIfChanged(&dst.RealOkx, &eng->RealOkx, sizeof(OkxRealSnapshot))) deckChanged = true;
            if (CopyIfChanged(&dst.Prefs, &eng->Prefs, sizeof(UiPreferences))) deckChanged = true;
            if (dst.ToastWriteSeq != eng->ToastWriteSeq)
            {
                dst.ToastWriteSeq = eng->ToastWriteSeq;
                memcpy(dst.ToastRing, eng->ToastRing, sizeof(dst.ToastRing));
                deckChanged = true;
            }

            if (deckChanged) SAtomicFetchAdd(&shm->MasterDeckGen, 1u);

            bool catChanged = false;
            const u32 catCnt = eng->CatalogCount <= MaxCatalogItems ? eng->CatalogCount : MaxCatalogItems;
            const u32 prevCatCnt = ioLastCatalogCount ? *ioLastCatalogCount : shm->Catalog.CatalogCount;
            if (SAtomicLoad(&shm->MasterCatalogGen) == 0u || catCnt != prevCatCnt || shm->Catalog.CatalogCount != catCnt)
            {
                shm->Catalog.CatalogCount = catCnt;
                if (catCnt > 0) memcpy(shm->Catalog.Catalog, eng->Catalog, (size_t)catCnt * sizeof(CatalogInstrument));
                if (ioLastCatalogCount) *ioLastCatalogCount = catCnt;
                SAtomicFetchAdd(&shm->MasterCatalogGen, 1u);
                catChanged = true;
            }

            UnlockShmDeck(shmMutex);
            return deckChanged || catChanged;
        }
    } // namespace Detail

    bool PopOutDeckModule(EngineState* eng, DeckModuleId mod, bool placeAtCursorScreenPos)
    {
        const u32 idx = (u32)mod;
        if (!eng || idx >= MaxDeckModules) return false;
        return PopOutSlot(eng, (u8)(MaxSubIndicators + idx), placeAtCursorScreenPos);
    }

    void DockDeckModule(EngineState* eng, DeckModuleId mod)
    {
        const u32 idx = (u32)mod;
        if (!eng || idx >= MaxDeckModules) return;
        eng->Prefs.SetDeckDetached(idx, false);
        CloseSlotsByMask(eng, 1u << (MaxSubIndicators + idx), 50u);
    }

    void DockAllWindows(EngineState* eng)
    {
        if (!eng) return;
        eng->Prefs.DetachedIndicatorMask = 0u;
        eng->Prefs.DetachedDeckMask = 0u;
        CloseSlotsByMask(eng, kAllSatelliteSlotsMask, 60u);
    }

    bool IsDeckWindowOpen(const EngineState* eng, DeckModuleId mod)
    {
        const u32 idx = (u32)mod;
        if (!eng || idx >= MaxDeckModules) return false;
        if (UI::IsAutomated()) return eng->Prefs.IsDeckDetached(idx);
        MasterState* st = GetMasterState();
        if (!st) return false;
        const u32 slot = MaxSubIndicators + idx;
        SLockAcquire(&st->ProcLock);
        const bool active = st->Procs[slot].Active;
        SLockRelease(&st->ProcLock);
        return active && eng->Prefs.IsDeckDetached(idx);
    }

    u32 DrainPendingDeckCommands(SatelliteDeckCmd* outCmds, u32 maxCmds)
    {
        if (!outCmds || maxCmds == 0u || UI::IsAutomated()) return 0u;
        MasterState* st = GetMasterState();
        if (!st || !st->Shm) return 0u;

        bool anyPending = false;
        for (u32 i = 0; i < MaxSatelliteSlots; i++)
        {
            if (SAtomicLoad(&st->Shm->Slots[i].CmdWriteSeq) != st->LastCmdReadSeq[i])
            {
                anyPending = true;
                break;
            }
        }
        if (!anyPending || !LockShmDeck(st->ShmMutex, 25u)) return 0u;

        u32 outCount = 0u;
        for (u32 i = 0; i < MaxSatelliteSlots && outCount < maxCmds; i++)
        {
            SatelliteSlot& slot = st->Shm->Slots[i];
            const u32 writeSeq = SAtomicLoad(&slot.CmdWriteSeq);
            u32 readSeq = st->LastCmdReadSeq[i];
            if (writeSeq - readSeq > kDeckCmdRingSize) readSeq = writeSeq - kDeckCmdRingSize;
            while (readSeq != writeSeq && outCount < maxCmds)
            {
                const SatelliteDeckCmd& src = slot.CmdRing[readSeq % kDeckCmdRingSize];
                if (src.Kind != SatelliteCmdKind::None) outCmds[outCount++] = src;
                readSeq++;
            }
            st->LastCmdReadSeq[i] = readSeq;
        }
        UnlockShmDeck(st->ShmMutex);
        return outCount;
    }

    bool ReadDeckClientEngine(EngineState* ioClientEng, bool* outDarkTheme, bool* outLightPaperWell, bool* outMagneticSnap,
                              bool* outOkxSyncInFlight, WindowPlacementState* ioLivePlacement)
    {
        if (outDarkTheme) *outDarkTheme = true;
        if (outLightPaperWell) *outLightPaperWell = false;
        if (outMagneticSnap) *outMagneticSnap = true;
        if (outOkxSyncInFlight) *outOkxSyncInFlight = false;
        void* rawHwnd = nullptr;
        if (!ioClientEng || !ClientBeginFrame(&rawHwnd)) return false;

        ClientState* st = GetClientState();
        SatelliteSharedBlock* shm = st->Shm;
        const u32 curUiGen = SAtomicLoad(&shm->MasterUiGen);
        const u32 curDeckGen = SAtomicLoad(&shm->MasterDeckGen);
        const u32 curCatGen = SAtomicLoad(&shm->MasterCatalogGen);

        if ((!st->CachedSnap.Ready || !st->DeckSynced || !st->CatalogSynced || curUiGen != st->LastUiGen || curDeckGen != st->LastDeckGen ||
             curCatGen != st->LastCatalogGen) &&
            LockShmDeck(st->ShmMutex, 50u))
        {
            if (curUiGen != st->LastUiGen || !st->CachedSnap.Ready) ClientSyncUiPayloadLocked();

            if ((curDeckGen != st->LastDeckGen || !st->DeckSynced) && SAtomicLoad(&shm->MasterDeckGen) != 0u)
            {
                const MasterDeckPayload& src = shm->Deck;
                const u32 instCnt = src.InstrumentCount <= MaxInstruments ? src.InstrumentCount : MaxInstruments;
                const u32 sel = (instCnt > 0 && src.SelectedInstrument < instCnt) ? src.SelectedInstrument : 0u;
                const u32 trCnt = src.SelectedTradeCount <= MaxRecentTrades ? src.SelectedTradeCount : MaxRecentTrades;

                ioClientEng->InstrumentCount = instCnt;
                ioClientEng->SelectedInstrument = sel;
                ioClientEng->SelectedBarIndex = src.SelectedBarIndex;
                ioClientEng->MarketStreamMode = src.MarketStreamMode;
                ioClientEng->Mode = src.Mode;
                ioClientEng->LastMarketUpdateMs = src.LastMarketUpdateMs;
                ioClientEng->LiveServerEpochMs = src.LiveServerEpochMs;
                st->CachedOkxSyncInFlight = (src.OkxSyncInFlight != 0u);

                if (instCnt > 0) memcpy(ioClientEng->Instruments, src.Instruments, (size_t)instCnt * sizeof(InstrumentSpec));
                memcpy(ioClientEng->HasLiveBook, src.HasLiveBook, sizeof(ioClientEng->HasLiveBook));
                for (u32 bi = 0; bi < instCnt; bi++)
                {
                    if (bi == sel) continue;
                    const TopBboQuote& q = src.InstrumentBbo[bi];
                    if (q.BidPx <= 0.0 && q.AskPx <= 0.0) continue;
                    OrderBookSnapshot& b = ioClientEng->Books[bi];
                    SStr_Copy(b.InstId, ioClientEng->Instruments[bi].InstId);
                    b.BidCount = q.BidPx > 0.0 ? 1u : 0u;
                    if (b.BidCount > 0) b.Bids[0] = {q.BidPx, q.BidSz, q.BidSz};
                    b.AskCount = q.AskPx > 0.0 ? 1u : 0u;
                    if (b.AskCount > 0) b.Asks[0] = {q.AskPx, q.AskSz, q.AskSz};
                    if (b.BidCount > 0 && b.AskCount > 0)
                    {
                        b.Spread = b.Asks[0].Price >= b.Bids[0].Price ? (b.Asks[0].Price - b.Bids[0].Price) : 0.0;
                        const f64 mid = (b.Asks[0].Price + b.Bids[0].Price) * 0.5;
                        b.SpreadBps = mid > 0.0 ? (b.Spread / mid) * 10000.0 : 0.0;
                    }
                    b.UpdatedMs = q.UpdatedMs;
                }
                memcpy(&ioClientEng->Books[sel], &src.SelectedBook, sizeof(OrderBookSnapshot));
                memcpy(&ioClientEng->BookDepletion[sel], &src.SelectedDepletion, sizeof(BookDepletionOverlay));
                ioClientEng->RecentTradeCounts[sel] = trCnt;
                if (trCnt > 0) memcpy(ioClientEng->RecentTrades[sel], src.SelectedTrades, (size_t)trCnt * sizeof(MarketTradeItem));
                memcpy(&ioClientEng->Technicals[sel], &src.SelectedTechnicals, sizeof(TechnicalSnapshot));
                memcpy(&ioClientEng->SimLedger, &src.SimLedger, sizeof(PaperLedger));
                memcpy(&ioClientEng->RealOkx, &src.RealOkx, sizeof(OkxRealSnapshot));
                memcpy(&ioClientEng->Prefs, &src.Prefs, sizeof(UiPreferences));
                ioClientEng->ToastWriteSeq = src.ToastWriteSeq;
                memcpy(ioClientEng->ToastRing, src.ToastRing, sizeof(ioClientEng->ToastRing));

                st->DeckSynced = true;
                st->LastDeckGen = SAtomicLoad(&shm->MasterDeckGen);
            }

            if ((curCatGen != st->LastCatalogGen || !st->CatalogSynced) && SAtomicLoad(&shm->MasterCatalogGen) != 0u)
            {
                const u32 catCnt = shm->Catalog.CatalogCount <= MaxCatalogItems ? shm->Catalog.CatalogCount : MaxCatalogItems;
                ioClientEng->CatalogCount = catCnt;
                if (catCnt > 0) memcpy(ioClientEng->Catalog, shm->Catalog.Catalog, (size_t)catCnt * sizeof(CatalogInstrument));
                st->CatalogSynced = true;
                st->LastCatalogGen = SAtomicLoad(&shm->MasterCatalogGen);
            }
            UnlockShmDeck(st->ShmMutex);

            const SChar* activeId = (ioClientEng->InstrumentCount > 0 && ioClientEng->SelectedInstrument < ioClientEng->InstrumentCount)
                                        ? ioClientEng->Instruments[ioClientEng->SelectedInstrument].InstId
                                        : S("");
            if (rawHwnd && activeId[0] != u'\0' && SStr_Compare(st->LastTitleInstId, activeId) != 0)
            {
                SStr_Copy(st->LastTitleInstId, 32, activeId);
                SChar wndTitle[128] = {};
                SStr_Format(wndTitle, 128, S("ObsidianDraft // %s · %s"), I18n::DeckModuleCode(GetSatelliteDeckModule()),
                            st->LastTitleInstId);
                ::SetWindowTextW((HWND)rawHwnd, (const wchar_t*)wndTitle);
            }
        }

        ioClientEng->Language = st->CachedSnap.Language;
        ioClientEng->Prefs.MagneticWindowSnap = st->CachedSnap.MagneticSnap;
        if (outDarkTheme) *outDarkTheme = st->CachedSnap.DarkTheme;
        if (outLightPaperWell) *outLightPaperWell = st->CachedSnap.LightPaperWell;
        if (outMagneticSnap) *outMagneticSnap = st->CachedSnap.MagneticSnap;
        if (outOkxSyncInFlight) *outOkxSyncInFlight = st->CachedOkxSyncInFlight;

        ClientEndFrame(rawHwnd, ioLivePlacement);
        return st->CachedSnap.Ready && st->DeckSynced;
    }

    void PushClientDeckCommand(const SatelliteDeckCmd& cmd)
    {
        if (cmd.Kind == SatelliteCmdKind::None) return;
        ClientState* st = GetClientState();
        if (!st || !st->Shm) return;

        if (LockShmDeck(st->ShmMutex, 25u))
        {
            SatelliteSlot& slot = st->Shm->Slots[GetClientSlotIndex()];
            const u32 seq = SAtomicLoad(&slot.CmdWriteSeq);
            slot.CmdRing[seq % kDeckCmdRingSize] = cmd;
            SAtomicStore(&slot.CmdWriteSeq, seq + 1u);
            SAtomicFetchAdd(&st->Shm->ClientDirtyGen, 1u);
            UnlockShmDeck(st->ShmMutex);
            if (st->MasterWakeEvent) ::SetEvent((HANDLE)st->MasterWakeEvent);
        }
    }

#else
    namespace Detail
    {
        bool PopulateDeckPayloadIfChanged(SatelliteSharedBlock*, void*, const EngineState*, bool, u32*)
        {
            return false;
        }
    } // namespace Detail

    bool PopOutDeckModule(EngineState* eng, DeckModuleId mod, bool atCursor)
    {
        const u32 idx = (u32)mod;
        return eng && idx < MaxDeckModules && PopOutSlot(eng, (u8)(MaxSubIndicators + idx), atCursor);
    }
    void DockDeckModule(EngineState* eng, DeckModuleId mod)
    {
        const u32 idx = (u32)mod;
        if (eng && idx < MaxDeckModules) eng->Prefs.SetDeckDetached(idx, false);
    }
    void DockAllWindows(EngineState* eng)
    {
        if (!eng) return;
        eng->Prefs.DetachedIndicatorMask = 0u;
        eng->Prefs.DetachedDeckMask = 0u;
    }
    bool IsDeckWindowOpen(const EngineState* eng, DeckModuleId mod)
    {
        const u32 idx = (u32)mod;
        return eng && idx < MaxDeckModules && eng->Prefs.IsDeckDetached(idx);
    }
    u32 DrainPendingDeckCommands(SatelliteDeckCmd*, u32)
    {
        return 0u;
    }
    bool ReadDeckClientEngine(EngineState*, bool* outDark, bool* outPaper, bool* outSnap, bool* outSync, WindowPlacementState*)
    {
        if (outDark) *outDark = true;
        if (outPaper) *outPaper = false;
        if (outSnap) *outSnap = true;
        if (outSync) *outSync = false;
        return false;
    }
    void PushClientDeckCommand(const SatelliteDeckCmd&)
    {
    }
#endif
} // namespace Trade::Satellite
