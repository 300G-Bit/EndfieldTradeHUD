#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/obsidian_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void PushWatchCmd(Trade::Satellite::SatelliteCmdKind kind, u32 u32Arg = 0u, const SChar* txt = nullptr)
        {
            Trade::Satellite::SatelliteDeckCmd cmd = {};
            cmd.Kind = kind;
            cmd.U32Arg = u32Arg;
            if (txt) SStr_Copy(cmd.TextArg, 32, txt);
            Trade::Satellite::PushClientDeckCommand(cmd);
        }
    } // namespace

    // =========================================================================
    // 3. Left Rail: True Custom Watchlist (Favorites, US Stocks, Virtualized 2048-Catalog Drawer)
    // =========================================================================
    void BuildLeftWatchlistRail(AppState* state, bool fillWidth, bool omitRightBorder, bool standaloneWindow)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isZh = Trade::IsZh(lang);
        const bool isDeckSat = Trade::Satellite::IsDeckSatelliteProcess();

        u32 activeWatchCount = 0;
        for (u32 i = 0; i < state->Engine.InstrumentCount; i++)
        {
            if (state->Engine.Instruments[i].InWatchlist) activeWatchCount++;
        }

        const i32 availW = UI::GetWindowSize().Width - (state->Engine.Prefs.ShowRightOrderRail ? 268 : 0);
        const u16 watchW = (u16)(availW >= 1360 ? 286 : (availW >= 1160 ? 264 : 256));

        UI::ElementOptions panelOpts = UI::ElementOptions{}.Height(UI::SizeFill()).Column().Gap(0).BackgroundColor(Obsidian::PanelBg());
        if (fillWidth)
            panelOpts.Width(UI::SizeFill()).FlexGrow(1).MinWidth(UI::SizePixels(0));
        else
            panelOpts.FlexShrink(0).Width(UI::SizePixels(watchW));
        if (!omitRightBorder) panelOpts.Border(UI::Border(0, 1, 0, 0)).BorderColor(Obsidian::CadLineColor());

        UI::BeginContainer(S("watchlist_panel"), panelOpts);
        {
            if (!standaloneWindow)
            {
                SChar cntBuf[24];
                I18n::FormatWatchCount(cntBuf, 24, lang, activeWatchCount);
                BuildDetachableDeckBezel(state, Trade::DeckModuleId::Watchlist, S("hdr_watch"), S("MOD // 01 · WATCHLIST"), cntBuf,
                                         S("btn_popout_watchlist"));
            }

            UI::BeginContainer(S("watch_body"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .FlexGrow(1)
                                                    .MinHeight(UI::SizePixels(0))
                                                    .Padding(UI::Padding(5, 7))
                                                    .Column()
                                                    .Gap(4));
            {
                Obsidian::BuildSteppedUnitGroove(S("unit_01"), S("UNIT // #01"));

                // Filter tabs: wf_all | wf_fav | wf_stock | wf_swap | wf_spot + btn_watch_add (fits on 1 line in both ZH and EN)
                const u16 wfPad = 4;
                const u8 wfFont = isZh ? 11 : 10;
                UI::BeginContainer(
                    S("watch_filter_row"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(isZh ? 2 : 2));
                {
                    if (BuildToolbarPill(S("wf_all"), I18n::WatchFilterAll(lang), state->WatchFilter == 0, false, 22, wfPad, wfFont))
                        state->WatchFilter = 0;
                    if (BuildToolbarPill(S("wf_fav"), I18n::WatchFilterFav(lang), state->WatchFilter == 1, false, 22, wfPad, wfFont))
                        state->WatchFilter = 1;
                    if (BuildToolbarPill(S("wf_stock"), I18n::WatchFilterStock(lang), state->WatchFilter == 2, true, 22, wfPad, wfFont))
                        state->WatchFilter = 2;
                    if (BuildToolbarPill(S("wf_swap"), I18n::WatchFilterSwap(lang), state->WatchFilter == 3, false, 22, wfPad, wfFont))
                        state->WatchFilter = 3;
                    if (BuildToolbarPill(S("wf_spot"), I18n::WatchFilterSpot(lang), state->WatchFilter == 4, false, 22, wfPad, wfFont))
                        state->WatchFilter = 4;

                    UI::MakeElement(S("wf_sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(1)).Height(UI::SizePixels(1)));

                    if (BuildToolbarPill(S("btn_watch_add"), I18n::WatchAddBtn(lang), state->WatchAddOpen, true, 22, isZh ? 5 : 4, wfFont))
                    {
                        state->WatchAddOpen = !state->WatchAddOpen;
                        if (state->WatchAddOpen)
                        {
                            state->CatalogCacheValid = false;
                            UI::TextInput::RequestFocus(state->WatchSearchInput, true);
                        }
                        else
                        {
                            UI::TextInput::Clear(state->WatchSearchInput);
                            UI::ClearKeyboardFocus();
                        }
                    }
                }
                UI::EndContainer();

                // Inline OKX Full Catalog Search & Add Drawer (Virtualized UI::ListView over up to 2,048 instruments)
                if (state->WatchAddOpen)
                {
                    const f32 drwT = Obsidian::Motion::SampleEntrance(0xADDD0A01ull, 1ull, 155.0f, false);
                    UI::Element& drawerEl = UI::BeginContainer(S("watch_add_drawer"), UI::ElementOptions{}
                                                                                          .Width(UI::SizeFill())
                                                                                          .Padding(UI::Padding(6))
                                                                                          .Column()
                                                                                          .Gap(5)
                                                                                          .BackgroundColor(Obsidian::WellBg())
                                                                                          .Border(UI::Border(1, 1, 1, 2))
                                                                                          .BorderColor(Obsidian::CyanBorder()));
                    Obsidian::Motion::ApplySlideEntrance(drawerEl, drwT, 4.0f, 0.0f, 0.45f);
                    {
                        const UI::TextInput::Result sRes = UI::TextInput::Build(S("watch_search_input"), state->WatchSearchInput,
                                                                                UI::TextInput::Options{}
                                                                                    .Small()
                                                                                    .Width(UI::SizeFill())
                                                                                    .LeadingIcon(Icons::Id::Search)
                                                                                    .Clearable()
                                                                                    .Placeholder(I18n::WatchSearchPlaceholder(lang)));

                        if (sRes.Cancelled)
                        {
                            state->WatchAddOpen = false;
                            UI::TextInput::Clear(state->WatchSearchInput);
                            UI::ClearKeyboardFocus();
                        }

                        const SString qStr = UI::TextInput::Text(state->WatchSearchInput);
                        const SChar* rawQuery = qStr.Data ? qStr.Data->Base : S("");
                        EnsureFilteredCatalogCache(state, rawQuery);

                        // Category filter pills inside search drawer + live catalog telemetry count
                        UI::BeginContainer(S("cat_filter_row"), UI::ElementOptions{}
                                                                    .Width(UI::SizeFill())
                                                                    .Row()
                                                                    .FlexWrap(true)
                                                                    .AlignItems(UI::AlignItems::Center)
                                                                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                    .Gap(3));
                        {
                            UI::BeginContainer(S("cat_pills"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(3));
                            {
                                if (BuildToolbarPill(S("cat_f_all"), I18n::WatchFilterAll(lang), state->CatalogFilter == 0, false, 21, 4,
                                                     isZh ? 11 : 10))
                                    state->CatalogFilter = 0;
                                if (BuildToolbarPill(S("cat_f_stock"), I18n::WatchFilterStock(lang), state->CatalogFilter == 1, true, 21, 4,
                                                     isZh ? 11 : 10))
                                    state->CatalogFilter = 1;
                                if (BuildToolbarPill(S("cat_f_swap"), I18n::WatchFilterSwap(lang), state->CatalogFilter == 2, false, 21, 4,
                                                     isZh ? 11 : 10))
                                    state->CatalogFilter = 2;
                                if (BuildToolbarPill(S("cat_f_spot"), I18n::WatchFilterSpot(lang), state->CatalogFilter == 3, false, 21, 4,
                                                     isZh ? 11 : 10))
                                    state->CatalogFilter = 3;
                            }
                            UI::EndContainer();

                            SChar catStat[32];
                            if (isZh)
                                SStr_Format(catStat, S("%u 美股/%u"), state->CachedCatalogStockCount, state->Engine.CatalogCount);
                            else
                                SStr_Format(catStat, S("%u US/%u"), state->CachedCatalogStockCount, state->Engine.CatalogCount);
                            UI::Text(S("cat_cnt"), FrameText(catStat),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(isZh ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(catStat, true))
                                         .FontColor(Obsidian::SteelText())
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        UI::EndContainer();

                        SChar trimmedSubmit[128];
                        const u32 trimmedLen = TrimSearchQuery(rawQuery, trimmedSubmit, 128);
                        if (sRes.Submitted && trimmedLen > 0)
                        {
                            const i32 firstCatMatch = (state->FilteredCatalogCount > 0) ? (i32)state->FilteredCatalogIndices[0] : -1;
                            if (isDeckSat)
                            {
                                if (firstCatMatch >= 0)
                                    PushWatchCmd(Trade::Satellite::SatelliteCmdKind::AddCatalogWatchlist, (u32)firstCatMatch);
                                else
                                    PushWatchCmd(Trade::Satellite::SatelliteCmdKind::AddSymbolWatchlist, 0u, trimmedSubmit);
                                state->WatchAddOpen = false;
                                state->CatalogCacheValid = false;
                                UI::TextInput::Clear(state->WatchSearchInput);
                                UI::ClearKeyboardFocus();
                            }
                            else
                            {
                                const i32 addedByEnter =
                                    firstCatMatch >= 0
                                        ? Trade::AddCatalogInstrumentToWatchlist(&state->Engine, (u32)firstCatMatch, true, true)
                                        : Trade::AddSymbolByIdToWatchlist(&state->Engine, trimmedSubmit, true, true);
                                if (addedByEnter >= 0)
                                {
                                    state->WatchAddOpen = false;
                                    state->CatalogCacheValid = false;
                                    state->CmdPaletteCacheValid = false;
                                    UI::TextInput::Clear(state->WatchSearchInput);
                                    UI::ClearKeyboardFocus();
                                    SelectInstrumentByIndex(state, (u32)addedByEnter);
                                }
                            }
                        }

                        i32 pendingAddCat = -1;
                        i32 pendingSelectExisting = -1;
                        if (state->FilteredCatalogCount == 0)
                        {
                            const SChar* noMatch = Trade::Tr(lang, S("未找到匹配标的 — 按 Enter 可尝试直接添加"),
                                                             S("No catalog match — press Enter to add symbol"));
                            UI::Text(S("cat_empty"), FrameText(noMatch),
                                     UI::TextOptions{}
                                         .Width(UI::SizeFill())
                                         .FontSize(isZh ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(noMatch, false))
                                         .FontColor(Obsidian::SteelText())
                                         .TextWrap(UI::TextWrap::Wrap));
                        }
                        else
                        {
                            UI::ListView::Params lvParams = {};
                            lvParams.Rows = {.Rows = nullptr, .Count = (i64)state->FilteredCatalogCount, .UniformRowHeight = 37.0f};

                            UI::ListView::Begin(S("watch_cat_list"), state->CatalogListView, lvParams,
                                                UI::ListView::Options{}
                                                    .Width(UI::SizeFill())
                                                    .Height(UI::SizeFit())
                                                    .MaxHeight(UI::SizePixels(108))
                                                    .Padding(UI::Padding(0))
                                                    .Border(UI::Border(0))
                                                    .BackgroundColor(Color(0, 0, 0, 0))
                                                    .KeyboardFocusable(false)
                                                    .SuppressKeyboardFocusRing());
                            {
                                const i64 visCount = UI::ListView::VisibleRowCount(state->CatalogListView);
                                for (i64 bi = 0; bi < visCount; bi++)
                                {
                                    const i64 ri = UI::ListView::VisibleRowIndex(state->CatalogListView, bi);
                                    if (ri < 0 || ri >= (i64)state->FilteredCatalogCount) continue;

                                    const u32 cIdx = state->FilteredCatalogIndices[(u32)ri];
                                    if (cIdx >= state->Engine.CatalogCount) continue;
                                    const Trade::CatalogInstrument& cat = state->Engine.Catalog[cIdx];
                                    const i32 existingIdx = Trade::FindInstrumentIndex(&state->Engine, cat.InstId);
                                    const bool alreadyIn = (existingIdx >= 0 && state->Engine.Instruments[(u32)existingIdx].InWatchlist);

                                    SChar rowId[28], btnId[28], pxStr[28], metaStr[48];
                                    SStr_Format(rowId, S("cat_row_%u"), cIdx);
                                    SStr_Format(btnId, S("add_cat_%u"), cIdx);
                                    Trade::FormatPrice(pxStr, 28, cat.LastPrice, cat.TickSize);
                                    const SChar* catTag = I18n::InstCategoryTag(lang, cat.Category);
                                    if (catTag[0])
                                        SStr_Format(metaStr, S("[%s]  %s"), catTag, pxStr);
                                    else
                                        SStr_Format(metaStr, S("%s  ·  %s"), I18n::InstPerpOrSpot(lang, cat.Type), pxStr);

                                    bool btnActivated = false;
                                    UI::ListView::BeginRow(state->CatalogListView, ri,
                                                           UI::ElementOptions{}
                                                               .Padding(UI::Padding(1, 0))
                                                               .BackgroundColor(Color(0, 0, 0, 0))
                                                               .SuppressInteractionOverlays());
                                    {
                                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                                         .Width(UI::SizeFill())
                                                                                         .Height(UI::SizeFill())
                                                                                         .Padding(UI::Padding(3, 6))
                                                                                         .Row()
                                                                                         .AlignItems(UI::AlignItems::Center)
                                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                                         .Gap(4)
                                                                                         .BackgroundColor(Obsidian::PanelBg())
                                                                                         .Border(UI::Border(1))
                                                                                         .BorderColor(Obsidian::SubtleRingColor()));
                                        {
                                            UI::BeginContainer(
                                                S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(1));
                                            {
                                                UI::Text(S("id"), FrameText(cat.InstId),
                                                         UI::TextOptions{}
                                                             .Width(UI::SizeFill())
                                                             .FontSize(11)
                                                             .FontWeight(Renderer::FontWeight::Medium)
                                                             .FontFamily(Obsidian::DisplayFontFamily())
                                                             .FontColor(Obsidian::TitleText())
                                                             .TextWrap(UI::TextWrap::NoWrap)
                                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                                UI::Text(S("px"), FrameText(metaStr),
                                                         UI::TextOptions{}
                                                             .Width(UI::SizeFill())
                                                             .FontSize(isZh ? 11 : 10)
                                                             .FontFamily(Obsidian::FontForText(metaStr, true))
                                                             .FontColor(cat.Category == Trade::InstCategory::UsStock
                                                                            ? Obsidian::CyanText()
                                                                            : Obsidian::SteelText())
                                                             .TextWrap(UI::TextWrap::NoWrap)
                                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                            }
                                            UI::EndContainer();

                                            if (alreadyIn)
                                            {
                                                const SChar* addedTxt = I18n::WatchAddedBadge(lang);
                                                UI::Text(S("added"), FrameText(addedTxt),
                                                         UI::TextOptions{}
                                                             .FlexShrink(0)
                                                             .FontSize(isZh ? 11 : 10)
                                                             .FontFamily(Obsidian::FontForText(addedTxt, true))
                                                             .FontColor(Obsidian::PositiveText()));
                                            }
                                            else if (BuildToolbarPill(UI::CopyFrameText(btnId), I18n::WatchAddActionBtn(lang), false, true,
                                                                      20, 6, 9))
                                            {
                                                btnActivated = true;
                                            }
                                        }
                                        UI::EndContainer();
                                    }
                                    const UI::ElementResult lvRowRes = UI::ListView::EndRow(state->CatalogListView);
                                    if (alreadyIn)
                                    {
                                        if (lvRowRes.Activated()) pendingSelectExisting = existingIdx;
                                    }
                                    else if (btnActivated || lvRowRes.Activated())
                                    {
                                        pendingAddCat = (i32)cIdx;
                                    }
                                }
                            }
                            UI::ListView::End(state->CatalogListView);
                        }

                        if (pendingSelectExisting >= 0)
                        {
                            state->WatchAddOpen = false;
                            UI::TextInput::Clear(state->WatchSearchInput);
                            UI::ClearKeyboardFocus();
                            if (isDeckSat)
                                PushWatchCmd(Trade::Satellite::SatelliteCmdKind::SelectInstrument, (u32)pendingSelectExisting);
                            else
                                SelectInstrumentByIndex(state, (u32)pendingSelectExisting);
                        }
                        else if (pendingAddCat >= 0)
                        {
                            if (isDeckSat)
                            {
                                state->WatchAddOpen = false;
                                state->CatalogCacheValid = false;
                                UI::TextInput::Clear(state->WatchSearchInput);
                                UI::ClearKeyboardFocus();
                                PushWatchCmd(Trade::Satellite::SatelliteCmdKind::AddCatalogWatchlist, (u32)pendingAddCat);
                            }
                            else
                            {
                                const i32 addedIdx = Trade::AddCatalogInstrumentToWatchlist(&state->Engine, (u32)pendingAddCat, true, true);
                                if (addedIdx >= 0)
                                {
                                    state->WatchAddOpen = false;
                                    state->CatalogCacheValid = false;
                                    state->CmdPaletteCacheValid = false;
                                    UI::TextInput::Clear(state->WatchSearchInput);
                                    UI::ClearKeyboardFocus();
                                    SelectInstrumentByIndex(state, (u32)addedIdx);
                                }
                            }
                        }
                    }
                    UI::EndContainer();
                }

                // Compact Watchlist Column Sort Bar (sorts local display permutation; Engine.Instruments indices remain 100% stable)
                UI::BeginContainer(S("watch_sort_row"), UI::ElementOptions{}
                                                            .Width(UI::SizeFill())
                                                            .Row()
                                                            .FlexWrap(true)
                                                            .AlignItems(UI::AlignItems::Center)
                                                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                            .Gap(3, 3));
                {
                    UI::BeginContainer(S("sort_pills"), UI::ElementOptions{}
                                                            .FlexShrink(1)
                                                            .MinWidth(UI::SizePixels(0))
                                                            .Row()
                                                            .FlexWrap(true)
                                                            .AlignItems(UI::AlignItems::Center)
                                                            .Gap(3, 3));
                    {
                        if (BuildToolbarPill(S("sort_watch_def"), Trade::Tr(lang, S("默认"), S("DEF")), state->WatchSortMode == 0, false,
                                             19, 5, 9))
                        {
                            state->WatchSortMode = 0;
                        }

                        const SChar* chgSortLbl = Trade::Tr(lang, S("涨跌%"), S("24H%"));
                        if (state->WatchSortMode == 1)
                            chgSortLbl = Trade::Tr(lang, S("涨跌%↓"), S("24H%↓"));
                        else if (state->WatchSortMode == 2)
                            chgSortLbl = Trade::Tr(lang, S("涨跌%↑"), S("24H%↑"));
                        if (BuildToolbarPill(S("sort_watch_chg"), chgSortLbl, state->WatchSortMode == 1 || state->WatchSortMode == 2, true,
                                             19, 5, 9))
                        {
                            if (state->WatchSortMode == 1)
                                state->WatchSortMode = 2;
                            else if (state->WatchSortMode == 2)
                                state->WatchSortMode = 0;
                            else
                                state->WatchSortMode = 1;
                        }

                        const SChar* volSortLbl =
                            state->WatchSortMode == 3 ? Trade::Tr(lang, S("成交额↓"), S("VOL$↓")) : Trade::Tr(lang, S("成交额"), S("VOL$"));
                        if (BuildToolbarPill(S("sort_watch_vol"), volSortLbl, state->WatchSortMode == 3, true, 19, 5, 9))
                        {
                            state->WatchSortMode = (state->WatchSortMode == 3) ? 0 : 3;
                        }

                        const SChar* pxSortLbl =
                            state->WatchSortMode == 4 ? Trade::Tr(lang, S("价格↓"), S("PX↓")) : Trade::Tr(lang, S("价格"), S("PX"));
                        if (BuildToolbarPill(S("sort_watch_px"), pxSortLbl, state->WatchSortMode == 4, true, 19, 5, 9))
                        {
                            state->WatchSortMode = (state->WatchSortMode == 4) ? 0 : 4;
                        }
                    }
                    UI::EndContainer();

                    const SChar* sortTag = Trade::Tr(lang, S("排序"), S("SORT"));
                    UI::Text(S("sort_lbl"), FrameText(sortTag),
                             UI::TextOptions{}
                                 .FlexShrink(0)
                                 .FontSize(isZh ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(sortTag, true))
                                 .FontColor(Obsidian::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                // Active Watchlist Instrument Rows (2px/3px inset prevents clipping 2px outset selection brackets)
                UI::BeginContainer(S("watch_list"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .FlexGrow(1)
                                                        .MinHeight(UI::SizePixels(0))
                                                        .Padding(UI::Padding(2, 3))
                                                        .Column()
                                                        .Gap(4)
                                                        .Overflow(UI::Overflow::Auto));
                {
                    i32 pendingStarInst = -1;
                    i32 pendingRemoveInst = -1;
                    i32 pendingSelectInst = -1;

                    u32 visibleOrder[Trade::MaxInstruments];
                    u32 visibleRows = 0;
                    u64 visibleHash = 14695981039346656037ull;
                    for (u32 i = 0; i < state->Engine.InstrumentCount && visibleRows < Trade::MaxInstruments; i++)
                    {
                        const Trade::InstrumentSpec& s = state->Engine.Instruments[i];
                        if (!s.InWatchlist) continue;
                        if (state->WatchFilter == 1 && !s.IsFavorite) continue;
                        if (state->WatchFilter == 2 && s.Category != Trade::InstCategory::UsStock) continue;
                        if (state->WatchFilter == 3 && s.Type != Trade::InstType::Swap) continue;
                        if (state->WatchFilter == 4 && s.Type != Trade::InstType::Spot) continue;
                        visibleOrder[visibleRows++] = i;
                        visibleHash = (visibleHash ^ (u64)(i + 1u)) * 1099511628211ull;
                    }

                    if (state->WatchSortMode == 0)
                    {
                        state->CachedWatchSortMode = 0;
                        state->CachedWatchOrderCount = 0;
                    }
                    else if (visibleRows > 1)
                    {
                        const u64 nowUs = UI::GetFrameTimeUs();
                        const bool modeOrSetChanged =
                            (state->CachedWatchSortMode != state->WatchSortMode) || (state->CachedWatchFilter != state->WatchFilter) ||
                            (state->CachedWatchOrderCount != visibleRows) || (state->CachedWatchOrderHash != visibleHash);
                        const bool sortDue = modeOrSetChanged || (nowUs >= state->LastWatchSortUs + 500000ull);

                        if (!modeOrSetChanged)
                        {
                            for (u32 k = 0; k < visibleRows; k++)
                                visibleOrder[k] = state->CachedWatchOrder[k];
                        }

                        if (sortDue)
                        {
                            const f64 chgEps = modeOrSetChanged ? 0.0 : 1e-3;
                            for (u32 a = 1; a < visibleRows; a++)
                            {
                                const u32 keyIdx = visibleOrder[a];
                                const Trade::InstrumentSpec& ks = state->Engine.Instruments[keyIdx];
                                u32 b = a;
                                while (b > 0)
                                {
                                    const u32 prevIdx = visibleOrder[b - 1];
                                    const Trade::InstrumentSpec& ps = state->Engine.Instruments[prevIdx];
                                    bool comesBefore = false;
                                    if (state->WatchSortMode == 1)
                                        comesBefore = (ks.Change24hPct > ps.Change24hPct + chgEps);
                                    else if (state->WatchSortMode == 2)
                                        comesBefore = (ks.Change24hPct + chgEps < ps.Change24hPct);
                                    else if (state->WatchSortMode == 3)
                                    {
                                        const f64 volEps = modeOrSetChanged ? 0.0 : (ps.VolUsd24h * 0.0005 + 1.0);
                                        comesBefore = (ks.VolUsd24h > ps.VolUsd24h + volEps);
                                    }
                                    else if (state->WatchSortMode == 4)
                                    {
                                        const f64 pxEps = modeOrSetChanged ? 0.0 : (ps.TickSize > 0.0 ? ps.TickSize * 0.5 : 1e-9);
                                        comesBefore = (ks.LastPrice > ps.LastPrice + pxEps);
                                    }
                                    if (!comesBefore) break;
                                    visibleOrder[b] = prevIdx;
                                    b--;
                                }
                                visibleOrder[b] = keyIdx;
                            }

                            for (u32 k = 0; k < visibleRows; k++)
                                state->CachedWatchOrder[k] = visibleOrder[k];
                            state->CachedWatchOrderCount = visibleRows;
                            state->CachedWatchSortMode = state->WatchSortMode;
                            state->CachedWatchFilter = state->WatchFilter;
                            state->CachedWatchOrderHash = visibleHash;
                            state->LastWatchSortUs = nowUs;
                        }
                    }

                    for (u32 oi = 0; oi < visibleRows; oi++)
                    {
                        const u32 i = visibleOrder[oi];
                        const Trade::InstrumentSpec& s = state->Engine.Instruments[i];
                        const bool active = (i == state->Engine.SelectedInstrument);
                        SChar itemId[32], starId[32], rmId[32], pxTxt[28], chgTxt[24];
                        SStr_Format(itemId, S("inst_%u"), i);
                        SStr_Format(starId, S("star_inst_%u"), i);
                        SStr_Format(rmId, S("rm_inst_%u"), i);
                        Trade::FormatPrice(pxTxt, 28, s.LastPrice, s.TickSize);
                        SStr_Format(chgTxt, S("%s%.2f%%"), s.Change24hPct >= 0.0 ? S("+") : S(""), s.Change24hPct);

                        bool starClicked = false;
                        bool rmClicked = false;

                        UI::BeginContainer(UI::CopyFrameText(itemId), UI::ElementOptions{}
                                                                          .Width(UI::SizeFill())
                                                                          .Padding(UI::Padding(5, 8, 5, 10))
                                                                          .Column()
                                                                          .Gap(2)
                                                                          .Hoverable()
                                                                          .Clickable()
                                                                          .SuppressInteractionOverlays()
                                                                          .RenderBackground(active ? Obsidian::RenderWatchlistActiveRowBg
                                                                                                   : Obsidian::RenderWatchlistRowBg));
                        {
                            UI::BeginContainer(S("r1"), UI::ElementOptions{}
                                                            .Width(UI::SizeFill())
                                                            .Row()
                                                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                            .AlignItems(UI::AlignItems::Center)
                                                            .Gap(4));
                            {
                                UI::BeginContainer(S("lhs"), UI::ElementOptions{}
                                                                 .FlexShrink(1)
                                                                 .MinWidth(UI::SizePixels(0))
                                                                 .Row()
                                                                 .AlignItems(UI::AlignItems::Center)
                                                                 .Gap(4));
                                {
                                    UI::Button::Begin(UI::CopyFrameText(starId), UI::Button::Options{}
                                                                                     .Width(UI::SizePixels(18))
                                                                                     .Height(UI::SizePixels(18))
                                                                                     .Padding(UI::Padding(0))
                                                                                     .Border(UI::Border(0))
                                                                                     .BackgroundColor(Color(0, 0, 0, 0))
                                                                                     .JustifyContent(UI::JustifyContent::Center)
                                                                                     .AlignItems(UI::AlignItems::Center)
                                                                                     .KeyboardFocusable(false)
                                                                                     .SuppressKeyboardFocusRing());
                                    {
                                        const SChar* starGlyph = I18n::WatchStarGlyph(s.IsFavorite);
                                        const Color starCol = s.IsFavorite
                                                                  ? (active ? Obsidian::ActivePlateAccentText() : Obsidian::AccentText())
                                                                  : (active ? Obsidian::ActivePlateSubText() : Obsidian::SteelText());
                                        UI::Text(S("s"), FrameText(starGlyph),
                                                 UI::TextOptions{}.FontSize(11).FontFamily(Obsidian::CjkFontFamily()).FontColor(starCol));
                                    }
                                    if (UI::Button::End().Activated()) starClicked = true;

                                    UI::Text(S("sym"), FrameText(s.InstId),
                                             UI::TextOptions{}
                                                 .FlexShrink(1)
                                                 .MinWidth(UI::SizePixels(0))
                                                 .FontSize(11)
                                                 .FontWeight(Renderer::FontWeight::Medium)
                                                 .FontFamily(Obsidian::DisplayFontFamily())
                                                 .FontColor(active ? Obsidian::ActivePlateText() : Obsidian::BodyText())
                                                 .TextWrap(UI::TextWrap::NoWrap)
                                                 .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                }
                                UI::EndContainer();

                                UI::BeginContainer(S("rhs"),
                                                   UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(4));
                                {
                                    const Color chgCol = s.Change24hPct >= 0.0
                                                             ? (active ? Obsidian::ActivePlatePositiveText() : Obsidian::PositiveText())
                                                             : (active ? Obsidian::ActivePlateNegativeText() : Obsidian::NegativeText());
                                    UI::Text(S("chg"), FrameText(chgTxt),
                                             UI::TextOptions{}
                                                 .FontSize(10)
                                                 .TabularNums(true)
                                                 .FontFamily(Obsidian::MonoFontFamily())
                                                 .FontColor(chgCol));

                                    if (activeWatchCount > 1)
                                    {
                                        UI::Button::Begin(UI::CopyFrameText(rmId), UI::Button::Options{}
                                                                                       .Width(UI::SizeFit())
                                                                                       .MinWidth(UI::SizePixels(18))
                                                                                       .Height(UI::SizePixels(18))
                                                                                       .Padding(UI::Padding(0, 2))
                                                                                       .Border(UI::Border(0))
                                                                                       .BackgroundColor(Color(0, 0, 0, 0))
                                                                                       .JustifyContent(UI::JustifyContent::Center)
                                                                                       .AlignItems(UI::AlignItems::Center)
                                                                                       .KeyboardFocusable(false)
                                                                                       .SuppressKeyboardFocusRing());
                                        {
                                            UI::Text(S("x"), FrameText(S("×")),
                                                     UI::TextOptions{}
                                                         .FontSize(11)
                                                         .FontFamily(Obsidian::DisplayFontFamily())
                                                         .FontColor(active ? Obsidian::ActivePlateSubText() : Obsidian::SteelText())
                                                         .TextWrap(UI::TextWrap::NoWrap));
                                        }
                                        if (UI::Button::End().Activated()) rmClicked = true;
                                    }
                                }
                                UI::EndContainer();
                            }
                            UI::EndContainer();

                            UI::BeginContainer(S("r2"), UI::ElementOptions{}
                                                            .Width(UI::SizeFill())
                                                            .Row()
                                                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                            .AlignItems(UI::AlignItems::Center)
                                                            .Gap(4));
                            {
                                const SChar* catTag = I18n::InstCategoryTag(lang, s.Category);
                                SChar tpBuf[28];
                                if (catTag[0])
                                    SStr_Format(tpBuf, S("%s · %s"), catTag, I18n::InstPerpOrSpot(lang, s.Type));
                                else
                                    SStr_Copy(tpBuf, I18n::InstPerpOrSpot(lang, s.Type));
                                const Color tpCol = (s.Category == Trade::InstCategory::UsStock)
                                                        ? (active ? Obsidian::ActivePlateCyanText() : Obsidian::CyanText())
                                                        : (active ? Obsidian::ActivePlateSubText() : Obsidian::SteelText());
                                UI::Text(S("tp"), FrameText(tpBuf),
                                         UI::TextOptions{}
                                             .FlexShrink(1)
                                             .MinWidth(UI::SizePixels(0))
                                             .FontSize(isZh ? 11 : 10)
                                             .FontFamily(Obsidian::FontForText(tpBuf, true))
                                             .FontColor(tpCol)
                                             .TextWrap(UI::TextWrap::NoWrap)
                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                UI::Text(S("px"), FrameText(pxTxt),
                                         UI::TextOptions{}
                                             .FlexShrink(0)
                                             .FontSize(11)
                                             .FontWeight(Renderer::FontWeight::Medium)
                                             .TabularNums(true)
                                             .FontFamily(Obsidian::MonoFontFamily())
                                             .FontColor(active ? Obsidian::ActivePlateText() : Obsidian::BodyText())
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            UI::EndContainer();
                        }
                        const UI::ElementResult rowRes = UI::EndContainer();

                        if (starClicked)
                            pendingStarInst = (i32)i;
                        else if (rmClicked)
                            pendingRemoveInst = (i32)i;
                        else if (rowRes.Activated() && state->Engine.SelectedInstrument != i)
                            pendingSelectInst = (i32)i;
                    }

                    if (visibleRows == 0)
                    {
                        const SChar* emptyTxt = I18n::WatchEmptyFavHint(lang);
                        if (state->WatchFilter == 2)
                        {
                            emptyTxt = Trade::Tr(lang, S("[ 自选中暂无美股代币 // 点击 `+ 添加` 搜索添加美股代币 ]"),
                                                 S("[ NO US STOCK TOKENS YET // CLICK `+ ADD` TO SEARCH US STOCKS ]"));
                        }
                        else if (state->WatchFilter == 3)
                        {
                            emptyTxt = Trade::Tr(lang, S("[ 自选中暂无永续合约 // 点击 `+ 添加` 搜索添加合约标的 ]"),
                                                 S("[ NO PERPETUAL SWAPS IN WATCHLIST // CLICK `+ ADD` TO ADD SWAPS ]"));
                        }
                        else if (state->WatchFilter == 4)
                        {
                            emptyTxt = Trade::Tr(lang, S("[ 自选中暂无现货标的 // 点击 `+ 添加` 搜索添加现货标的 ]"),
                                                 S("[ NO SPOT SYMBOLS IN WATCHLIST // CLICK `+ ADD` TO ADD SPOT PAIRS ]"));
                        }
                        else if (state->WatchFilter == 0)
                        {
                            emptyTxt = Trade::Tr(lang, S("[ 自选列表为空 // 点击 `+ 添加` 搜索添加交易标的 ]"),
                                                 S("[ WATCHLIST EMPTY // CLICK `+ ADD` TO SEARCH INSTRUMENTS ]"));
                        }

                        Obsidian::BuildHatchedWireframeEmpty(S("empty_fav"), emptyTxt, 68);
                    }

                    if (pendingStarInst >= 0)
                    {
                        if (isDeckSat)
                        {
                            if ((u32)pendingStarInst < state->Engine.InstrumentCount)
                                state->Engine.Instruments[(u32)pendingStarInst].IsFavorite =
                                    !state->Engine.Instruments[(u32)pendingStarInst].IsFavorite;
                            PushWatchCmd(Trade::Satellite::SatelliteCmdKind::ToggleFavorite, (u32)pendingStarInst);
                        }
                        else
                        {
                            Trade::ToggleFavoriteInstrument(&state->Engine, (u32)pendingStarInst);
                            state->CmdPaletteCacheValid = false;
                        }
                    }
                    if (pendingRemoveInst >= 0)
                    {
                        if (isDeckSat)
                            PushWatchCmd(Trade::Satellite::SatelliteCmdKind::RemoveWatchlist, (u32)pendingRemoveInst);
                        else
                        {
                            const u32 prevSel = state->Engine.SelectedInstrument;
                            state->CatalogCacheValid = false;
                            state->CmdPaletteCacheValid = false;
                            if (Trade::RemoveInstrumentFromWatchlist(&state->Engine, (u32)pendingRemoveInst) &&
                                state->Engine.SelectedInstrument != prevSel)
                                SelectInstrumentByIndex(state, state->Engine.SelectedInstrument);
                        }
                    }
                    if (pendingSelectInst >= 0)
                    {
                        if (isDeckSat)
                            PushWatchCmd(Trade::Satellite::SatelliteCmdKind::SelectInstrument, (u32)pendingSelectInst);
                        else
                            SelectInstrumentByIndex(state, (u32)pendingSelectInst);
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
