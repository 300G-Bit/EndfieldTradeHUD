#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "services/ai/ai_copilot.h"
#include "ui/theme/endfield_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;
    } // namespace

    // =========================================================================
    // 3. Left Rail: True Custom Watchlist (Favorites, Catalog Search/Add) + OKX Status
    // =========================================================================
    void BuildLeftWatchlistRail(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;

        u32 activeWatchCount = 0;
        for (u32 i = 0; i < state->Engine.InstrumentCount; i++)
        {
            if (state->Engine.Instruments[i].InWatchlist) activeWatchCount++;
        }

        UI::BeginContainer(S("left_rail"), UI::ElementOptions{}
                                               .Width(UI::SizePixels(238))
                                               .Height(UI::SizeFill())
                                               .Column()
                                               .Gap(6)
                                               .Padding(UI::Padding(9))
                                               .PixelSnapping(false)
                                               .RenderBackground(Endfield::RenderDarkChamferPanel));
        {
            SChar cntBuf[24];
            I18n::FormatWatchCount(cntBuf, 24, lang, activeWatchCount);
            Endfield::BuildSectionHeader(S("hdr_watch"), I18n::WatchLead(lang), I18n::WatchTitle(lang), S("OKX V5"), cntBuf);

            // Filter tabs: wf_all | wf_fav | wf_swap | wf_spot + btn_watch_add
            UI::BeginContainer(S("watch_filter_row"),
                               UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(3));
            {
                if (BuildToolbarPill(S("wf_all"), I18n::WatchFilterAll(lang), state->WatchFilter == 0, false, 21, 5, 10))
                    state->WatchFilter = 0;
                if (BuildToolbarPill(S("wf_fav"), I18n::WatchFilterFav(lang), state->WatchFilter == 1, false, 21, 5, 10))
                    state->WatchFilter = 1;
                if (BuildToolbarPill(S("wf_swap"), I18n::WatchFilterSwap(lang), state->WatchFilter == 2, false, 21, 5, 10))
                    state->WatchFilter = 2;
                if (BuildToolbarPill(S("wf_spot"), I18n::WatchFilterSpot(lang), state->WatchFilter == 3, false, 21, 5, 10))
                    state->WatchFilter = 3;

                UI::MakeElement(S("wf_sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(1)).Height(UI::SizePixels(1)));

                if (BuildToolbarPill(S("btn_watch_add"), I18n::WatchAddBtn(lang), state->WatchAddOpen, true, 21, 6, 10))
                {
                    state->WatchAddOpen = !state->WatchAddOpen;
                    if (state->WatchAddOpen)
                        UI::TextInput::RequestFocus(state->WatchSearchInput, true);
                    else
                        UI::ClearKeyboardFocus();
                }
            }
            UI::EndContainer();

            // Inline OKX Catalog Search & Add Drawer
            if (state->WatchAddOpen)
            {
                UI::BeginContainer(S("watch_add_drawer"), UI::ElementOptions{}
                                                              .Width(UI::SizeFill())
                                                              .Padding(UI::Padding(6))
                                                              .Column()
                                                              .Gap(4)
                                                              .BackgroundColor(Endfield::WellBg())
                                                              .Border(UI::Border(1, 1, 1, 2))
                                                              .BorderColor(Endfield::Tokens::Cyan));
                {
                    const UI::TextInput::Result sRes = UI::TextInput::Build(
                        S("watch_search_input"), state->WatchSearchInput,
                        UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Placeholder(I18n::WatchSearchPlaceholder(lang)));

                    const SString qStr = UI::TextInput::Text(state->WatchSearchInput);
                    const SChar* query = qStr.Data ? qStr.Data->Base : S("");

                    if (sRes.Submitted && query[0] != u'\0')
                    {
                        const i32 addedByEnter = Trade::AddSymbolByIdToWatchlist(&state->Engine, query, true, true);
                        if (addedByEnter >= 0)
                        {
                            state->WatchAddOpen = false;
                            state->ChartView.PanBars = 0;
                            Trade::Charts::DismissChartOrder(&state->ChartView);
                            SyncTicketToInstrument(state, (u32)addedByEnter);
                            Trade::Ai::RunLocalQuantAnalysis(&state->Engine);
                            Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                            UI::TextInput::Clear(state->WatchSearchInput);
                            UI::ClearKeyboardFocus();
                        }
                    }

                    UI::BeginContainer(S("watch_cat_list"), UI::ElementOptions{}
                                                                .Width(UI::SizeFill())
                                                                .MaxHeight(UI::SizePixels(156))
                                                                .Column()
                                                                .Gap(3)
                                                                .Overflow(UI::Overflow::Auto));
                    {
                        i32 pendingAddCat = -1;
                        u32 shown = 0;
                        // Pass 0: unadded matches first so `+ 自选` buttons appear immediately at top; Pass 1: already-added matches
                        for (u32 pass = 0; pass < 2 && shown < 14; pass++)
                        {
                            for (u32 cIdx = 0; cIdx < state->Engine.CatalogCount && shown < 14; cIdx++)
                            {
                                const Trade::CatalogInstrument& cat = state->Engine.Catalog[cIdx];
                                if (query[0] != u'\0' && !ContainsSubstringIgnoreCase(cat.InstId, query) &&
                                    !ContainsSubstringIgnoreCase(cat.BaseCcy, query))
                                {
                                    continue;
                                }

                                const i32 existingIdx = Trade::FindInstrumentIndex(&state->Engine, cat.InstId);
                                const bool alreadyIn = (existingIdx >= 0 && state->Engine.Instruments[(u32)existingIdx].InWatchlist);
                                if ((pass == 0 && alreadyIn) || (pass == 1 && !alreadyIn)) continue;

                                shown++;
                                SChar rowId[28], btnId[28], pxStr[28];
                                SStr_Format(rowId, S("cat_row_%u"), cIdx);
                                SStr_Format(btnId, S("add_cat_%u"), cIdx);
                                Trade::FormatPrice(pxStr, 28, cat.LastPrice, cat.TickSize);

                                UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                                 .Width(UI::SizeFill())
                                                                                 .Padding(UI::Padding(3, 5))
                                                                                 .Row()
                                                                                 .AlignItems(UI::AlignItems::Center)
                                                                                 .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                                 .Gap(4)
                                                                                 .BackgroundColor(Endfield::PanelBg())
                                                                                 .Border(UI::Border(1))
                                                                                 .BorderColor(Endfield::SubtleRingColor()));
                                {
                                    UI::BeginContainer(S("lhs"),
                                                       UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(1));
                                    {
                                        UI::Text(S("id"), FrameText(cat.InstId),
                                                 UI::TextOptions{}
                                                     .FontSize(10)
                                                     .Bold()
                                                     .FontFamily(Endfield::DisplayFontFamily())
                                                     .FontColor(Endfield::TitleText())
                                                     .TextWrap(UI::TextWrap::NoWrap)
                                                     .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                        UI::Text(S("px"), FrameText(pxStr),
                                                 UI::TextOptions{}
                                                     .FontSize(9)
                                                     .FontFamily(Endfield::MonoFontFamily())
                                                     .FontColor(Endfield::SteelText())
                                                     .TextWrap(UI::TextWrap::NoWrap));
                                    }
                                    UI::EndContainer();

                                    if (alreadyIn)
                                    {
                                        const SChar* addedTxt = I18n::WatchAddedBadge(lang);
                                        UI::Text(S("added"), FrameText(addedTxt),
                                                 UI::TextOptions{}
                                                     .FlexShrink(0)
                                                     .FontSize(9)
                                                     .FontFamily(Endfield::FontForText(addedTxt, true))
                                                     .FontColor(Endfield::PositiveInk()));
                                    }
                                    else if (BuildToolbarPill(UI::CopyFrameText(btnId), I18n::WatchAddActionBtn(lang), false, true, 20, 6,
                                                              9))
                                    {
                                        pendingAddCat = (i32)cIdx;
                                    }
                                }
                                UI::EndContainer();
                            }
                        }

                        if (pendingAddCat >= 0)
                        {
                            const i32 addedIdx = Trade::AddCatalogInstrumentToWatchlist(&state->Engine, (u32)pendingAddCat, true, true);
                            if (addedIdx >= 0)
                            {
                                state->WatchAddOpen = false;
                                state->ChartView.PanBars = 0;
                                Trade::Charts::DismissChartOrder(&state->ChartView);
                                SyncTicketToInstrument(state, (u32)addedIdx);
                                Trade::Ai::RunLocalQuantAnalysis(&state->Engine);
                                Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                                UI::TextInput::Clear(state->WatchSearchInput);
                                UI::ClearKeyboardFocus();
                            }
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }

            // Active Watchlist Instrument Rows
            UI::BeginContainer(S("watch_list"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .FlexGrow(1)
                                                    .MinHeight(UI::SizePixels(0))
                                                    .Column()
                                                    .Gap(4)
                                                    .Overflow(UI::Overflow::Auto));
            {
                i32 pendingStarInst = -1;
                i32 pendingRemoveInst = -1;
                i32 pendingSelectInst = -1;
                u32 visibleRows = 0;

                for (u32 i = 0; i < state->Engine.InstrumentCount; i++)
                {
                    const Trade::InstrumentSpec& s = state->Engine.Instruments[i];
                    if (!s.InWatchlist) continue;
                    if (state->WatchFilter == 1 && !s.IsFavorite) continue;
                    if (state->WatchFilter == 2 && s.Type != Trade::InstType::Swap) continue;
                    if (state->WatchFilter == 3 && s.Type != Trade::InstType::Spot) continue;

                    visibleRows++;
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
                                                                      .PixelSnapping(false)
                                                                      .SuppressInteractionOverlays()
                                                                      .RenderBackground(active ? Endfield::RenderWatchlistActiveRowBg
                                                                                               : Endfield::RenderWatchlistRowBg));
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
                                UI::BeginButton(UI::CopyFrameText(starId), UI::ButtonOptions{}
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
                                    UI::Text(S("s"), FrameText(starGlyph),
                                             UI::TextOptions{}
                                                 .FontSize(11)
                                                 .FontFamily(Endfield::CjkFontFamily())
                                                 .FontColor(s.IsFavorite ? Endfield::AccentInk() : Endfield::SteelText()));
                                }
                                if (UI::EndButton().Activated()) starClicked = true;

                                UI::Text(S("sym"), FrameText(s.InstId),
                                         UI::TextOptions{}
                                             .FlexShrink(1)
                                             .MinWidth(UI::SizePixels(0))
                                             .FontSize(11)
                                             .Bold()
                                             .FontFamily(Endfield::DisplayFontFamily())
                                             .FontColor(active ? Endfield::TitleText() : Endfield::BodyText())
                                             .TextWrap(UI::TextWrap::NoWrap)
                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            }
                            UI::EndContainer();

                            UI::BeginContainer(S("rhs"),
                                               UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(4));
                            {
                                UI::Text(S("chg"), FrameText(chgTxt),
                                         UI::TextOptions{}
                                             .FontSize(10)
                                             .FontFamily(Endfield::MonoFontFamily())
                                             .FontColor(s.Change24hPct >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));

                                if (activeWatchCount > 1)
                                {
                                    UI::BeginButton(UI::CopyFrameText(rmId), UI::ButtonOptions{}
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
                                                     .FontFamily(Endfield::DisplayFontFamily())
                                                     .FontColor(Endfield::SteelText())
                                                     .TextWrap(UI::TextWrap::NoWrap));
                                    }
                                    if (UI::EndButton().Activated()) rmClicked = true;
                                }
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();

                        UI::BeginContainer(S("r2"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Row()
                                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                        .AlignItems(UI::AlignItems::Center));
                        {
                            const SChar* tpLbl = I18n::InstPerpOrSpot(lang, s.Type);
                            UI::Text(S("tp"), FrameText(tpLbl),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Endfield::FontForText(tpLbl, true))
                                         .FontColor(active ? Endfield::AccentInk() : Endfield::SteelText()));
                            UI::Text(S("px"), FrameText(pxTxt),
                                     UI::TextOptions{}
                                         .FontSize(11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::BodyText()));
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

                if (visibleRows == 0 && state->WatchFilter == 1)
                {
                    const SChar* emptyFav = I18n::WatchEmptyFavHint(lang);
                    UI::Text(S("empty_fav"), FrameText(emptyFav),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(10)
                                 .FontFamily(Endfield::FontForText(emptyFav, true))
                                 .FontColor(Endfield::SteelText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }

                if (pendingStarInst >= 0)
                {
                    Trade::ToggleFavoriteInstrument(&state->Engine, (u32)pendingStarInst);
                }
                if (pendingRemoveInst >= 0)
                {
                    const u32 prevSel = state->Engine.SelectedInstrument;
                    if (Trade::RemoveInstrumentFromWatchlist(&state->Engine, (u32)pendingRemoveInst) &&
                        state->Engine.SelectedInstrument != prevSel)
                    {
                        state->ChartView.PanBars = 0;
                        Trade::Charts::DismissChartOrder(&state->ChartView);
                        SyncTicketToInstrument(state, state->Engine.SelectedInstrument);
                        Trade::Ai::RunLocalQuantAnalysis(&state->Engine);
                    }
                }
                if (pendingSelectInst >= 0)
                {
                    state->Engine.SelectedInstrument = (u32)pendingSelectInst;
                    state->ChartView.PanBars = 0;
                    Trade::Charts::DismissChartOrder(&state->ChartView);
                    SyncTicketToInstrument(state, (u32)pendingSelectInst);
                    Trade::Ai::RunLocalQuantAnalysis(&state->Engine);
                }
            }
            UI::EndContainer();

            // Read-Only OKX Account Bridge Status Box
            UI::BeginContainer(S("okx_status_box"),
                               UI::ElementOptions{}
                                   .Width(UI::SizeFill())
                                   .Padding(UI::Padding(6, 8, 6, 10))
                                   .Column()
                                   .Gap(3)
                                   .BackgroundColor(Endfield::WellBg())
                                   .Border(UI::Border(1, 1, 1, 3))
                                   .BorderColor(state->Engine.RealOkx.Synced ? Endfield::Tokens::Green : Endfield::Tokens::Cyan));
            {
                const SChar* hdrTxt = I18n::OkxStatusHeader(lang, state->Engine.RealOkx.Synced);
                UI::Text(S("st_hdr"), FrameText(hdrTxt),
                         UI::TextOptions{}
                             .FontSize(10)
                             .Bold()
                             .FontFamily(Endfield::FontForText(hdrTxt, true))
                             .FontColor(state->Engine.RealOkx.Synced ? Endfield::PositiveInk() : Endfield::CyanInk())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));

                SChar valLine[80];
                I18n::FormatOkxNetLine(valLine, 80, lang, state->Engine.RealOkx.TotalValuationUsdt, state->Engine.RealOkx.BalanceCount);
                UI::Text(S("st_val"), FrameText(valLine),
                         UI::TextOptions{}
                             .FontSize(10)
                             .FontFamily(Endfield::FontForText(valLine, true))
                             .FontColor(Endfield::BodyText())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
