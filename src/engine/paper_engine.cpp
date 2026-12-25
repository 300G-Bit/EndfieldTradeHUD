#include "engine/engine_internal.h"
#include <string.h>

namespace Trade
{
    static_assert(__is_trivially_destructible(EngineState), "EngineState must stay trivially destructible");

    namespace
    {
        constexpr const SChar* c_bars[] = {S("1m"), S("5m"), S("15m"), S("1H"), S("4H"), S("1D")};
    } // namespace

    namespace EngineDetail
    {
        bool IsInstrumentReferencedByLedger(const EngineState* eng, const SChar* instId, InstType type)
        {
            if (!eng || !instId || !instId[0]) return false;
            const PaperLedger& pl = eng->SimLedger;
            for (u32 i = 0; i < pl.PositionCount; i++)
            {
                if (pl.Positions[i].Type == type && SStr_CompareIgnoreCaseAscii(pl.Positions[i].InstId, instId) == 0) return true;
            }
            for (u32 i = 0; i < pl.OpenOrderCount; i++)
            {
                if (pl.OpenOrders[i].Type == type && SStr_CompareIgnoreCaseAscii(pl.OpenOrders[i].InstId, instId) == 0) return true;
            }
            if (eng->Confirm.Active && eng->Confirm.Type == type && SStr_CompareIgnoreCaseAscii(eng->Confirm.InstId, instId) == 0)
            {
                return true;
            }
            return false;
        }

        void SyncLocalizedEngineNames(EngineState* eng)
        {
            SStr_Copy(eng->SimLedger.Name, SimLedgerDisplayName(eng->Language));

            if (eng->RealOkx.Synced)
            {
                const SChar* viaZh = eng->RealOkx.ApiConnected ? S("API Key 只读") : S("CLI OAuth 只读");
                const SChar* viaEn = eng->RealOkx.ApiConnected ? S("API KEY READ-ONLY") : S("CLI OAUTH READ-ONLY");
                if (eng->Language == UiLang::EnUS)
                {
                    SStr_Format(eng->RealOkx.StatusNote, S("OKX CONNECTED (%s) // ASSETS: %u | POS: %u | NET: %.2f USDT"), viaEn,
                                eng->RealOkx.BalanceCount, eng->RealOkx.PositionCount, eng->RealOkx.TotalValuationUsdt);
                }
                else
                {
                    SStr_Format(eng->RealOkx.StatusNote, S("OKX 已连接（%s） // 资产: %u | 持仓: %u | 净值: %.2f USDT"), viaZh,
                                eng->RealOkx.BalanceCount, eng->RealOkx.PositionCount, eng->RealOkx.TotalValuationUsdt);
                }
            }
            else if (eng->RealOkx.OAuthLoginPending)
            {
                SStr_Copy(eng->RealOkx.StatusNote, PickLang(eng, S("等待浏览器授权完成 // 确认验证码后点击「验证并同步」"),
                                                            S("AWAITING BROWSER LOGIN // CONFIRM DEVICE CODE THEN CLICK VERIFY & SYNC")));
            }
            else if (eng->RealOkx.CliLoggedIn)
            {
                SStr_Copy(eng->RealOkx.StatusNote, PickLang(eng, S("OKX OAuth 已登录 // 部分读取受限 — 请检查网络或会话"),
                                                            S("OKX OAUTH LOGGED IN // PARTIAL READ — CHECK NETWORK OR SESSION")));
            }
            else if (eng->RealOkx.LastSyncEpochSec > 0)
            {
                if (eng->Prefs.AuthMode == OkxAuthMode::ApiKey)
                {
                    SStr_Copy(eng->RealOkx.StatusNote, PickLang(eng, S("OKX API Key 验证失败 // 请核对 Key、Secret、Passphrase 与站点"),
                                                                S("OKX API KEY SYNC FAILED // VERIFY KEY, SECRET, PASSPHRASE & SITE")));
                }
                else
                {
                    SStr_Copy(eng->RealOkx.StatusNote,
                              PickLang(eng, S("OKX CLI 会话已过期或未登录 // 请在设置中发起浏览器登录或改用只读 API Key"),
                                       S("OKX CLI SESSION EXPIRED // USE IN-APP BROWSER LOGIN OR READ-ONLY API KEY")));
                }
            }
            else if (eng->RealOkx.HasSavedApiCreds)
            {
                SStr_Copy(eng->RealOkx.StatusNote, PickLang(eng, S("已保存加密只读 API Key // 点击「连接并同步」读取账户"),
                                                            S("ENCRYPTED READ-ONLY API KEY SAVED // CLICK CONNECT & SYNC")));
            }
            else
            {
                SStr_Copy(eng->RealOkx.StatusNote,
                          PickLang(eng, S("尚未连接 OKX 账户 // 配置只读 API Key 或发起浏览器登录即可同步"),
                                   S("OKX ACCOUNT NOT CONNECTED // CONFIGURE READ-ONLY API KEY OR BROWSER LOGIN")));
            }
        }

