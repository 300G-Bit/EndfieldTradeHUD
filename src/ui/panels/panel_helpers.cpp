#include "ui/panels/ui_state.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        bool IsAnyTextEntryFocused()
        {
            const UI::KeyboardFocusInfo focus = UI::GetKeyboardFocus();
            if (focus.State != UI::KeyboardFocusState::Active || !focus.TargetID.IsValid()) return false;
            return UI::GetElement(focus.TargetID) != nullptr;
        }
    } // namespace

    u64 NowSeconds()
    {
        return UI::GetFrameTimeUs() / 1000000ull;
    }

    u8 PriceDecimalsForTick(f64 tick)
    {
        if (tick >= 0.01) return 2;
        if (tick >= 0.001) return 3;
        if (tick >= 0.0001) return 4;
        if (tick >= 0.00001) return 5;
        return 6;
    }

    u8 QtyDecimalsForLot(f64 lot)
    {
        if (lot >= 1.0) return 0;
        if (lot >= 0.1) return 1;
        if (lot >= 0.01) return 2;
        if (lot >= 0.001) return 3;
        if (lot >= 0.0001) return 4;
        if (lot >= 0.00001) return 5;
        return 6;
    }

    f64 EffectiveNumberFieldStep(f64 rawStep, u8 decimals)
    {
        f64 minRepresentable = 1.0;
        for (u8 d = 0; d < decimals && d < 6; d++)
            minRepresentable *= 0.1;
        if (!std::isfinite(rawStep) || rawStep <= 0.0) return minRepresentable;
        return rawStep < minRepresentable ? minRepresentable : rawStep;
    }

    f64 EffectiveMaxLeverage(const Trade::InstrumentSpec& spec)
    {
        if (spec.Type == Trade::InstType::Spot) return 1.0;
        if (!std::isfinite(spec.MaxLeverage) || spec.MaxLeverage < 1.0) return 20.0;
        return spec.MaxLeverage > 100.0 ? 100.0 : spec.MaxLeverage;
    }

    f64 EffectiveMinOrderQty(const Trade::InstrumentSpec& spec)
    {
        const f64 lot = (std::isfinite(spec.LotSize) && spec.LotSize > 0.0) ? spec.LotSize : 0.0001;
        if (!std::isfinite(spec.MinOrderQty) || spec.MinOrderQty <= lot) return lot;
        return spec.MinOrderQty;
    }

    u32 BuildLeveragePresets(const Trade::InstrumentSpec& spec, f64 outLevs[5])
    {
        if (!outLevs) return 0;
        const f64 maxLev = floor(EffectiveMaxLeverage(spec) + 1e-6);
        if (maxLev <= 1.0)
        {
            outLevs[0] = 1.0;
            return 1;
        }

        constexpr f64 c_base[5] = {1.0, 3.0, 5.0, 10.0, 20.0};
        u32 count = 0;
        for (u32 i = 0; i < 5; i++)
            if (c_base[i] <= maxLev + 1e-6) outLevs[count++] = c_base[i];
        if (count == 5 && maxLev > 20.0 + 0.5)
            outLevs[4] = maxLev;
        else if (count > 0 && count < 5 && fabs(outLevs[count - 1] - maxLev) > 0.5)
            outLevs[count++] = maxLev;
        return count;
    }

    void ResetNumberFieldState(UI::NumberField::State*& fieldState)
    {
        if (!fieldState) return;
        if (UI::NumberField::IsFocused(fieldState)) UI::ClearKeyboardFocus();
        UI::NumberField::ReleaseState(fieldState);
        fieldState = UI::NumberField::MakeState();
    }

    void ResetTicketFields(AppState* state)
    {
        if (!state) return;
        ResetNumberFieldState(state->PriceField);
        ResetNumberFieldState(state->TicketTriggerField);
        ResetNumberFieldState(state->QtyField);
        ResetNumberFieldState(state->TpField);
        ResetNumberFieldState(state->SlField);
    }

    void ResetChartOrderFields(AppState* state)
    {
        if (!state) return;
        ResetNumberFieldState(state->ChartPriceField);
        ResetNumberFieldState(state->ChartTriggerField);
        ResetNumberFieldState(state->ChartQtyField);
        ResetNumberFieldState(state->ChartTpField);
        ResetNumberFieldState(state->ChartSlField);
    }

    void ClearApiCredentialInputs(AppState* state)
    {
        if (!state) return;
        if (state->ApiKeyInput) UI::TextInput::Clear(state->ApiKeyInput);
        if (state->ApiSecretInput) UI::TextInput::Clear(state->ApiSecretInput);
        if (state->ApiPassphraseInput) UI::TextInput::Clear(state->ApiPassphraseInput);
    }

    bool IsTpPriceInvalid(Trade::InstType instType, Trade::OrderSide side, f64 refPrice, f64 tpPrice)
    {
        if (!std::isfinite(tpPrice) || tpPrice < 0.0) return true;
        if (tpPrice <= 0.0) return false;
        if (instType == Trade::InstType::Spot && side == Trade::OrderSide::Sell) return true;
        if (!std::isfinite(refPrice) || refPrice <= 0.0) return false;
        return (side == Trade::OrderSide::Buy) ? (tpPrice <= refPrice) : (tpPrice >= refPrice);
    }

    bool IsSlPriceInvalid(Trade::InstType instType, Trade::OrderSide side, f64 refPrice, f64 slPrice)
    {
        if (!std::isfinite(slPrice) || slPrice < 0.0) return true;
        if (slPrice <= 0.0) return false;
        if (instType == Trade::InstType::Spot && side == Trade::OrderSide::Sell) return true;
        if (!std::isfinite(refPrice) || refPrice <= 0.0) return false;
        return (side == Trade::OrderSide::Buy) ? (slPrice >= refPrice) : (slPrice <= refPrice);
    }

    void AdjustTpSlForSideChange(const Trade::InstrumentSpec& spec, Trade::OrderSide oldSide, Trade::OrderSide newSide, f64 refPrice,
                                 f64* ioTpPrice, f64* ioSlPrice)
    {
        if (!ioTpPrice || !ioSlPrice || oldSide == newSide) return;
        if (spec.Type == Trade::InstType::Spot && newSide == Trade::OrderSide::Sell)
        {
            *ioTpPrice = 0.0;
            *ioSlPrice = 0.0;
            return;
        }
        if (!std::isfinite(refPrice) || refPrice <= 0.0)
        {
            *ioTpPrice = 0.0;
            *ioSlPrice = 0.0;
            return;
        }

        const f64 minPx = spec.TickSize > 0.0 ? spec.TickSize : 1e-8;
        if (*ioTpPrice > 0.0 && IsTpPriceInvalid(spec.Type, newSide, refPrice, *ioTpPrice))
        {
            const f64 dist = fabs(*ioTpPrice - refPrice);
            const f64 mirrored = (newSide == Trade::OrderSide::Buy) ? (refPrice + dist) : (refPrice - dist);
            *ioTpPrice = (mirrored > minPx) ? Trade::SnapPriceToTick(mirrored, spec.TickSize) : 0.0;
        }
        if (*ioSlPrice > 0.0 && IsSlPriceInvalid(spec.Type, newSide, refPrice, *ioSlPrice))
        {
            const f64 dist = fabs(*ioSlPrice - refPrice);
            const f64 mirrored = (newSide == Trade::OrderSide::Buy) ? (refPrice - dist) : (refPrice + dist);
            *ioSlPrice = (mirrored > minPx) ? Trade::SnapPriceToTick(mirrored, spec.TickSize) : 0.0;
        }
    }

    bool ContainsSubstringIgnoreCase(const SChar* haystack, const SChar* needle)
    {
        if (!needle || needle[0] == u'\0') return true;
        if (!haystack || haystack[0] == u'\0') return false;
        for (u32 i = 0; haystack[i] != u'\0'; i++)
        {
            u32 j = 0;
            while (needle[j] != u'\0' && haystack[i + j] != u'\0')
            {
                u32 hc = (u32)haystack[i + j];
                u32 nc = (u32)needle[j];
                if (hc >= u'A' && hc <= u'Z') hc += (u'a' - u'A');
                if (nc >= u'A' && nc <= u'Z') nc += (u'a' - u'A');
                if (hc != nc) break;
                j++;
            }
            if (needle[j] == u'\0') return true;
        }
        return false;
    }

    namespace
    {
        bool StartsWithIgnoreCaseAscii(const SChar* text, const SChar* prefix)
        {
            if (!prefix || prefix[0] == u'\0') return true;
            if (!text) return false;
            for (u32 i = 0; prefix[i] != u'\0'; i++)
            {
                u32 tc = (u32)text[i];
                u32 pc = (u32)prefix[i];
                if (tc == 0) return false;
                if (tc >= u'A' && tc <= u'Z') tc += (u'a' - u'A');
                if (pc >= u'A' && pc <= u'Z') pc += (u'a' - u'A');
                if (tc != pc) return false;
            }
            return true;
        }

        bool ContainsNonAscii(const SChar* text)
        {
            if (!text) return false;
            for (u32 i = 0; text[i] != u'\0'; i++)
            {
                if ((u32)text[i] >= 0x80u) return true;
            }
            return false;
        }

        bool IsUsStockCategoryShortcut(const SChar* q)
        {
            if (!q || !q[0]) return false;
            if (ContainsSubstringIgnoreCase(q, S("美股"))) return true;
            return SStr_CompareIgnoreCaseAscii(q, S("us")) == 0 || SStr_CompareIgnoreCaseAscii(q, S("stock")) == 0 ||
                   SStr_CompareIgnoreCaseAscii(q, S("stocks")) == 0 || SStr_CompareIgnoreCaseAscii(q, S("us stock")) == 0 ||
                   SStr_CompareIgnoreCaseAscii(q, S("us stocks")) == 0 || SStr_CompareIgnoreCaseAscii(q, S("usstock")) == 0;
        }

        bool IsMetalsCategoryShortcut(const SChar* q)
        {
            if (!q || !q[0]) return false;
            if (ContainsSubstringIgnoreCase(q, S("金属"))) return true;
            return SStr_CompareIgnoreCaseAscii(q, S("metal")) == 0 || SStr_CompareIgnoreCaseAscii(q, S("metals")) == 0;
        }

        u64 ComputeWatchlistMembershipHash(const Trade::EngineState& eng)
        {
            u64 h = 14695981039346656037ull;
            h = (h ^ (u64)eng.InstrumentCount) * 1099511628211ull;
            for (u32 i = 0; i < eng.InstrumentCount; i++)
            {
                const Trade::InstrumentSpec& s = eng.Instruments[i];
                h = (h ^ (u64)(s.InWatchlist ? 1u : 0u)) * 1099511628211ull;
                for (u32 k = 0; s.InstId[k] != u'\0' && k < 24; k++)
                    h = (h ^ (u64)s.InstId[k]) * 1099511628211ull;
            }
            if (eng.CatalogCount > 0)
            {
                const SChar* firstId = eng.Catalog[0].InstId;
                const SChar* lastId = eng.Catalog[eng.CatalogCount - 1].InstId;
                for (u32 k = 0; firstId[k] != u'\0' && k < 16; k++)
                    h = (h ^ (u64)firstId[k]) * 1099511628211ull;
                for (u32 k = 0; lastId[k] != u'\0' && k < 16; k++)
                    h = (h ^ (u64)lastId[k]) * 1099511628211ull;
            }
            return h;
        }
    } // namespace

    bool TextHasNonAscii(const SChar* text)
    {
        return ContainsNonAscii(text);
    }

    i32 RankCatalogSymbolMatch(const SChar* instId, const SChar* baseCcy, Trade::InstCategory category, const SChar* query, u32 queryLen,
                               bool queryHasCjk)
    {
        if (!query || queryLen == 0) return 0;
        if (SStr_CompareIgnoreCaseAscii(baseCcy, query) == 0 || SStr_CompareIgnoreCaseAscii(instId, query) == 0) return 0;
        if (StartsWithIgnoreCaseAscii(baseCcy, query) || StartsWithIgnoreCaseAscii(instId, query)) return 1;
        if (ContainsSubstringIgnoreCase(instId, query) || ContainsSubstringIgnoreCase(baseCcy, query)) return 2;

        struct AliasPair
        {
            const SChar* Keyword;
            const SChar* Ticker;
        };
        constexpr AliasPair c_aliases[] = {
            {S("英伟达"), S("NVDA")}, {S("特斯拉"), S("TSLA")},  {S("苹果"), S("AAPL")},      {S("微软"), S("MSFT")},
            {S("谷歌"), S("GOOG")},   {S("亚马逊"), S("AMZN")},  {S("脸书"), S("META")},      {S("超威"), S("AMD")},
            {S("奈飞"), S("NFLX")},   {S("微策略"), S("MSTR")},  {S("黄金"), S("XAU")},       {S("白银"), S("XAG")},
            {S("原油"), S("OIL")},    {S("比特币"), S("BTC")},   {S("以太坊"), S("ETH")},     {S("狗狗币"), S("DOGE")},
            {S("索拉纳"), S("SOL")},  {S("瑞波"), S("XRP")},     {S("佩佩"), S("PEPE")},      {S("nvidia"), S("NVDA")},
            {S("tesla"), S("TSLA")},  {S("apple"), S("AAPL")},   {S("microsoft"), S("MSFT")}, {S("google"), S("GOOG")},
            {S("amazon"), S("AMZN")}, {S("netflix"), S("NFLX")}, {S("coinbase"), S("COIN")},  {S("palantir"), S("PLTR")},
            {S("gold"), S("XAU")},    {S("silver"), S("XAG")},
        };
        const bool allowAliasPrefix = queryHasCjk ? (queryLen >= 2) : (queryLen >= 3);
        for (u32 i = 0; i < (u32)(sizeof(c_aliases) / sizeof(c_aliases[0])); i++)
        {
            const bool kwHit = ContainsSubstringIgnoreCase(query, c_aliases[i].Keyword) ||
                               (allowAliasPrefix && ContainsSubstringIgnoreCase(c_aliases[i].Keyword, query));
            if (kwHit && ContainsSubstringIgnoreCase(baseCcy, c_aliases[i].Ticker)) return 2;
        }

        if (category == Trade::InstCategory::UsStock && IsUsStockCategoryShortcut(query)) return 3;
        if (category == Trade::InstCategory::Metals && IsMetalsCategoryShortcut(query)) return 3;
        return -1;
    }

    u32 TrimSearchQuery(const SChar* raw, SChar* outBuf, u32 cap)
    {
        if (!outBuf || cap == 0) return 0;
        outBuf[0] = u'\0';
        if (!raw) return 0;

        u32 start = 0;
        while (raw[start] == u' ' || raw[start] == u'\t')
            start++;
        u32 end = SStr_Length(raw);
        while (end > start && (raw[end - 1] == u' ' || raw[end - 1] == u'\t'))
            end--;

        const u32 len = (end > start) ? ((end - start) < (cap - 1) ? (end - start) : (cap - 1)) : 0;
        for (u32 i = 0; i < len; i++)
            outBuf[i] = raw[start + i];
        outBuf[len] = u'\0';
        return len;
    }

    void EnsureFilteredCatalogCache(AppState* state, const SChar* rawQuery)
    {
        const u64 searchRev = UI::TextInput::Revision(state->WatchSearchInput);
        const u64 watchHash = ComputeWatchlistMembershipHash(state->Engine);
        const u32 catCount = state->Engine.CatalogCount < Trade::MaxCatalogItems ? state->Engine.CatalogCount : Trade::MaxCatalogItems;

        if (state->CatalogCacheValid && state->CachedWatchSearchRev == searchRev && state->CachedCatalogFilter == state->CatalogFilter &&
            state->CachedCatalogCount == catCount && state->CachedWatchMaskHash == watchHash)
        {
            return;
        }

        const bool queryOrFilterChanged =
            !state->CatalogCacheValid || state->CachedWatchSearchRev != searchRev || state->CachedCatalogFilter != state->CatalogFilter;

        state->CachedWatchSearchRev = searchRev;
        state->CachedCatalogFilter = state->CatalogFilter;
        state->CachedCatalogCount = catCount;
        state->CachedWatchMaskHash = watchHash;
        state->CatalogCacheValid = true;

        SChar query[128];
        const u32 qLen = TrimSearchQuery(rawQuery, query, 128);
        const bool qHasCjk = ContainsNonAscii(query);

        u32 stockCount = 0;
        i8 itemRanks[Trade::MaxCatalogItems];
        bool itemInWatch[Trade::MaxCatalogItems];

        for (u32 cIdx = 0; cIdx < catCount; cIdx++)
        {
            const Trade::CatalogInstrument& cat = state->Engine.Catalog[cIdx];
            if (cat.Category == Trade::InstCategory::UsStock) stockCount++;

            if ((state->CatalogFilter == 1 && cat.Category != Trade::InstCategory::UsStock) ||
                (state->CatalogFilter == 2 && cat.Type != Trade::InstType::Swap) ||
                (state->CatalogFilter == 3 && cat.Type != Trade::InstType::Spot))
            {
                itemRanks[cIdx] = -1;
                itemInWatch[cIdx] = false;
                continue;
            }

            const i32 rank = RankCatalogSymbolMatch(cat.InstId, cat.BaseCcy, cat.Category, query, qLen, qHasCjk);
            itemRanks[cIdx] = (i8)rank;
            if (rank >= 0)
            {
                const i32 existingIdx = Trade::FindInstrumentIndex(&state->Engine, cat.InstId);
                itemInWatch[cIdx] = (existingIdx >= 0 && state->Engine.Instruments[(u32)existingIdx].InWatchlist);
            }
            else
                itemInWatch[cIdx] = false;
        }

        state->CachedCatalogStockCount = stockCount;
        u32 outCount = 0;
        const i32 maxTier = (qLen == 0) ? 0 : 3;
        for (i32 tier = 0; tier <= maxTier; tier++)
        {
            for (u32 pass = 0; pass < 2; pass++)
            {
                const bool wantInWatch = (pass == 1);
                for (u32 cIdx = 0; cIdx < catCount; cIdx++)
                    if (itemRanks[cIdx] == (i8)tier && itemInWatch[cIdx] == wantInWatch)
                        state->FilteredCatalogIndices[outCount++] = (u16)cIdx;
            }
        }
        state->FilteredCatalogCount = outCount;

        if (queryOrFilterChanged && state->CatalogListView && UI::ListView::ScrollPixels(state->CatalogListView) > 0.5f && outCount > 0)
            UI::ListView::RevealKey(state->CatalogListView, 1);
    }

    void HandleGlobalChartShortcuts(AppState* state)
    {
        if (!state) return;

        // Global Ctrl+K / Cmd+K Command Palette toggle (works from anywhere in workspace or Settings)
        for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
        {
            const bool hasPrimary = (evt->Modifiers & (::Input::Modifier::Control | ::Input::Modifier::Super)) != 0;
            const bool hasAlt = (evt->Modifiers & ::Input::Modifier::Alt) != 0;
            if (evt->Kind == UI::EventKind::Key && evt->KeyPhase == ::Input::KeyPhase::Press && hasPrimary && !hasAlt &&
                (evt->Key == ::Input::Keys::Character(u'k') || evt->Key == ::Input::Keys::Character(u'K')))
            {
                UI::ConsumeEvent(evt);
                if (state->CmdPaletteOpen)
                    CloseCommandPalette(state);
                else
                    OpenCommandPalette(state);
                return;
            }
        }

        if (state->Engine.Confirm.Active || state->CmdPaletteOpen || IsAnyTextEntryFocused()) return;

        constexpr u16 c_blockMods = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
        bool escTriggered = false;
        bool spaceTriggered = false;
        bool slashTriggered = false;
        bool rulerToggled = false;
        i32 pickedBarIdx = -1;

        for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
        {
            if ((evt->Modifiers & c_blockMods) != 0) continue;
            if (evt->Kind == UI::EventKind::Key && evt->KeyPhase == ::Input::KeyPhase::Press)
            {
                if (evt->Key == ::Input::Keys::Escape)
                {
                    if (state->SettingsOpen || state->ChartView.RulerModeActive || state->ChartView.Draft.Active || state->WatchAddOpen ||
                        state->EditingTpSlPosId != 0 || state->EditingMarginPosId != 0 || state->EditingAmendOrderId != 0 ||
                        state->ChartView.ChartMaximized)
                    {
                        escTriggered = true;
                        UI::ConsumeEvent(evt);
                    }
                    continue;
                }
                if (state->SettingsOpen) continue;

                const bool noShift = (evt->Modifiers & ::Input::Modifier::Shift) == 0;
                if (evt->Key == ::Input::Keys::Space || evt->Key == ::Input::Keys::Character(u' '))
                {
                    spaceTriggered = true;
                    UI::ConsumeEvent(evt);
                }
                else if (noShift && evt->Key == ::Input::Keys::Character(u'/'))
                {
                    slashTriggered = true;
                    UI::ConsumeEvent(evt);
                }
                else if (evt->Key == ::Input::Keys::Character(u'r') || evt->Key == ::Input::Keys::Character(u'R'))
                {
                    rulerToggled = true;
                    UI::ConsumeEvent(evt);
                }
                else if (noShift && evt->Key.IsCharacter() && evt->Key.AsCharacter() >= u'1' && evt->Key.AsCharacter() <= u'6')
                {
                    pickedBarIdx = (i32)(evt->Key.AsCharacter() - u'1');
                    UI::ConsumeEvent(evt);
                }
            }
            else if (evt->Kind == UI::EventKind::Text && !state->SettingsOpen)
            {
                const u32 cp = evt->CodePoint;
                if (cp == u' ')
                {
                    spaceTriggered = true;
                    UI::ConsumeEvent(evt);
                }
                else if ((slashTriggered && cp == u'/') || (rulerToggled && (cp == u'r' || cp == u'R')) ||
                         (pickedBarIdx >= 0 && cp >= u'1' && cp <= u'6'))
                {
                    UI::ConsumeEvent(evt);
                }
            }
        }

        if (escTriggered)
        {
            if (state->SettingsOpen)
            {
                state->SettingsOpen = false;
                ClearApiCredentialInputs(state);
            }
            else if (state->ChartView.RulerModeActive)
                state->ChartView.RulerModeActive = false;
            else if (state->ChartView.Draft.Active)
            {
                state->ChartPostOnly = false;
                state->ChartDraftWasActive = false;
                ResetChartOrderFields(state);
                Trade::Charts::DismissChartOrder(&state->ChartView);
            }
            else if (state->WatchAddOpen)
            {
                state->WatchAddOpen = false;
                UI::TextInput::Clear(state->WatchSearchInput);
            }
            else if (state->EditingTpSlPosId != 0 || state->EditingMarginPosId != 0 || state->EditingAmendOrderId != 0)
            {
                state->EditingTpSlPosId = 0;
                state->EditingMarginPosId = 0;
                state->EditingAmendOrderId = 0;
            }
            else if (state->ChartView.ChartMaximized)
                state->ChartView.ChartMaximized = false;
        }

        if (slashTriggered && !state->SettingsOpen)
        {
            OpenCommandPalette(state);
            return;
        }
        if (pickedBarIdx >= 0 && !state->SettingsOpen && state->Engine.SelectedBarIndex != (u32)pickedBarIdx)
        {
            SelectBarInterval(state, (u32)pickedBarIdx);
        }
        if (rulerToggled && !state->SettingsOpen) state->ChartView.RulerModeActive = !state->ChartView.RulerModeActive;
        if (spaceTriggered && !state->SettingsOpen)
        {
            state->ChartPostOnly = false;
            Trade::Charts::OpenChartOrderFromSpaceKey(&state->Engine, &state->ChartView);
            state->ChartDraftWasActive = state->ChartView.Draft.Active;
            ResetChartOrderFields(state);
            UI::ClearKeyboardFocus();
        }
    }

    namespace
    {
        bool IsSymbolVisibleInWatchFilter(i32 watchFilter, const Trade::InstrumentSpec& s)
        {
            if (watchFilter == 1 && !s.IsFavorite) return false;
            if (watchFilter == 2 && s.Category != Trade::InstCategory::UsStock) return false;
            if (watchFilter == 3 && s.Type != Trade::InstType::Swap) return false;
            if (watchFilter == 4 && s.Type != Trade::InstType::Spot) return false;
            return true;
        }

        void ComputeDefaultTicketQtyForPrice(AppState* state, const Trade::InstrumentSpec& spec, f64 refPrice)
        {
            const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
            const f64 minQty = EffectiveMinOrderQty(spec);
            const f64 safePx = refPrice > 0.0 ? refPrice : 100.0;
            if (state->TicketQtyInUsdt && refPrice > 0.0)
            {
                const f64 targetUsdt = state->TicketUsdtDraft > 0.0 ? state->TicketUsdtDraft : 1000.0;
                state->TicketUsdtDraft = targetUsdt;
                state->TicketQty = Trade::SnapQtyToLot((targetUsdt + 1e-9) / refPrice, lot);
            }
            else
            {
                state->TicketQty = Trade::SnapQtyToLot(1000.0 / safePx, lot);
                if (state->TicketQty < minQty) state->TicketQty = Trade::SnapQtyToLot(minQty + lot * 0.5, lot);
                if (state->TicketQty < lot) state->TicketQty = lot;
                state->TicketUsdtDraft = (refPrice > 0.0) ? (floor(state->TicketQty * refPrice * 100.0 + 0.5) / 100.0) : 1000.0;
            }
        }
    } // namespace

    void SelectBarInterval(AppState* state, u32 barIdx)
    {
        if (!state || barIdx >= Trade::MaxBarIntervals) return;
        if (state->Engine.SelectedBarIndex == barIdx) return;
        state->Engine.SelectedBarIndex = barIdx;
        Trade::Bridge::OnBarIntervalChanged(&state->Engine);
        Trade::SaveEngineState(&state->Engine);
    }

    void SelectInstrumentByIndex(AppState* state, u32 instIdx)
    {
        if (!state || instIdx >= state->Engine.InstrumentCount) return;
        const bool changed = (state->Engine.SelectedInstrument != instIdx);
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];
        if (!IsSymbolVisibleInWatchFilter(state->WatchFilter, spec)) state->WatchFilter = 0;
        state->Engine.SelectedInstrument = instIdx;
        state->ChartView.PanBars = 0;
        state->ChartView.PanBarsF = 0.0f;
        state->ChartView.TargetPanBarsF = 0.0f;
        state->ChartView.PanVelocityF = 0.0f;
        if (changed) state->ScrambleStartUs = 0ull;
        state->ChartPostOnly = false;
        state->ChartDraftWasActive = false;
        ResetChartOrderFields(state);
        Trade::Charts::DismissChartOrder(&state->ChartView);
        SyncTicketToInstrument(state, instIdx);
        Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
        Trade::SaveEngineState(&state->Engine);
    }

    void SyncTicketToInstrument(AppState* state, u32 instIdx)
    {
        if (!state || instIdx >= state->Engine.InstrumentCount) return;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];
        state->TicketBoundInst = instIdx;
        state->TicketNeedsInitialPrice = (spec.LastPrice <= 0.0);
        state->TicketPrice = (spec.LastPrice > 0.0) ? Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize) : 0.0;
        const f64 px = state->TicketPrice > 0.0 ? state->TicketPrice : spec.LastPrice;
        ComputeDefaultTicketQtyForPrice(state, spec, px);
        const f64 maxLev = EffectiveMaxLeverage(spec);
        if (spec.Type == Trade::InstType::Spot)
        {
            state->TicketLeverage = 1.0;
            state->TicketReduceOnly = false;
        }
        else
        {
            if (state->TicketLeverage < 1.0) state->TicketLeverage = 3.0;
            if (state->TicketLeverage > maxLev) state->TicketLeverage = maxLev;
        }
        state->TicketTp = 0.0;
        state->TicketSl = 0.0;
        state->TicketPostOnly = false;
        state->ChartPostOnly = false;
        ResetTicketFields(state);
    }

    void RefreshTicketInitialPrice(AppState* state)
    {
        if (!state || state->Engine.InstrumentCount == 0) return;
        if (state->TicketBoundInst != state->Engine.SelectedInstrument)
        {
            SyncTicketToInstrument(state, state->Engine.SelectedInstrument);
            return;
        }
        if (!state->TicketNeedsInitialPrice || state->TicketBoundInst >= state->Engine.InstrumentCount) return;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[state->TicketBoundInst];
        if (spec.LastPrice <= 0.0) return;

        state->TicketNeedsInitialPrice = false;
        if (state->TicketPrice <= 0.0)
        {
            state->TicketPrice = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
            const f64 px = state->TicketPrice > 0.0 ? state->TicketPrice : spec.LastPrice;
            ComputeDefaultTicketQtyForPrice(state, spec, px);
            ResetNumberFieldState(state->PriceField);
            ResetNumberFieldState(state->QtyField);
        }
    }

    f64 ComputePercentOrderQty(const AppState* state, const Trade::InstrumentSpec& spec, Trade::OrderSide side, Trade::OrderType ordType,
                               f64 refPrice, f64 leverage, f64 fraction, bool reduceOnly)
    {
        if (!state || !std::isfinite(refPrice) || refPrice <= 0.0 || fraction <= 0.0) return 0.0;
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

        if (spec.Type == Trade::InstType::Spot && side == Trade::OrderSide::Sell)
        {
            f64 held = 0.0;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (ledger.Positions[i].Type == Trade::InstType::Spot && SStr_Compare(ledger.Positions[i].InstId, spec.InstId) == 0)
                    held += ledger.Positions[i].Quantity;
            }
            f64 openLocked = 0.0;
            if (!(ordType == Trade::OrderType::Market && reduceOnly))
            {
                for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                {
                    const Trade::PaperOrder& o = ledger.OpenOrders[i];
                    if (o.Status == Trade::OrderStatus::Open && !o.IsTriggerOrder && o.Type == Trade::InstType::Spot &&
                        o.Side == Trade::OrderSide::Sell && SStr_Compare(o.InstId, spec.InstId) == 0)
                        openLocked += o.Quantity;
                }
            }
            const f64 avail = (held > openLocked) ? (held - openLocked) : 0.0;
            const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0001;
            if (avail + 1e-12 < lot) return 0.0;
            f64 q = floor(((avail * fraction) + 1e-12) / lot) * lot;
            if (q < lot) q = lot;
            return q;
        }

        if (spec.Type == Trade::InstType::Swap && reduceOnly)
        {
            const Trade::PosSide reqExistingSide = (side == Trade::OrderSide::Buy) ? Trade::PosSide::Short : Trade::PosSide::Long;
            f64 posQty = 0.0;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                const Trade::PaperPosition& p = ledger.Positions[i];
                if (p.Type == Trade::InstType::Swap && p.Side == reqExistingSide && SStr_Compare(p.InstId, spec.InstId) == 0)
                    posQty += p.Quantity;
            }
            f64 reservedRo = 0.0;
            if (ordType == Trade::OrderType::Limit)
            {
                for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                {
                    const Trade::PaperOrder& o = ledger.OpenOrders[i];
                    if (o.Status == Trade::OrderStatus::Open && !o.IsTriggerOrder && o.Type == Trade::InstType::Swap && o.ReduceOnly &&
                        o.Side == side && SStr_Compare(o.InstId, spec.InstId) == 0)
                        reservedRo += o.Quantity;
                }
            }
            const f64 avail = (posQty > reservedRo) ? (posQty - reservedRo) : 0.0;
            const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
            if (avail + 1e-12 < lot) return 0.0;
            f64 q = floor(((avail * fraction) + 1e-12) / lot) * lot;
            if (q < lot) q = lot;
            return q;
        }

        const f64 lev = (spec.Type == Trade::InstType::Spot) ? 1.0 : (leverage > 1.0 ? leverage : 1.0);
        const bool isMaker = (ordType == Trade::OrderType::Limit);
        f64 feeRate = (spec.Type == Trade::InstType::Spot)
                          ? (isMaker ? state->Engine.RealOkx.SpotMakerFee : state->Engine.RealOkx.SpotTakerFee)
                          : (isMaker ? state->Engine.RealOkx.SwapMakerFee : state->Engine.RealOkx.SwapTakerFee);
        if (!std::isfinite(feeRate) || feeRate < 0.0) feeRate = (spec.Type == Trade::InstType::Spot) ? 0.001 : 0.0005;

        const f64 cashPerUnit = refPrice * ((1.0 / lev) + feeRate);
        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
        const f64 usableUsdt = (ledger.CashUsdt > 0.0 ? ledger.CashUsdt : 0.0) * fraction * 0.999;
        if (cashPerUnit <= 0.0 || usableUsdt < lot * cashPerUnit) return 0.0;
        return floor((usableUsdt / cashPerUnit) / lot) * lot;
    }

    void ApplyQuickPercentSize(AppState* state, f64 fraction)
    {
        if (!state) return;
        UI::ClearKeyboardFocus();
        const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
        const f64 px = ResolveOrderRefPrice(state->TicketType, state->TicketIsStopOrder, state->TicketPrice, state->TicketTriggerPrice,
                                            spec.LastPrice);
        if (px <= 0.0) return;
        state->TicketQty = ComputePercentOrderQty(state, spec, state->TicketSide, state->TicketType, px, state->TicketLeverage, fraction,
                                                  state->TicketReduceOnly);
        state->TicketUsdtDraft = floor(state->TicketQty * px * 100.0 + 0.5) / 100.0;
        ResetNumberFieldState(state->QtyField);
    }

    // Tactile Obsidian chamfered pill button (Anodized Mineral Plate for active mode/tab, Cyan for active overlay)
    bool BuildToolbarPill(const SChar* id, const SChar* label, bool active, bool overlayAccent, u16 heightPx, u16 padX, u8 fontSize)
    {
        const Color idleCol = Obsidian::SecondaryText();
        const Color actCol = overlayAccent ? Obsidian::CyanText() : Obsidian::ActivePlateText();
        UI::Element& btnEl = UI::Button::Begin(id, UI::Button::Options{}
                                                       .FlexShrink(0)
                                                       .Height(UI::SizePixels(heightPx))
                                                       .Padding(UI::Padding(0, padX))
                                                       .Border(UI::Border(0))
                                                       .BackgroundColor(Color(0, 0, 0, 0))
                                                       .JustifyContent(UI::JustifyContent::Center)
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .KeyboardFocusable(false)
                                                       .SuppressInteractionOverlays()
                                                       .RenderBackground(Obsidian::RenderToolbarPillAnimatedBg));
        const f32 activeT = Obsidian::Motion::SampleState(btnEl.ID.Value ^ 0x51A9F301ull, active ? 1.0f : 0.0f, 167.0f);
        Obsidian::Detail::RecordPillVisual(btnEl.ID.Value, activeT, active, overlayAccent, false);
        {
            const u8 safeSz = Obsidian::HasCjk(label) && fontSize < 11 ? 11 : (fontSize < 10 ? 10 : fontSize);
            UI::TextOptions txtOpts{};
            txtOpts.FontSize(safeSz)
                .FontFamily(Obsidian::FontForText(label, false))
                .FontColor(Color::Lerp(idleCol, actCol, activeT))
                .TextWrap(UI::TextWrap::NoWrap);
            if (active || activeT > 0.55f) txtOpts.FontWeight(Obsidian::EmphasisWeight(safeSz));
            UI::Text(S("lbl"), Trade::FrameText(label), txtOpts);
        }
        const UI::ElementResult res = UI::Button::End();
        if (res.MousePressed(::Input::PointerButton::Left) || res.Activated()) UI::ClearKeyboardFocus();
        return res.Activated();
    }
} // namespace Trade::Panels
