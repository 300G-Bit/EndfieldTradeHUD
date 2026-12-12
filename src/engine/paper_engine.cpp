#include "engine/engine_internal.h"
#include <stdlib.h>
#include <string.h>

namespace Trade
{
    static_assert(__is_trivially_destructible(EngineState), "EngineState must stay trivially destructible");

    namespace
    {
        constexpr const SChar* c_bars[] = {S("1m"), S("5m"), S("15m"), S("1H"), S("4H"), S("1D")};

        bool CopyEnvVar(const char* name, SChar* dest, u32 cap)
        {
#if defined(_WIN32)
            char buf[576] = {};
            size_t len = 0;
            if (getenv_s(&len, buf, sizeof(buf), name) == 0 && len > 1 && buf[0])
            {
                SStr_FromUtf8(buf, (u32)strlen(buf), dest, cap);
                return true;
            }
            return false;
#else
            if (const char* v = getenv(name); v && v[0])
            {
                SStr_FromUtf8(v, (u32)strlen(v), dest, cap);
                return true;
            }
            return false;
#endif
        }
    } // namespace

    namespace EngineDetail
    {
        void SyncLocalizedEngineNames(EngineState* eng)
        {
            SStr_Copy(eng->Ledgers[(u8)LedgerKind::Mirror].Name, LedgerDisplayName(LedgerKind::Mirror, eng->Language));
            SStr_Copy(eng->Ledgers[(u8)LedgerKind::Sandbox].Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));

            if (eng->RealOkx.Synced)
            {
                if (eng->Language == UiLang::EnUS)
                {
                    SStr_Format(eng->RealOkx.StatusNote, S("OKX LIVE READ-ONLY // ASSETS: %u | POS: %u | NET: %.2f USDT [mode: live]"),
                                eng->RealOkx.BalanceCount, eng->RealOkx.PositionCount, eng->RealOkx.TotalValuationUsdt);
                }
                else
                {
                    SStr_Format(eng->RealOkx.StatusNote, S("OKX 实盘只读已同步 // 资产: %u | 持仓: %u | 净值: %.2f USDT [实时只读]"),
                                eng->RealOkx.BalanceCount, eng->RealOkx.PositionCount, eng->RealOkx.TotalValuationUsdt);
                }
            }
            else if (eng->RealOkx.CliLoggedIn)
            {
                SStr_Copy(eng->RealOkx.StatusNote, PickLang(eng, S("OKX OAuth 已登录 // 部分读取受限 — 请检查网络或会话"),
                                                            S("OKX OAUTH LOGGED IN // PARTIAL READ — CHECK NETWORK OR SESSION")));
            }
            else if (eng->RealOkx.LastSyncEpochSec > 0)
            {
                SStr_Copy(eng->RealOkx.StatusNote,
                          PickLang(eng, S("OKX CLI 未登录 // 请在终端运行 `okx auth login`（当前使用本地种子行情）"),
                                   S("OKX CLI NOT LOGGED IN // RUN `okx auth login` IN TERMINAL (USING LOCAL SEED)")));
            }
            else
            {
                SStr_Copy(eng->RealOkx.StatusNote, PickLang(eng, S("OKX CLI 就绪 // 点击 [同步 OKX] 获取实盘只读快照"),
                                                            S("OKX CLI READY // CLICK [SYNC OKX] FOR LIVE READ-ONLY SNAPSHOT")));
            }
        }