        void PushToast(EngineState* eng, u8 kind, const SChar* title, const SChar* msg)
        {
            u32 seq = ++eng->ToastWriteSeq;
            if (seq == 0) seq = ++eng->ToastWriteSeq;
            EngineToastItem& slot = eng->ToastRing[(seq - 1u) % MaxToastSlots];
            slot = {};
            slot.Seq = seq;
            slot.Kind = kind;
            SStr_Copy(slot.Title, title ? title : PickLang(eng, S("系统通知"), S("SYSTEM")));
            SStr_Copy(slot.Message, msg ? msg : S(""));

            eng->PendingToastKind = kind;
            SStr_Copy(eng->LastToastTitle, slot.Title);
            SStr_Copy(eng->LastToastMsg, slot.Message);
        }

        u64 ResolveExecutionTsMs(const EngineState* eng, i32 instIdx, u64 nowSec)
        {
            const u64 wallMs = (nowSec >= 1700000000ull) ? (nowSec * 1000ull) : 0ull;
            if (!eng || instIdx < 0 || (u32)instIdx >= eng->InstrumentCount)
            {
                if (wallMs > 0) return wallMs;
                if (eng && eng->LiveServerEpochMs > 0) return eng->LiveServerEpochMs;
                return SeedAnchorEpochMs(eng);
            }

            const u32 idx = (u32)instIdx;
            const u32 cc = eng->CandleCounts[idx];
            const u64 tipTs = (cc > 0) ? eng->Candles[idx][cc - 1].TimestampMs : 0ull;

            if (eng->AutomationMode)
            {
                return tipTs > 0 ? tipTs : (wallMs > 0 ? wallMs : SeedAnchorEpochMs(eng));
            }
            if (eng->HasLiveCandles[idx] && eng->LiveServerEpochMs > 0 && (tipTs == 0 || eng->LiveServerEpochMs >= tipTs))
            {
                return eng->LiveServerEpochMs;
            }
            if (wallMs > 0 && (tipTs == 0 || wallMs >= tipTs))
            {
                return wallMs;
            }
            return tipTs > 0 ? tipTs : (eng->LiveServerEpochMs > 0 ? eng->LiveServerEpochMs : SeedAnchorEpochMs(eng));
        }
    } // namespace EngineDetail

    const SChar* BarIntervalName(u32 barIndex)
    {
        return barIndex < 6 ? c_bars[barIndex] : c_bars[2];
    }

    const SChar* SimLedgerDisplayName(UiLang lang)
    {
        return lang == UiLang::ZhCN ? S("模拟盘") : S("SIM");
    }

    void SetLanguage(EngineState* eng, UiLang lang)
    {
        if (!eng) return;
        eng->Language = lang;
        EngineDetail::SyncLocalizedEngineNames(eng);
        SaveEngineState(eng);
    }

    void ToggleLanguage(EngineState* eng)
    {
        if (!eng) return;
        SetLanguage(eng, eng->Language == UiLang::ZhCN ? UiLang::EnUS : UiLang::ZhCN);
    }

    PaperLedger& ActiveLedger(EngineState* eng)
    {
        return eng->SimLedger;
    }

    const PaperLedger& ActiveLedger(const EngineState* eng)
    {
        return eng->SimLedger;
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
            if (SStr_CompareIgnoreCaseAscii(eng->Instruments[i].InstId, instId) == 0) return (i32)i;
        }
        return -1;
    }

    i32 FindCatalogIndex(const EngineState* eng, const SChar* instId)
    {
        if (!eng || !instId || !instId[0]) return -1;
        for (u32 i = 0; i < eng->CatalogCount; i++)
        {
            if (SStr_CompareIgnoreCaseAscii(eng->Catalog[i].InstId, instId) == 0) return (i32)i;
        }
        return -1;
    }

    i32 EnsureInstrument(EngineState* eng, const SChar* instId, InstType type, f64 priceHint)
    {
        if (!eng || !instId || !instId[0]) return -1;
        const i32 found = FindInstrumentIndex(eng, instId);
        if (found >= 0) return found;

        u32 idx = 0;
        if (eng->InstrumentCount < MaxInstruments)
        {
            idx = eng->InstrumentCount++;
        }
        else
        {
            i32 recycleIdx = -1;
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist) continue;
                if (!EngineDetail::IsInstrumentReferencedByLedger(eng, eng->Instruments[i].InstId, eng->Instruments[i].Type))
                {
                    recycleIdx = (i32)i;
                    break;
                }
            }
            if (recycleIdx < 0) return -1;
            idx = (u32)recycleIdx;
            eng->CandleCounts[idx] = 0;
            eng->RecentTradeCounts[idx] = 0;
            eng->CandleHistoryLoading[idx] = false;
            eng->CandleHistoryExhausted[idx] = false;
            memset(&eng->Technicals[idx], 0, sizeof(TechnicalSnapshot));
            memset(&eng->Books[idx], 0, sizeof(OrderBookSnapshot));
            memset(&eng->RecentTrades[idx], 0, sizeof(eng->RecentTrades[idx]));
            eng->BookDepletion[idx] = {};
            eng->BatchEnvelope[idx] = {};
        }

        eng->HasLiveCandles[idx] = false;
        eng->HasLiveBook[idx] = false;
        eng->CandleResetRevision[idx] = eng->CandleResetRevision[idx] > 0 ? (eng->CandleResetRevision[idx] + 1u) : 1u;

        const i32 catIdx = FindCatalogIndex(eng, instId);
        InstrumentSpec& s = eng->Instruments[idx];
        s = {};

        if (catIdx >= 0)
        {
            const CatalogInstrument& c = eng->Catalog[catIdx];
            SStr_Copy(s.InstId, c.InstId);
            SStr_Copy(s.BaseCcy, c.BaseCcy);
            SStr_Copy(s.QuoteCcy, c.QuoteCcy[0] ? c.QuoteCcy : S("USDT"));
            s.Type = c.Type;
            s.Category = c.Category;
            s.TickSize = c.TickSize > 0.0 ? c.TickSize : 0.01;
            s.LotSize = c.LotSize > 0.0 ? c.LotSize : 0.001;
            s.ContractVal = c.ContractVal > 0.0 ? c.ContractVal : 1.0;
            s.MinOrderQty = c.MinOrderQty > 0.0 ? c.MinOrderQty : s.LotSize;
            const f64 defMaxLev = (s.Type == InstType::Spot) ? 1.0 : (s.Category == InstCategory::UsStock ? 10.0 : 20.0);
            s.MaxLeverage = (s.Type == InstType::Spot)
                                ? 1.0
                                : EngineDetail::Min64(100.0, EngineDetail::Max64(1.0, c.MaxLeverage >= 1.0 ? c.MaxLeverage : defMaxLev));
            s.LastPrice = priceHint > 0.0 ? priceHint : (c.LastPrice > 0.0 ? c.LastPrice : 100.0);
            s.Change24hPct = c.Change24hPct;
            s.VolUsd24h = c.VolUsd24h > 0.0 ? c.VolUsd24h : 48000000.0;
        }
        else
        {
            SStr_Copy(s.InstId, instId);
            u32 dash = 0;
            while (instId[dash] && instId[dash] != u'-' && dash < 15)
            {
                s.BaseCcy[dash] = instId[dash];
                dash++;
            }
            s.BaseCcy[dash] = u'\0';
            SStr_Copy(s.QuoteCcy, S("USDT"));
            s.Type = type;
            s.Category = InstCategory::Crypto;
            const f64 px = priceHint > 0.0 ? priceHint : 100.0;
            s.TickSize = px >= 1000.0 ? 0.1 : (px >= 1.0 ? 0.001 : (px >= 0.005 ? 0.00001 : 0.00000001));
            s.LotSize = px >= 1000.0 ? 0.001 : (px >= 1.0 ? 0.01 : 1.0);
            s.ContractVal = 1.0;
            s.MinOrderQty = s.LotSize;
            s.MaxLeverage = (s.Type == InstType::Spot) ? 1.0 : 20.0;
            s.LastPrice = px;
            s.Change24hPct = 1.52;
            s.VolUsd24h = 48000000.0;
        }

        s.AggrBuyRatio = 0.5f;
        s.InWatchlist = true;
        s.IsFavorite = false;
        EngineDetail::PopulateSeedTelemetry(eng, s, s.Type == InstType::Swap ? 0.00010 : 0.0);
        EngineDetail::SeedCandlesForInstrument(eng, idx, s.LastPrice);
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
            idx = EnsureInstrument(eng, c.InstId, c.Type, c.LastPrice);
            if (idx < 0)
            {
                EngineDetail::PushToast(
                    eng, 3, EngineDetail::PickLang(eng, S("自选列表已满"), S("WATCHLIST FULL")),
                    EngineDetail::PickLang(eng, S("最多同时监控 64 个活跃或持仓标的，请先移除不常用标的。"),
                                           S("Maximum 64 active watchlist/position symbols reached; remove unused symbols first.")));
                return -1;
            }
        }

        InstrumentSpec& s = eng->Instruments[idx];
        s.InWatchlist = true;
        if (markFavorite) s.IsFavorite = true;
        if (selectNow) eng->SelectedInstrument = (u32)idx;

        SaveEngineState(eng);
        EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")), s.InstId);
        return idx;
    }

    i32 AddSymbolByIdToWatchlist(EngineState* eng, const SChar* instId, bool markFavorite, bool selectNow)
    {
        if (!eng || !instId) return -1;

        // Trim whitespace and uppercase ASCII characters
        u32 start = 0;
        while (instId[start] == u' ' || instId[start] == u'\t')
            start++;
        u32 end = SStr_Length(instId);
        while (end > start && (instId[end - 1] == u' ' || instId[end - 1] == u'\t'))
            end--;
        if (end <= start)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("无效标的代码"), S("INVALID SYMBOL")),
                                    EngineDetail::PickLang(eng, S("请输入有效的 OKX 标的代码（如 DOGE-USDT-SWAP 或 PEPE）。"),
                                                           S("Enter a valid OKX symbol (e.g. DOGE-USDT-SWAP or PEPE).")));
            return -1;
        }

        SChar cleanId[32] = {};
        const u32 rawLen = end - start;
        if (rawLen >= 31)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("无效标的代码"), S("INVALID SYMBOL")),
                                    EngineDetail::PickLang(eng, S("标的代码过长，请输入有效的 OKX 标的代码。"),
                                                           S("Symbol code is too long; enter a valid OKX instrument ID.")));
            return -1;
        }
        bool hasDash = false;
        for (u32 i = 0; i < rawLen; i++)
        {
            SChar ch = instId[start + i];
            if (ch >= u'a' && ch <= u'z') ch = (SChar)(ch - u'a' + u'A');
            if (ch == u'/') ch = u'-';
            const bool validCh = (ch >= u'A' && ch <= u'Z') || (ch >= u'0' && ch <= u'9') || ch == u'-';
            if (!validCh)
            {
                EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("无效标的代码"), S("INVALID SYMBOL")),
                                        EngineDetail::PickLang(eng, S("标的代码仅支持字母、数字与连字符（如 BTC 或 NVDA-USDT-SWAP）。"),
                                                               S("Use alphanumeric OKX ticker characters (e.g. BTC or NVDA-USDT-SWAP).")));
                return -1;
            }
            if (ch == u'-') hasDash = true;
            cleanId[i] = ch;
        }
        cleanId[rawLen] = u'\0';

        // 1. Exact catalog match
        const i32 exactCat = FindCatalogIndex(eng, cleanId);
        if (exactCat >= 0) return AddCatalogInstrumentToWatchlist(eng, (u32)exactCat, markFavorite, selectNow);

        // 2. Existing instrument match
        const i32 existing = FindInstrumentIndex(eng, cleanId);
        if (existing >= 0)
        {
            InstrumentSpec& s = eng->Instruments[existing];
            s.InWatchlist = true;
            if (markFavorite) s.IsFavorite = true;
            if (selectNow) eng->SelectedInstrument = (u32)existing;
            SaveEngineState(eng);
            EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")), s.InstId);
            return existing;
        }

        // 3. Bare base ticker (e.g. "PEPE", "SUI", "DOGE") -> prefer SWAP in catalog, then SPOT
        if (!hasDash)
        {
            if (rawLen > 20)
            {
                EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("无效标的代码"), S("INVALID SYMBOL")),
                                        EngineDetail::PickLang(eng, S("基础币种代码过长。"), S("Base ticker symbol is too long.")));
                return -1;
            }
            SChar trySwap[32], trySpot[32];
            SStr_Format(trySwap, S("%s-USDT-SWAP"), cleanId);
            const i32 swapCat = FindCatalogIndex(eng, trySwap);
            if (swapCat >= 0) return AddCatalogInstrumentToWatchlist(eng, (u32)swapCat, markFavorite, selectNow);

            const i32 swapExisting = FindInstrumentIndex(eng, trySwap);
            if (swapExisting >= 0)
            {
                InstrumentSpec& s = eng->Instruments[swapExisting];
                s.InWatchlist = true;
                if (markFavorite) s.IsFavorite = true;
                if (selectNow) eng->SelectedInstrument = (u32)swapExisting;
                SaveEngineState(eng);
                EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")), s.InstId);
                return swapExisting;
            }

            SStr_Format(trySpot, S("%s-USDT"), cleanId);
            const i32 spotCat = FindCatalogIndex(eng, trySpot);
            if (spotCat >= 0) return AddCatalogInstrumentToWatchlist(eng, (u32)spotCat, markFavorite, selectNow);

            const i32 spotExisting = FindInstrumentIndex(eng, trySpot);
            if (spotExisting >= 0)
            {
                InstrumentSpec& s = eng->Instruments[spotExisting];
                s.InWatchlist = true;
                if (markFavorite) s.IsFavorite = true;
                if (selectNow) eng->SelectedInstrument = (u32)spotExisting;
                SaveEngineState(eng);
                EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")), s.InstId);
                return spotExisting;
            }

            SStr_Copy(cleanId, trySwap);
        }

        // Guard against typos fabricating dead $10 instruments when live OKX catalog is active
        if (eng->MarketStreamMode != StreamMode::OfflineSim && eng->CatalogCount > 0)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("未找到该交易标的"), S("SYMBOL NOT FOUND")),
                EngineDetail::PickLang(eng, S("OKX 行情目录中不存在该代码，请核对拼写（如 BTC、NVDA-USDT-SWAP）。"),
                                       S("Symbol not found in OKX catalog; check spelling (e.g. BTC, NVDA-USDT-SWAP).")));
            return -1;
        }

        const u32 cLen = SStr_Length(cleanId);
        const bool isSwap = (cLen > 5 && SStr_CompareIgnoreCaseAscii(cleanId + (cLen - 5), S("-SWAP")) == 0);
        const i32 added = EnsureInstrument(eng, cleanId, isSwap ? InstType::Swap : InstType::Spot, 10.0);
        if (added < 0)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("自选列表已满"), S("WATCHLIST FULL")),
                EngineDetail::PickLang(eng, S("最多同时监控 64 个活跃或持仓标的，请先移除不常用标的。"),
                                       S("Maximum 64 active watchlist/position symbols reached; remove unused symbols first.")));
            return -1;
        }

        eng->Instruments[added].InWatchlist = true;
        if (markFavorite) eng->Instruments[added].IsFavorite = true;
        if (selectNow) eng->SelectedInstrument = (u32)added;
        SaveEngineState(eng);
        EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("已添加自选标的"), S("ADDED TO WATCHLIST")),
                                eng->Instruments[added].InstId);
        return added;
    }

    bool RemoveInstrumentFromWatchlist(EngineState* eng, u32 instIdx)
    {
        if (!eng || instIdx >= eng->InstrumentCount || !eng->Instruments[instIdx].InWatchlist) return false;

        u32 watchCount = 0;
        for (u32 i = 0; i < eng->InstrumentCount; i++)
        {
            if (eng->Instruments[i].InWatchlist) watchCount++;
        }
        if (watchCount <= 1)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("无法移除最后标的"), S("CANNOT REMOVE LAST SYMBOL")),
                                    EngineDetail::PickLang(eng, S("自选列表中至少需保留 1 个活跃标的。"),
                                                           S("Keep at least one active instrument in watchlist.")));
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
        EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("已移出自选"), S("REMOVED FROM WATCHLIST")),
                                eng->Instruments[instIdx].InstId);
        return true;
    }

    void InitializeEngine(EngineState* eng, const SChar* appDataDir, bool automationMode)
    {
        // Zero in-place via memset — NEVER materialize a ~5 MB EngineState{} temporary on the stack!
        memset(eng, 0, sizeof(EngineState));
        eng->AutomationMode = automationMode;
        eng->Language = UiLang::ZhCN;
        eng->MarketStreamMode = StreamMode::OfflineSim;
        eng->LastMarketUpdateMs = EngineDetail::SeedAnchorEpochMs(eng);
        eng->LiveServerEpochMs = 0;
        for (u32 i = 0; i < MaxInstruments; i++)
        {
            eng->HasLiveCandles[i] = false;
            eng->HasLiveBook[i] = false;
            eng->CandleResetRevision[i] = 1u;
        }

        if (appDataDir && appDataDir[0])
        {
            SStr_Copy(eng->AppDataDir, appDataDir);
            FileSystem::MakeDirectory(appDataDir);
            if (!automationMode) MigrateLegacyAppData(appDataDir);
            FileSystem::JoinPath(appDataDir, S("obsidian_paper_state.json"), eng->PersistFilePath, FileSystem::MaxPathLength);
        }

        // Default fee assumptions (updated live when okx account fees syncs)
        eng->RealOkx.SpotMakerFee = 0.0008;
        eng->RealOkx.SpotTakerFee = 0.0010;
        eng->RealOkx.SwapMakerFee = 0.0002;
        eng->RealOkx.SwapTakerFee = 0.0005;
        SStr_Copy(eng->RealOkx.StatusNote, S("尚未连接 OKX 账户 // 配置只读 API Key 或发起浏览器登录即可同步"));

        eng->Prefs.ShowRightOrderRail = false;
        eng->Prefs.UseConfirmBand = true;
        eng->Prefs.UseChartOrderConfirm = false;
        eng->Prefs.ShowExtremes = true;
        eng->Prefs.ShowPositionLines = true;
        eng->Prefs.ShowCrosshair = true;
        eng->Prefs.ShowFillMarkers = true;
        eng->Prefs.ShowEma = true;
        eng->Prefs.ShowMa = false;
        eng->Prefs.ShowBoll = false;
        eng->Prefs.ShowVwap = false;
        eng->Prefs.ShowSar = false;
        eng->Prefs.ShowSubVol = true;
        eng->Prefs.ShowSubMacd = true;
        eng->Prefs.ShowSubRsi = false;
        eng->Prefs.ShowSubKdj = false;
        eng->Prefs.ShowSubAtr = false;
        eng->Prefs.LightChartPaperWell = false;
        eng->Prefs.MagneticWindowSnap = true;
        eng->Prefs.ShowPopoutButtons = false;
        eng->Prefs.UseBundledFonts = false;
        eng->Prefs.PrimaryChartMode = 1; // HollowCandle (#8CE03C wireframe bullish candles per Modular Industrial v3)
        eng->Prefs.DetachedDeckMask = 0u;
        eng->Prefs.SubIndicatorActiveMask = DefaultSubIndicatorMask;
        eng->Prefs.DetachedIndicatorMask = 0u;
        eng->Prefs.SyncLegacySubBoolsFromMask();
        memset(eng->Prefs.DeckWindows, 0, sizeof(eng->Prefs.DeckWindows));
        for (u32 i = 0; i < MaxSubIndicators; i++)
        {
            eng->Prefs.SubPaneWeights[i] = 1.0f;
        }
        eng->Prefs.ChartDeckRatio = 0.60f;
        eng->Prefs.SimInitialUsdt = 100000.0;
        eng->Prefs.AuthMode = OkxAuthMode::ApiKey;
        eng->Prefs.Site = OkxSite::Global;

        struct Preset
        {
            const SChar* Id;
            const SChar* Base;
            InstType Type;
            InstCategory Category;
            f64 Tick;
            f64 Lot;
            f64 CtVal;
            f64 Price;
            f64 ChgPct;
            f64 VolM;
            f64 Funding;
        };
        // First 8 = initial Watchlist (first 5 starred as Favorites); 62 total pre-seeded into OKX Catalog (incl. US stock tokens)
        constexpr Preset c_catalogPresets[] = {
            // --- Initial 8 Active Watchlist Instruments ---
            {S("BTC-USDT-SWAP"), S("BTC"), InstType::Swap, InstCategory::Crypto, 0.1, 0.001, 0.01, 96840.0, +2.34, 6840.0, +0.00012},
            {S("ETH-USDT-SWAP"), S("ETH"), InstType::Swap, InstCategory::Crypto, 0.01, 0.01, 0.1, 3642.5, +3.18, 3920.0, +0.00015},
            {S("SOL-USDT-SWAP"), S("SOL"), InstType::Swap, InstCategory::Crypto, 0.01, 0.1, 1.0, 218.4, -1.26, 1840.0, -0.00004},
            {S("BTC-USDT"), S("BTC"), InstType::Spot, InstCategory::Crypto, 0.1, 0.0001, 1.0, 96815.0, +2.31, 2410.0, 0.0},
            {S("ETH-USDT"), S("ETH"), InstType::Spot, InstCategory::Crypto, 0.01, 0.001, 1.0, 3640.2, +3.12, 1620.0, 0.0},
            {S("SOL-USDT"), S("SOL"), InstType::Spot, InstCategory::Crypto, 0.01, 0.01, 1.0, 218.2, -1.29, 890.0, 0.0},
            {S("OKB-USDT"), S("OKB"), InstType::Spot, InstCategory::Crypto, 0.01, 0.01, 1.0, 54.8, +0.94, 125.0, 0.0},
            {S("DOGE-USDT"), S("DOGE"), InstType::Spot, InstCategory::Crypto, 0.00001, 1.0, 1.0, 0.3845, +4.62, 960.0, 0.0},
            // --- Extended Major OKX USDT SWAP & SPOT Catalog ---
            {S("DOGE-USDT-SWAP"), S("DOGE"), InstType::Swap, InstCategory::Crypto, 0.00001, 10.0, 1000.0, 0.3848, +4.68, 2180.0, +0.00018},
            {S("XRP-USDT-SWAP"), S("XRP"), InstType::Swap, InstCategory::Crypto, 0.0001, 1.0, 100.0, 2.4180, +5.42, 2640.0, +0.00014},
            {S("XRP-USDT"), S("XRP"), InstType::Spot, InstCategory::Crypto, 0.0001, 0.1, 1.0, 2.4165, +5.38, 1120.0, 0.0},
            {S("BNB-USDT-SWAP"), S("BNB"), InstType::Swap, InstCategory::Crypto, 0.1, 0.01, 0.01, 694.2, +1.45, 540.0, +0.00008},
            {S("BNB-USDT"), S("BNB"), InstType::Spot, InstCategory::Crypto, 0.1, 0.001, 1.0, 693.8, +1.42, 260.0, 0.0},
            {S("SUI-USDT-SWAP"), S("SUI"), InstType::Swap, InstCategory::Crypto, 0.0001, 1.0, 1.0, 4.2650, +6.84, 1290.0, +0.00022},
            {S("SUI-USDT"), S("SUI"), InstType::Spot, InstCategory::Crypto, 0.0001, 0.1, 1.0, 4.2620, +6.79, 580.0, 0.0},
            {S("PEPE-USDT-SWAP"), S("PEPE"), InstType::Swap, InstCategory::Crypto, 0.00000001, 100000.0, 10000000.0, 0.00001845, +8.92,
             1460.0, +0.00026},
            {S("PEPE-USDT"), S("PEPE"), InstType::Spot, InstCategory::Crypto, 0.00000001, 10000.0, 1.0, 0.00001842, +8.85, 740.0, 0.0},
            {S("LINK-USDT-SWAP"), S("LINK"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 1.0, 23.840, +3.65, 690.0, +0.00011},
            {S("LINK-USDT"), S("LINK"), InstType::Spot, InstCategory::Crypto, 0.001, 0.01, 1.0, 23.825, +3.61, 310.0, 0.0},
            {S("AVAX-USDT-SWAP"), S("AVAX"), InstType::Swap, InstCategory::Crypto, 0.01, 0.1, 1.0, 42.65, -0.84, 520.0, +0.00006},
            {S("AVAX-USDT"), S("AVAX"), InstType::Spot, InstCategory::Crypto, 0.01, 0.01, 1.0, 42.62, -0.86, 240.0, 0.0},
            {S("ADA-USDT-SWAP"), S("ADA"), InstType::Swap, InstCategory::Crypto, 0.0001, 10.0, 100.0, 1.0840, +2.14, 610.0, +0.00010},
            {S("ADA-USDT"), S("ADA"), InstType::Spot, InstCategory::Crypto, 0.0001, 1.0, 1.0, 1.0832, +2.11, 290.0, 0.0},
            {S("TON-USDT-SWAP"), S("TON"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 1.0, 5.642, -1.12, 340.0, +0.00005},
            {S("TON-USDT"), S("TON"), InstType::Spot, InstCategory::Crypto, 0.001, 0.01, 1.0, 5.638, -1.15, 180.0, 0.0},
            {S("ARB-USDT-SWAP"), S("ARB"), InstType::Swap, InstCategory::Crypto, 0.0001, 1.0, 10.0, 0.9420, +1.88, 410.0, +0.00009},
            {S("ARB-USDT"), S("ARB"), InstType::Spot, InstCategory::Crypto, 0.0001, 0.1, 1.0, 0.9415, +1.85, 195.0, 0.0},
            {S("OP-USDT-SWAP"), S("OP"), InstType::Swap, InstCategory::Crypto, 0.0001, 0.1, 1.0, 2.1240, +2.46, 380.0, +0.00010},
            {S("OP-USDT"), S("OP"), InstType::Spot, InstCategory::Crypto, 0.0001, 0.1, 1.0, 2.1225, +2.42, 165.0, 0.0},
            {S("APT-USDT-SWAP"), S("APT"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 1.0, 11.480, -0.62, 320.0, +0.00004},
            {S("APT-USDT"), S("APT"), InstType::Spot, InstCategory::Crypto, 0.001, 0.01, 1.0, 11.472, -0.65, 145.0, 0.0},
            {S("NEAR-USDT-SWAP"), S("NEAR"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 10.0, 6.285, +3.04, 395.0, +0.00012},
            {S("NEAR-USDT"), S("NEAR"), InstType::Spot, InstCategory::Crypto, 0.001, 0.1, 1.0, 6.280, +3.01, 175.0, 0.0},
            {S("LTC-USDT-SWAP"), S("LTC"), InstType::Swap, InstCategory::Crypto, 0.01, 0.01, 1.0, 118.40, +1.76, 460.0, +0.00008},
            {S("LTC-USDT"), S("LTC"), InstType::Spot, InstCategory::Crypto, 0.01, 0.001, 1.0, 118.35, +1.74, 210.0, 0.0},
            {S("BCH-USDT-SWAP"), S("BCH"), InstType::Swap, InstCategory::Crypto, 0.1, 0.01, 0.1, 512.6, +0.92, 290.0, +0.00007},
            {S("BCH-USDT"), S("BCH"), InstType::Spot, InstCategory::Crypto, 0.1, 0.001, 1.0, 512.3, +0.89, 135.0, 0.0},
            {S("UNI-USDT-SWAP"), S("UNI"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 1.0, 14.260, +4.15, 350.0, +0.00013},
            {S("UNI-USDT"), S("UNI"), InstType::Spot, InstCategory::Crypto, 0.001, 0.01, 1.0, 14.250, +4.11, 160.0, 0.0},
            {S("AAVE-USDT-SWAP"), S("AAVE"), InstType::Swap, InstCategory::Crypto, 0.01, 0.01, 0.1, 342.80, +5.64, 480.0, +0.00016},
            {S("AAVE-USDT"), S("AAVE"), InstType::Spot, InstCategory::Crypto, 0.01, 0.001, 1.0, 342.50, +5.59, 220.0, 0.0},
            {S("TRUMP-USDT-SWAP"), S("TRUMP"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 1.0, 28.450, +7.32, 920.0, +0.00024},
            {S("TRUMP-USDT"), S("TRUMP"), InstType::Spot, InstCategory::Crypto, 0.001, 0.01, 1.0, 28.420, +7.26, 490.0, 0.0},
            {S("HYPE-USDT-SWAP"), S("HYPE"), InstType::Swap, InstCategory::Crypto, 0.001, 0.1, 1.0, 26.180, +6.18, 780.0, +0.00019},
            {S("WIF-USDT-SWAP"), S("WIF"), InstType::Swap, InstCategory::Crypto, 0.0001, 1.0, 1.0, 2.3450, -2.42, 640.0, -0.00006},
            {S("WIF-USDT"), S("WIF"), InstType::Spot, InstCategory::Crypto, 0.0001, 0.1, 1.0, 2.3430, -2.45, 280.0, 0.0},
            {S("ONDO-USDT-SWAP"), S("ONDO"), InstType::Swap, InstCategory::Crypto, 0.0001, 1.0, 10.0, 1.6420, +3.88, 310.0, +0.00011},
            {S("ONDO-USDT"), S("ONDO"), InstType::Spot, InstCategory::Crypto, 0.0001, 0.1, 1.0, 1.6405, +3.84, 150.0, 0.0},
            // --- OKX US Stock Tokens (instCategory=3, refreshed live with all 251 pairs from OKX v5) ---
            {S("NVDA-USDT-SWAP"), S("NVDA"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 138.40, +2.85, 620.0, +0.00005},
            {S("TSLA-USDT-SWAP"), S("TSLA"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 342.60, +3.42, 540.0, +0.00006},
            {S("AAPL-USDT-SWAP"), S("AAPL"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 236.80, +1.14, 380.0, +0.00004},
            {S("MSFT-USDT-SWAP"), S("MSFT"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 438.20, +0.92, 310.0, +0.00004},
            {S("GOOGL-USDT-SWAP"), S("GOOGL"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 184.50, +1.68, 290.0, +0.00004},
            {S("META-USDT-SWAP"), S("META"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 612.40, +2.15, 260.0, +0.00005},
            {S("AMZN-USDT-SWAP"), S("AMZN"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 224.30, +1.54, 275.0, +0.00004},
            {S("COIN-USDT-SWAP"), S("COIN"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 288.50, +4.26, 240.0, +0.00008},
            {S("MSTR-USDT-SWAP"), S("MSTR"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 368.00, +5.18, 295.0, +0.00009},
            {S("AMD-USDT-SWAP"), S("AMD"), InstType::Swap, InstCategory::UsStock, 0.01, 0.01, 0.01, 128.90, -0.74, 185.0, +0.00003},
            {S("NFLX-USDT-SWAP"), S("NFLX"), InstType::Swap, InstCategory::UsStock, 0.1, 0.01, 0.01, 912.00, +1.35, 160.0, +0.00004},
            {S("PLTR-USDT-SWAP"), S("PLTR"), InstType::Swap, InstCategory::UsStock, 0.01, 0.1, 0.1, 74.80, +3.72, 210.0, +0.00006},
            // --- OKX Metals ---
            {S("XAU-USDT-SWAP"), S("XAU"), InstType::Swap, InstCategory::Metals, 0.1, 0.001, 0.001, 2685.40, +0.46, 420.0, +0.00003},
            {S("XAG-USDT-SWAP"), S("XAG"), InstType::Swap, InstCategory::Metals, 0.01, 0.1, 0.1, 31.25, +0.88, 165.0, +0.00003},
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
            cat.Category = c_catalogPresets[c].Category;
            cat.TickSize = c_catalogPresets[c].Tick;
            cat.LotSize = c_catalogPresets[c].Lot;
            cat.ContractVal = c_catalogPresets[c].CtVal;
            cat.MinOrderQty = cat.LotSize;
            cat.MaxLeverage = (cat.Type == InstType::Spot) ? 1.0 : (cat.Category == InstCategory::UsStock ? 10.0 : 20.0);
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
            s.Category = c_catalogPresets[i].Category;
            s.TickSize = c_catalogPresets[i].Tick;
            s.LotSize = c_catalogPresets[i].Lot;
            s.ContractVal = c_catalogPresets[i].CtVal;
            s.MinOrderQty = s.LotSize;
            s.MaxLeverage = (s.Type == InstType::Spot) ? 1.0 : (s.Category == InstCategory::UsStock ? 10.0 : 20.0);
            s.LastPrice = c_catalogPresets[i].Price;
            s.Change24hPct = c_catalogPresets[i].ChgPct;
            s.VolUsd24h = c_catalogPresets[i].VolM * 1000000.0;
            s.AggrBuyRatio = 0.5f;
            s.InWatchlist = true;
            s.IsFavorite = (i < 5);
            EngineDetail::PopulateSeedTelemetry(eng, s, c_catalogPresets[i].Funding);
            EngineDetail::SeedCandlesForInstrument(eng, i, s.LastPrice);
        }

        // Initialize Simulation Ledger (arbitrary user-configurable initial capital, default 100,000 USDT)
        PaperLedger& sim = eng->SimLedger;
        memset(&sim, 0, sizeof(PaperLedger));
        SStr_Copy(sim.Name, SimLedgerDisplayName(eng->Language));
        sim.InitialEquityUsdt = eng->Prefs.SimInitialUsdt;
        sim.CashUsdt = sim.InitialEquityUsdt;
        sim.PeakEquityUsdt = sim.InitialEquityUsdt;
        sim.NextOrderId = 5001;
        sim.NextPositionId = 1;
        sim.TableRevision = 1;
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&sim, sim.InitialEquityUsdt, sim.InitialEquityUsdt);
        EngineDetail::RefreshLedgerValuation(eng, &sim);

        eng->Mode = TradingMode::Sim;

        LoadEngineState(eng);
        EngineDetail::ResetAllBatchEnvelopes(eng);
        EngineDetail::SyncLocalizedEngineNames(eng);
    }
} // namespace Trade