        void PushToast(EngineState* eng, u8 kind, const SChar* title, const SChar* msg)
        {
            eng->PendingToastKind = kind;
            SStr_Copy(eng->LastToastTitle, title ? title : PickLang(eng, S("系统通知"), S("SYSTEM")));
            SStr_Copy(eng->LastToastMsg, msg ? msg : S(""));
        }
    } // namespace EngineDetail

    const SChar* BarIntervalName(u32 barIndex)
    {
        return barIndex < 6 ? c_bars[barIndex] : c_bars[2];
    }

    const SChar* LedgerDisplayName(LedgerKind kind, UiLang lang)
    {
        const bool zh = (lang == UiLang::ZhCN);
        if (kind == LedgerKind::Sandbox) return zh ? S("02 / 100K 独立沙盒") : S("02 / SANDBOX 100K");
        return zh ? S("01 / OKX 实盘镜像") : S("01 / OKX MIRROR");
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
        EngineDetail::PopulateSeedTelemetry(s, s.Type == InstType::Swap ? 0.00010 : 0.0);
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
            if (eng->InstrumentCount >= MaxInstruments)
            {
                EngineDetail::PushToast(
                    eng, 3, EngineDetail::PickLang(eng, S("自选列表已满"), S("WATCHLIST FULL")),
                    EngineDetail::PickLang(eng, S("最多同时监控 48 个交易标的，请先移除不常用标的。"),
                                           S("Maximum 48 watchlist instruments reached; remove unused symbols first.")));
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
            SChar trySwap[32], trySpot[32];
            SStr_Format(trySwap, S("%s-USDT-SWAP"), cleanId);
            const i32 swapCat = FindCatalogIndex(eng, trySwap);
            if (swapCat >= 0) return AddCatalogInstrumentToWatchlist(eng, (u32)swapCat, markFavorite, selectNow);

            SStr_Format(trySpot, S("%s-USDT"), cleanId);
            const i32 spotCat = FindCatalogIndex(eng, trySpot);
            if (spotCat >= 0) return AddCatalogInstrumentToWatchlist(eng, (u32)spotCat, markFavorite, selectNow);

            SStr_Copy(cleanId, trySwap);
        }

        if (eng->InstrumentCount >= MaxInstruments)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("自选列表已满"), S("WATCHLIST FULL")),
                                    EngineDetail::PickLang(eng, S("最多同时监控 48 个交易标的，请先移除不常用标的。"),
                                                           S("Maximum 48 watchlist instruments reached; remove unused symbols first.")));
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
            {S("BTC-USDT-SWAP"), S("BTC"), InstType::Swap, 0.1, 0.001, 0.01, 96840.0, +2.34, 6840.0, +0.00012},
            {S("ETH-USDT-SWAP"), S("ETH"), InstType::Swap, 0.01, 0.01, 0.1, 3642.5, +3.18, 3920.0, +0.00015},
            {S("SOL-USDT-SWAP"), S("SOL"), InstType::Swap, 0.01, 0.1, 1.0, 218.4, -1.26, 1840.0, -0.00004},
            {S("BTC-USDT"), S("BTC"), InstType::Spot, 0.1, 0.0001, 1.0, 96815.0, +2.31, 2410.0, 0.0},
            {S("ETH-USDT"), S("ETH"), InstType::Spot, 0.01, 0.001, 1.0, 3640.2, +3.12, 1620.0, 0.0},
            {S("SOL-USDT"), S("SOL"), InstType::Spot, 0.01, 0.01, 1.0, 218.2, -1.29, 890.0, 0.0},
            {S("OKB-USDT"), S("OKB"), InstType::Spot, 0.01, 0.01, 1.0, 54.8, +0.94, 125.0, 0.0},
            {S("DOGE-USDT"), S("DOGE"), InstType::Spot, 0.00001, 1.0, 1.0, 0.3845, +4.62, 960.0, 0.0},
            // --- Extended Major OKX USDT SWAP & SPOT Catalog ---
            {S("DOGE-USDT-SWAP"), S("DOGE"), InstType::Swap, 0.00001, 10.0, 1000.0, 0.3848, +4.68, 2180.0, +0.00018},
            {S("XRP-USDT-SWAP"), S("XRP"), InstType::Swap, 0.0001, 1.0, 100.0, 2.4180, +5.42, 2640.0, +0.00014},
            {S("XRP-USDT"), S("XRP"), InstType::Spot, 0.0001, 0.1, 1.0, 2.4165, +5.38, 1120.0, 0.0},
            {S("BNB-USDT-SWAP"), S("BNB"), InstType::Swap, 0.1, 0.01, 0.01, 694.2, +1.45, 540.0, +0.00008},
            {S("BNB-USDT"), S("BNB"), InstType::Spot, 0.1, 0.001, 1.0, 693.8, +1.42, 260.0, 0.0},
            {S("SUI-USDT-SWAP"), S("SUI"), InstType::Swap, 0.0001, 1.0, 1.0, 4.2650, +6.84, 1290.0, +0.00022},
            {S("SUI-USDT"), S("SUI"), InstType::Spot, 0.0001, 0.1, 1.0, 4.2620, +6.79, 580.0, 0.0},
            {S("PEPE-USDT-SWAP"), S("PEPE"), InstType::Swap, 0.00000001, 100000.0, 10000000.0, 0.00001845, +8.92, 1460.0, +0.00026},
            {S("PEPE-USDT"), S("PEPE"), InstType::Spot, 0.00000001, 10000.0, 1.0, 0.00001842, +8.85, 740.0, 0.0},
            {S("LINK-USDT-SWAP"), S("LINK"), InstType::Swap, 0.001, 0.1, 1.0, 23.840, +3.65, 690.0, +0.00011},
            {S("LINK-USDT"), S("LINK"), InstType::Spot, 0.001, 0.01, 1.0, 23.825, +3.61, 310.0, 0.0},
            {S("AVAX-USDT-SWAP"), S("AVAX"), InstType::Swap, 0.01, 0.1, 1.0, 42.65, -0.84, 520.0, +0.00006},
            {S("AVAX-USDT"), S("AVAX"), InstType::Spot, 0.01, 0.01, 1.0, 42.62, -0.86, 240.0, 0.0},
            {S("ADA-USDT-SWAP"), S("ADA"), InstType::Swap, 0.0001, 10.0, 100.0, 1.0840, +2.14, 610.0, +0.00010},
            {S("ADA-USDT"), S("ADA"), InstType::Spot, 0.0001, 1.0, 1.0, 1.0832, +2.11, 290.0, 0.0},
            {S("TON-USDT-SWAP"), S("TON"), InstType::Swap, 0.001, 0.1, 1.0, 5.642, -1.12, 340.0, +0.00005},
            {S("TON-USDT"), S("TON"), InstType::Spot, 0.001, 0.01, 1.0, 5.638, -1.15, 180.0, 0.0},
            {S("ARB-USDT-SWAP"), S("ARB"), InstType::Swap, 0.0001, 1.0, 10.0, 0.9420, +1.88, 410.0, +0.00009},
            {S("ARB-USDT"), S("ARB"), InstType::Spot, 0.0001, 0.1, 1.0, 0.9415, +1.85, 195.0, 0.0},
            {S("OP-USDT-SWAP"), S("OP"), InstType::Swap, 0.0001, 0.1, 1.0, 2.1240, +2.46, 380.0, +0.00010},
            {S("OP-USDT"), S("OP"), InstType::Spot, 0.0001, 0.1, 1.0, 2.1225, +2.42, 165.0, 0.0},
            {S("APT-USDT-SWAP"), S("APT"), InstType::Swap, 0.001, 0.1, 1.0, 11.480, -0.62, 320.0, +0.00004},
            {S("APT-USDT"), S("APT"), InstType::Spot, 0.001, 0.01, 1.0, 11.472, -0.65, 145.0, 0.0},
            {S("NEAR-USDT-SWAP"), S("NEAR"), InstType::Swap, 0.001, 0.1, 10.0, 6.285, +3.04, 395.0, +0.00012},
            {S("NEAR-USDT"), S("NEAR"), InstType::Spot, 0.001, 0.1, 1.0, 6.280, +3.01, 175.0, 0.0},
            {S("LTC-USDT-SWAP"), S("LTC"), InstType::Swap, 0.01, 0.01, 1.0, 118.40, +1.76, 460.0, +0.00008},
            {S("LTC-USDT"), S("LTC"), InstType::Spot, 0.01, 0.001, 1.0, 118.35, +1.74, 210.0, 0.0},
            {S("BCH-USDT-SWAP"), S("BCH"), InstType::Swap, 0.1, 0.01, 0.1, 512.6, +0.92, 290.0, +0.00007},
            {S("BCH-USDT"), S("BCH"), InstType::Spot, 0.1, 0.001, 1.0, 512.3, +0.89, 135.0, 0.0},
            {S("UNI-USDT-SWAP"), S("UNI"), InstType::Swap, 0.001, 0.1, 1.0, 14.260, +4.15, 350.0, +0.00013},
            {S("UNI-USDT"), S("UNI"), InstType::Spot, 0.001, 0.01, 1.0, 14.250, +4.11, 160.0, 0.0},
            {S("AAVE-USDT-SWAP"), S("AAVE"), InstType::Swap, 0.01, 0.01, 0.1, 342.80, +5.64, 480.0, +0.00016},
            {S("AAVE-USDT"), S("AAVE"), InstType::Spot, 0.01, 0.001, 1.0, 342.50, +5.59, 220.0, 0.0},
            {S("TRUMP-USDT-SWAP"), S("TRUMP"), InstType::Swap, 0.001, 0.1, 1.0, 28.450, +7.32, 920.0, +0.00024},
            {S("TRUMP-USDT"), S("TRUMP"), InstType::Spot, 0.001, 0.01, 1.0, 28.420, +7.26, 490.0, 0.0},
            {S("HYPE-USDT-SWAP"), S("HYPE"), InstType::Swap, 0.001, 0.1, 1.0, 26.180, +6.18, 780.0, +0.00019},
            {S("WIF-USDT-SWAP"), S("WIF"), InstType::Swap, 0.0001, 1.0, 1.0, 2.3450, -2.42, 640.0, -0.00006},
            {S("WIF-USDT"), S("WIF"), InstType::Spot, 0.0001, 0.1, 1.0, 2.3430, -2.45, 280.0, 0.0},
            {S("ONDO-USDT-SWAP"), S("ONDO"), InstType::Swap, 0.0001, 1.0, 10.0, 1.6420, +3.88, 310.0, +0.00011},
            {S("ONDO-USDT"), S("ONDO"), InstType::Spot, 0.0001, 0.1, 1.0, 1.6405, +3.84, 150.0, 0.0},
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
            EngineDetail::PopulateSeedTelemetry(s, c_catalogPresets[i].Funding);
            EngineDetail::SeedCandlesForInstrument(eng, i, s.LastPrice);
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
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&mirror, 25000.0, 25000.0);
        EngineDetail::RefreshLedgerValuation(eng, &mirror);

        PaperLedger& sandbox = eng->Ledgers[(u8)LedgerKind::Sandbox];
        memset(&sandbox, 0, sizeof(PaperLedger));
        sandbox.Kind = LedgerKind::Sandbox;
        SStr_Copy(sandbox.Name, LedgerDisplayName(LedgerKind::Sandbox, eng->Language));
        sandbox.InitialEquityUsdt = 100000.0;
        sandbox.CashUsdt = 100000.0;
        sandbox.NextOrderId = 5001;
        sandbox.NextPositionId = 1;
        sandbox.TableRevision = 1;
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&sandbox, 100000.0, 100000.0);
        EngineDetail::RefreshLedgerValuation(eng, &sandbox);

        eng->ActiveLedger = LedgerKind::Mirror;

        // Default AI Config (OpenAI / Gemini Dual Protocol + Env Auto-Probe)
        eng->AiCfg.Protocol = AiProtocol::OpenAiCompatible;
        SStr_Copy(eng->AiCfg.BaseUrl, S("https://api.openai.com/v1"));
        SStr_Copy(eng->AiCfg.ModelName, S("gpt-4o-mini"));
        eng->AiCfg.ApiKey[0] = u'\0';

        if (CopyEnvVar("GEMINI_API_KEY", eng->AiCfg.ApiKey, 192))
        {
            eng->AiCfg.Protocol = AiProtocol::GeminiNative;
            SStr_Copy(eng->AiCfg.BaseUrl, S("https://generativelanguage.googleapis.com/v1beta"));
            SStr_Copy(eng->AiCfg.ModelName, S("gemini-2.5-flash"));
        }
        else if (CopyEnvVar("OPENAI_API_KEY", eng->AiCfg.ApiKey, 192))
        {
            eng->AiCfg.Protocol = AiProtocol::OpenAiCompatible;
            CopyEnvVar("OPENAI_BASE_URL", eng->AiCfg.BaseUrl, 192);
        }

        LoadEngineState(eng);
        EngineDetail::SyncLocalizedEngineNames(eng);

        SStr_Copy(eng->AiState.LastSourceLabel, EngineDetail::PickLang(eng, S("待命 // 本地量化 + LLM"), S("STANDBY // QUANT + LLM")));
        SStr_Copy(eng->AiState.MarketRegime, EngineDetail::PickLang(eng, S("趋势与盘口深度就绪"), S("TREND + DEPTH READY")));
        SStr_Copy(
            eng->AiState.Summary,
            EngineDetail::PickLang(eng,
                                   S("AI 战术副驾已就绪。同步 OKX 只读实盘资产或点击 ")
                                       S("[战术分析]，即可生成含入场位、仓位、止盈止损与一键模拟执行的终末地矿物策略卡。"),
                                   S("AI Tactical Copilot ready. Sync your OKX read-only portfolio or click [ANALYZE] to generate ")
                                       S("Endfield mineral strategy cards with entry, size, TP/SL, and 1-click simulated execution.")));
    }
} // namespace Trade
