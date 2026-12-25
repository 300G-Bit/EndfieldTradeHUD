#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "services/window_placement.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/chart/chart_canvas.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void RenderDeckTickLadderFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w < 9 || h < 4) return;
            for (i32 x = r.Left, idx = 0; x < r.Right; x += 9, idx++)
            {
                const bool major = (idx % 5 == 0);
                const i32 tickH = major ? (h < 9 ? h : 9) : (h < 5 ? h : 5);
                const Color col = major ? Color(255, 250, 0, 145) : Color(164, 172, 168, 92);
                Renderer::FillRect({x, r.Bottom - tickH, x + 1, r.Bottom}, col);
            }
        }

        void RenderDeckPopoutBtnBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 rawHot = Obsidian::Motion::SampleHover(el);
            const f32 hot = rawHot < 0.0f ? 0.0f : (rawHot > 1.0f ? 1.0f : rawHot);
            const Color fill = Color::Lerp(Color(0x111413), Color(0x282E2B), hot);
            const Color border = Color::Lerp(Color(0x363D39), Obsidian::Tokens::Yellow, hot * 0.85f);
            Renderer::FillRect(r, fill);
            Renderer::DrawRect(r, border, 1);
        }

        void RenderDeckDragPreviewBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            Renderer::FillRect(r, Color(24, 26, 25, 246));
            Renderer::DrawRect(r, Obsidian::Tokens::Yellow, 1);
            if (r.Bottom - r.Top > 4)
            {
                Renderer::FillRect({r.Left + 1, r.Top + 1, r.Left + 4, r.Bottom - 1}, Obsidian::Tokens::Yellow);
            }
        }

        void RenderDeckSatCalMark(UI::Element* el)
        {
            Obsidian::DrawCalibration4Band(el->Geometry.BorderRect);
        }

        void RenderDeckSatAppBarBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            Renderer::FillRect(r, Obsidian::Tokens::ObsidianBezel);
            Renderer::FillRect({r.Left, r.Top, r.Right, r.Top + 2}, Obsidian::Tokens::Yellow);
            Renderer::FillRect({r.Left, r.Bottom - 1, r.Right, r.Bottom}, Obsidian::Tokens::NearBlack);
        }

        void RenderDeckSatDockBtnBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool hot = Obsidian::Motion::SampleHover(el) > 0.1f;
            const Color top = hot ? Color(0xFFFF8C) : Obsidian::Tokens::YellowHigh;
            const Color bot = hot ? Obsidian::Tokens::Yellow : Obsidian::Tokens::YellowLow;
            Obsidian::DrawChamferPlate(r, top, bot, Obsidian::Tokens::NearBlack, 4.0f, true);
        }
    } // namespace

    void InitAppWidgetStates(AppState* state)
    {
        if (!state) return;
        state->PriceField = UI::NumberField::MakeState();
        state->TicketTriggerField = UI::NumberField::MakeState();
        state->QtyField = UI::NumberField::MakeState();
        state->TpField = UI::NumberField::MakeState();
        state->SlField = UI::NumberField::MakeState();
        state->ChartPriceField = UI::NumberField::MakeState();
        state->ChartTriggerField = UI::NumberField::MakeState();
        state->ChartQtyField = UI::NumberField::MakeState();
        state->ChartTpField = UI::NumberField::MakeState();
        state->ChartSlField = UI::NumberField::MakeState();
        state->BlotterTpField = UI::NumberField::MakeState();
        state->BlotterSlField = UI::NumberField::MakeState();
        state->BlotterMarginField = UI::NumberField::MakeState();
        state->BlotterAmendPxField = UI::NumberField::MakeState();
        state->BlotterAmendTrigField = UI::NumberField::MakeState();
        state->SimCapitalField = UI::NumberField::MakeState();

        state->WatchSearchInput = UI::TextInput::MakeState(128);
        state->ApiKeyInput = UI::TextInput::MakeState(128);
        state->ApiSecretInput = UI::TextInput::MakeState(128);
        state->ApiPassphraseInput = UI::TextInput::MakeState(128);
        state->CmdPaletteInput = UI::TextInput::MakeState(128);
        state->CatalogListView = UI::ListView::MakeState();
        state->CmdPaletteListView = UI::ListView::MakeState();
        state->Toasts = UI::Toast::MakeState(8);
    }

    void ReleaseAppWidgetStates(AppState* state)
    {
        if (!state) return;
        UI::NumberField::ReleaseState(state->PriceField);
        UI::NumberField::ReleaseState(state->TicketTriggerField);
        UI::NumberField::ReleaseState(state->QtyField);
        UI::NumberField::ReleaseState(state->TpField);
        UI::NumberField::ReleaseState(state->SlField);
        UI::NumberField::ReleaseState(state->ChartPriceField);
        UI::NumberField::ReleaseState(state->ChartTriggerField);
        UI::NumberField::ReleaseState(state->ChartQtyField);
        UI::NumberField::ReleaseState(state->ChartTpField);
        UI::NumberField::ReleaseState(state->ChartSlField);
        UI::NumberField::ReleaseState(state->BlotterTpField);
        UI::NumberField::ReleaseState(state->BlotterSlField);
        UI::NumberField::ReleaseState(state->BlotterMarginField);
        UI::NumberField::ReleaseState(state->BlotterAmendPxField);
        UI::NumberField::ReleaseState(state->BlotterAmendTrigField);
        UI::NumberField::ReleaseState(state->SimCapitalField);
        UI::TextInput::ReleaseState(state->WatchSearchInput);
        UI::TextInput::ReleaseState(state->ApiKeyInput);
        UI::TextInput::ReleaseState(state->ApiSecretInput);
        UI::TextInput::ReleaseState(state->ApiPassphraseInput);
        UI::TextInput::ReleaseState(state->CmdPaletteInput);
        UI::ListView::ReleaseState(state->CatalogListView);
        UI::ListView::ReleaseState(state->CmdPaletteListView);
        UI::Toast::ReleaseState(state->Toasts);
    }

    void PopOutDeckModule(AppState* state, Trade::DeckModuleId mod, bool placeAtCursor)
    {
        if (!state || (u32)mod >= Trade::MaxDeckModules) return;
        Trade::Satellite::PopOutDeckModule(&state->Engine, mod, placeAtCursor);
        Trade::SaveEngineState(&state->Engine);
    }

    void DockDeckModule(AppState* state, Trade::DeckModuleId mod)
    {
        if (!state || (u32)mod >= Trade::MaxDeckModules) return;
        Trade::Satellite::DockDeckModule(&state->Engine, mod);
        Trade::SaveEngineState(&state->Engine);
    }

    void DockAllDetachedWindows(AppState* state)
    {
        if (!state) return;
        Trade::Satellite::DockAllWindows(&state->Engine);
        SyncChartSubIndicatorsFromPrefs(state);
        Trade::SaveEngineState(&state->Engine);
    }

    void ApplyPickedOrderBookPrice(AppState* state, f64 pickedBookPx)
    {
        if (!state || pickedBookPx <= 0.0 || state->Engine.InstrumentCount == 0) return;
        const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
        state->TicketType = Trade::OrderType::Limit;
        state->TicketPrice = Trade::SnapPriceToTick(pickedBookPx, spec.TickSize);
        if (state->TicketQtyInUsdt && state->TicketPrice > 0.0)
        {
            state->TicketQty = Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / state->TicketPrice, spec.LotSize);
        }
        ResetNumberFieldState(state->PriceField);
        if (!state->Engine.Prefs.ShowRightOrderRail && state->Engine.Mode == Trade::TradingMode::Sim)
        {
            state->ChartPostOnly = false;
            Trade::Charts::OpenChartOrderAtPrice(&state->Engine, &state->ChartView, pickedBookPx);
            state->ChartDraftWasActive = state->ChartView.Draft.Active;
            ResetChartOrderFields(state);
        }
    }

    void UpdateDeckHeaderDrag(AppState* state)
    {
        if (!state || !state->DeckDragActive) return;
        if (state->SettingsOpen)
        {
            state->DeckDragActive = false;
            state->DeckDragThresholdMet = false;
            return;
        }

        state->DeckDragCur = UI::GetMousePosition();
        const i32 dx = state->DeckDragCur.X - state->DeckDragStart.X;
        const i32 dy = state->DeckDragCur.Y - state->DeckDragStart.Y;
        if (dx * dx + dy * dy >= 324) state->DeckDragThresholdMet = true;

        if (!UI::IsMouseButtonDown(::Input::PointerButton::Left))
        {
            const bool doFloat = state->DeckDragThresholdMet;
            const auto mod = (Trade::DeckModuleId)state->DeckDragModIdx;
            state->DeckDragActive = false;
            state->DeckDragThresholdMet = false;
            if (doFloat && (u32)mod < Trade::MaxDeckModules)
            {
                PopOutDeckModule(state, mod, true);
            }
        }
    }

    void BuildDetachableDeckBezel(AppState* state, Trade::DeckModuleId mod, const SChar* id, const SChar* codeTitle,
                                  const SChar* counterTag, const SChar* popoutBtnId)
    {
        const bool draggingThis = state && state->DeckDragActive && state->DeckDragModIdx == (u8)mod;
        const bool showPopBtn = state && state->Engine.Prefs.ShowPopoutButtons && popoutBtnId && popoutBtnId[0] != u'\0';
        bool popoutClicked = false;

        UI::Element& bezelEl = UI::BeginContainer(id, UI::ElementOptions{}
                                                          .Width(UI::SizeFill())
                                                          .Height(UI::SizePixels(20))
                                                          .FlexShrink(0)
                                                          .Row()
                                                          .AlignItems(UI::AlignItems::Center)
                                                          .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                          .Padding(UI::Padding(0, showPopBtn ? 2 : 0, 0, 8))
                                                          .Hoverable()
                                                          .Clickable()
                                                          .SetCursor(draggingThis ? UI::Cursor::SizeAll : UI::Cursor::Hand)
                                                          .SuppressInteractionOverlays()
                                                          .BackgroundColor(Obsidian::Tokens::ObsidianBezel)
                                                          .Border(UI::Border(0, 0, 1, 0))
                                                          .BorderColor(Obsidian::Tokens::NearBlack));
        {
            UI::BeginContainer(
                S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(7));
            {
                UI::MakeElement(S("pip"), UI::ElementOptions{}
                                              .FlexShrink(0)
                                              .Width(UI::SizePixels(3))
                                              .Height(UI::SizePixels(8))
                                              .BackgroundColor(Obsidian::Tokens::Yellow));
                UI::Text(S("code"), FrameText(codeTitle ? codeTitle : S("")),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(Obsidian::HasCjk(codeTitle) ? 11 : 10)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .FontFamily(Obsidian::FontForText(codeTitle, true))
                             .FontColor(Color(0xF0F2F0))
                             .TabularNums(true)
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();

            UI::BeginContainer(S("rhs"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                UI::MakeElement(
                    S("ticks"),
                    UI::ElementOptions{}.Width(UI::SizePixels(36)).Height(UI::SizePixels(10)).RenderForeground(RenderDeckTickLadderFg));

                if (counterTag && counterTag[0] != u'\0')
                {
                    UI::BeginContainer(S("cnt"), UI::ElementOptions{}
                                                     .Height(UI::SizeFill())
                                                     .Padding(UI::Padding(0, 6))
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .BackgroundColor(Obsidian::Tokens::ChartWellDark)
                                                     .Border(UI::Border(0, 0, 0, 1))
                                                     .BorderColor(Color(0x2C312F)));
                    {
                        UI::Text(S("t"), FrameText(counterTag),
                                 UI::TextOptions{}
                                     .FontSize(Obsidian::HasCjk(counterTag) ? 11 : 10)
                                     .FontWeight(Renderer::FontWeight::Medium)
                                     .FontFamily(Obsidian::FontForText(counterTag, true))
                                     .FontColor(Obsidian::Tokens::Yellow)
                                     .TabularNums(true)
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();
                }

                if (showPopBtn)
                {
                    UI::Button::Begin(popoutBtnId, UI::Button::Options{}
                                                       .FlexShrink(0)
                                                       .Width(UI::SizePixels(16))
                                                       .Height(UI::SizePixels(16))
                                                       .Padding(UI::Padding(0))
                                                       .Border(UI::Border(0))
                                                       .BackgroundColor(Color(0, 0, 0, 0))
                                                       .JustifyContent(UI::JustifyContent::Center)
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .KeyboardFocusable(false)
                                                       .SuppressInteractionOverlays()
                                                       .RenderBackground(RenderDeckPopoutBtnBg));
                    {
                        UI::Text(S("lbl"), FrameText(S("↗")),
                                 UI::TextOptions{}
                                     .FontSize(10)
                                     .FontWeight(Renderer::FontWeight::Medium)
                                     .FontFamily(Obsidian::DisplayFontFamily())
                                     .FontColor(Obsidian::Tokens::Yellow)
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    if (UI::Button::End().Activated())
                    {
                        popoutClicked = true;
                        PopOutDeckModule(state, mod, false);
                    }
                }
            }
            UI::EndContainer();
        }
        const UI::ElementResult bezelRes = UI::EndContainer();

        if (state && !popoutClicked && bezelRes.MousePressed(::Input::PointerButton::Left))
        {
            const Point32 mp = UI::GetMousePosition();
            const bool hitPopZone = showPopBtn && (bezelEl.Geometry.BorderRect.Right > bezelEl.Geometry.BorderRect.Left) &&
                                    (mp.X >= bezelEl.Geometry.BorderRect.Right - 22);
            if (!hitPopZone)
            {
                UI::ClearKeyboardFocus();
                state->DeckDragActive = true;
                state->DeckDragThresholdMet = false;
                state->DeckDragModIdx = (u8)mod;
                state->DeckDragStart = mp;
                state->DeckDragCur = mp;
            }
        }
    }

    void BuildDeckDragPreviewOverlay(AppState* state)
    {
        if (!state || !state->DeckDragActive || !state->DeckDragThresholdMet || state->SettingsOpen) return;
        const Trade::UiLang lang = state->Engine.Language;
        const u32 modIdx = state->DeckDragModIdx < Trade::MaxDeckModules ? state->DeckDragModIdx : 0u;
        const SChar* modName = I18n::DeckModuleShortName(lang, modIdx);

        SChar badgeTxt[96];
        if (Trade::IsZh(lang))
            SStr_Format(badgeTxt, 96, S("↗ 松开弹出独立浮动窗口 // FLOAT %s"), modName);
        else
            SStr_Format(badgeTxt, 96, S("↗ RELEASE TO FLOAT // %s"), modName);

        const Size32 winSz = UI::GetWindowSize();
        const i32 maxX = (winSz.Width - 250) > 8 ? (winSz.Width - 250) : 8;
        const i32 maxY = (winSz.Height - 32) > 8 ? (winSz.Height - 32) : 8;
        const i32 bx = (state->DeckDragCur.X + 14) < 8 ? 8 : ((state->DeckDragCur.X + 14) > maxX ? maxX : (state->DeckDragCur.X + 14));
        const i32 by = (state->DeckDragCur.Y - 14) < 8 ? 8 : ((state->DeckDragCur.Y - 14) > maxY ? maxY : (state->DeckDragCur.Y - 14));

        UI::BeginFloatingLayer(UI::Layer::Overlay);
        UI::BeginContainer(S("deck_drag_preview"), UI::ElementOptions{}
                                                       .Position(UI::Position::Absolute)
                                                       .Inset(UI::Inset(by, UI::InsetAuto, UI::InsetAuto, bx))
                                                       .Padding(UI::Padding(4, 10, 4, 12))
                                                       .Row()
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .RenderBackground(RenderDeckDragPreviewBg));
        {
            UI::Text(S("lbl"), FrameText(badgeTxt),
                     UI::TextOptions{}
                         .FontSize(Obsidian::HasCjk(badgeTxt) ? 11 : 10)
                         .FontWeight(Renderer::FontWeight::Medium)
                         .FontFamily(Obsidian::FontForText(badgeTxt, true))
                         .FontColor(Obsidian::Tokens::Yellow)
                         .TextWrap(UI::TextWrap::NoWrap));
        }
        UI::EndContainer();
        UI::EndFloatingLayer();
    }

    void ExecutePendingMasterDeckCommands(AppState* state)
    {
        if (!state) return;
        Trade::Satellite::SatelliteDeckCmd cmds[16] = {};
        const u32 count = Trade::Satellite::DrainPendingDeckCommands(cmds, 16);
        if (count == 0u) return;

        const u64 nowSec = NowSeconds();
        bool needSave = false;
        for (u32 i = 0; i < count; i++)
        {
            const Trade::Satellite::SatelliteDeckCmd& c = cmds[i];
            switch (c.Kind)
            {
            case Trade::Satellite::SatelliteCmdKind::SelectInstrument:
                if (c.U32Arg < state->Engine.InstrumentCount) SelectInstrumentByIndex(state, c.U32Arg);
                break;
            case Trade::Satellite::SatelliteCmdKind::ToggleFavorite:
                if (c.U32Arg < state->Engine.InstrumentCount)
                {
                    Trade::ToggleFavoriteInstrument(&state->Engine, c.U32Arg);
                    state->CmdPaletteCacheValid = false;
                    needSave = true;
                }
                break;
            case Trade::Satellite::SatelliteCmdKind::RemoveWatchlist:
                if (c.U32Arg < state->Engine.InstrumentCount)
                {
                    const u32 prevSel = state->Engine.SelectedInstrument;
                    state->CatalogCacheValid = false;
                    state->CmdPaletteCacheValid = false;
                    if (Trade::RemoveInstrumentFromWatchlist(&state->Engine, c.U32Arg))
                    {
                        if (state->Engine.SelectedInstrument != prevSel)
                            SelectInstrumentByIndex(state, state->Engine.SelectedInstrument);
                        else
                            needSave = true;
                    }
                }
                break;
            case Trade::Satellite::SatelliteCmdKind::AddCatalogWatchlist:
                if (c.U32Arg < state->Engine.CatalogCount)
                {
                    const i32 added = Trade::AddCatalogInstrumentToWatchlist(&state->Engine, c.U32Arg, true, true);
                    if (added >= 0)
                    {
                        state->CatalogCacheValid = false;
                        state->CmdPaletteCacheValid = false;
                        SelectInstrumentByIndex(state, (u32)added);
                    }
                }
                break;
            case Trade::Satellite::SatelliteCmdKind::AddSymbolWatchlist:
                if (c.TextArg[0] != u'\0')
                {
                    const i32 added = Trade::AddSymbolByIdToWatchlist(&state->Engine, c.TextArg, true, true);
                    if (added >= 0)
                    {
                        state->CatalogCacheValid = false;
                        state->CmdPaletteCacheValid = false;
                        SelectInstrumentByIndex(state, (u32)added);
                    }
                }
                break;
            case Trade::Satellite::SatelliteCmdKind::PickOrderPrice:
                ApplyPickedOrderBookPrice(state, c.F64Arg1);
                break;
            case Trade::Satellite::SatelliteCmdKind::UpdatePositionTpSl:
            {
                const Trade::TriggerPriceBasis basis = (c.U32Arg == 1u) ? Trade::TriggerPriceBasis::Mark : Trade::TriggerPriceBasis::Last;
                if (Trade::UpdatePositionTpSl(&state->Engine, c.U64Arg, c.F64Arg1, c.F64Arg2, basis)) needSave = true;
                break;
            }
            case Trade::Satellite::SatelliteCmdKind::AdjustPositionMargin:
                if (Trade::AdjustIsolatedPositionMargin(&state->Engine, c.U64Arg, c.F64Arg1)) needSave = true;
                break;
            case Trade::Satellite::SatelliteCmdKind::ClosePositionPartial:
                if (Trade::CloseSimPositionPartial(&state->Engine, c.U64Arg, c.F64Arg1 > 0.0 ? c.F64Arg1 : 0.5, nowSec)) needSave = true;
                break;
            case Trade::Satellite::SatelliteCmdKind::ClosePositionMarket:
                if (Trade::CloseSimPositionMarket(&state->Engine, c.U64Arg, nowSec)) needSave = true;
                break;
            case Trade::Satellite::SatelliteCmdKind::AmendOrder:
            {
                const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);
                for (u32 oi = 0; oi < ledger.OpenOrderCount; oi++)
                {
                    const Trade::PaperOrder& ao = ledger.OpenOrders[oi];
                    if (ao.OrderId == c.U64Arg)
                    {
                        if (Trade::AmendSimOrder(&state->Engine, ao.OrderId, c.F64Arg1, ao.TpPrice, ao.SlPrice, nowSec, c.F64Arg2))
                            needSave = true;
                        break;
                    }
                }
                break;
            }
            case Trade::Satellite::SatelliteCmdKind::CancelOrder:
                if (Trade::CancelSimOrder(&state->Engine, c.U64Arg)) needSave = true;
                break;
            case Trade::Satellite::SatelliteCmdKind::CancelAllOrders:
                state->EditingAmendOrderId = 0;
                if (Trade::CancelAllSimOrders(&state->Engine) > 0u) needSave = true;
                break;
            case Trade::Satellite::SatelliteCmdKind::RequestOkxLiveSync:
                Trade::Bridge::RequestOkxAccountSync(&state->Engine);
                break;
            case Trade::Satellite::SatelliteCmdKind::None:
                break;
            }
        }
        if (needSave) Trade::SaveEngineState(&state->Engine);
    }

    void SyncSatelliteDeckBeginFrame(AppState* state)
    {
        if (!state) return;
        i32 minW = 280, minH = 240;
        Trade::Satellite::GetSatelliteMinSize(&minW, &minH);
        Trade::WindowPlacement::TrackLive(&state->SatellitePlacement, minW, minH);

        const u32 prevCatCount = state->Engine.CatalogCount;
        const u32 prevInstCount = state->Engine.InstrumentCount;
        bool wantDark = true;
        bool lightPaperWell = false;
        bool magSnap = state->SatMagneticSnap;
        bool okxSyncInFlight = false;
        if (!Trade::Satellite::ReadDeckClientEngine(&state->Engine, &wantDark, &lightPaperWell, &magSnap, &okxSyncInFlight,
                                                    &state->SatellitePlacement))
        {
            return;
        }

        state->SatMagneticSnap = magSnap;
        state->SatOkxSyncInFlight = okxSyncInFlight;
        if (!state->SatThemeInitialized || state->SatAppliedThemeDark != wantDark)
        {
            UI::Settings::SetTheme(wantDark ? UI::Theme::Dark : UI::Theme::Light);
            state->SatAppliedThemeDark = wantDark;
            state->SatThemeInitialized = true;
        }
        Obsidian::SetLightChartPaperWell(lightPaperWell);
        const bool isZh = Trade::IsZh(state->Engine.Language);
        state->ChartView.UseChinese = isZh;
        Obsidian::SetTypographyConfig(isZh, state->Engine.Prefs.UseBundledFonts);

        if (state->Engine.CatalogCount != prevCatCount || state->Engine.InstrumentCount != prevInstCount ||
            state->SatObservedSelectedInst != state->Engine.SelectedInstrument)
        {
            state->CatalogCacheValid = false;
            state->SatObservedSelectedInst = state->Engine.SelectedInstrument;
        }
        if (!state->SatToastSeqInitialized)
        {
            state->LastFlushedToastSeq = state->Engine.ToastWriteSeq;
            state->SatToastSeqInitialized = true;
        }
        FlushEngineToast(state);
    }

    void BuildSatelliteDeckWindow(AppState* state)
    {
        if (!state) return;
        const Trade::DeckModuleId mod = Trade::Satellite::GetSatelliteDeckModule();
        const Trade::UiLang lang = state->Engine.Language;
        const u32 instIdx = state->Engine.SelectedInstrument < state->Engine.InstrumentCount ? state->Engine.SelectedInstrument : 0u;
        const bool hasInst = (state->Engine.InstrumentCount > 0u);
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];
        const SChar* modCode = I18n::DeckModuleCode(mod);
        const i32 winW = UI::GetWindowSize().Width;

        SChar titleBuf[96];
        if (mod == Trade::DeckModuleId::Watchlist)
        {
            u32 activeWatch = 0;
            for (u32 i = 0; i < state->Engine.InstrumentCount; i++)
                if (state->Engine.Instruments[i].InWatchlist) activeWatch++;
            SStr_Format(titleBuf, 96, S("%s [%u]"), modCode, activeWatch);
        }
        else if (mod == Trade::DeckModuleId::Blotter)
        {
            if (state->Engine.Mode == Trade::TradingMode::Live)
                SStr_Format(titleBuf, 96, S("%s [RO · %u POS]"), modCode, state->Engine.RealOkx.PositionCount);
            else
            {
                const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);
                SStr_Format(titleBuf, 96, S("%s [POS %02u · ORD %02u]"), modCode, ledger.PositionCount, ledger.OpenOrderCount);
            }
        }
        else
        {
            const SChar* instId = (hasInst && spec.InstId[0] != u'\0') ? spec.InstId : S("SYNCING...");
            SStr_Format(titleBuf, 96, S("%s · %s"), modCode, instId);
        }

        UI::AppBar::Begin(S("sat_app_bar"),
                          UI::AppBar::Options{}.JustifyContent(UI::JustifyContent::SpaceBetween).RenderBackground(RenderDeckSatAppBarBg));
        {
            UI::BeginContainer(S("sat_bar_left"), UI::ElementOptions{}
                                                      .FlexShrink(1)
                                                      .MinWidth(UI::SizePixels(0))
                                                      .Height(UI::SizeFill())
                                                      .Row()
                                                      .AlignItems(UI::AlignItems::Center)
                                                      .Gap(7));
            {
                UI::MakeElement(S("sat_cal"), UI::ElementOptions{}
                                                  .FlexShrink(0)
                                                  .Width(UI::SizePixels(4))
                                                  .Height(UI::SizePixels(14))
                                                  .RenderForeground(RenderDeckSatCalMark));

                UI::Text(S("sat_title"), FrameText(titleBuf),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .TabularNums(true)
                             .FontFamily(Obsidian::MonoFontFamily())
                             .FontColor(Color(0xF0F2F0))
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));

                if (mod == Trade::DeckModuleId::OrderBook && winW >= 360 && hasInst && spec.LastPrice > 0.0)
                {
                    SChar pxBuf[32];
                    Trade::FormatPrice(pxBuf, 32, spec.LastPrice, spec.TickSize);
                    UI::Text(S("sat_px"), FrameText(pxBuf),
                             UI::TextOptions{}
                                 .FlexShrink(0)
                                 .FontSize(11)
                                 .FontWeight(Renderer::FontWeight::Medium)
                                 .TabularNums(true)
                                 .FontFamily(Obsidian::MonoFontFamily())
                                 .FontColor(spec.Change24hPct >= 0.0 ? Obsidian::Tokens::Green : Obsidian::Tokens::RedTextDark)
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
            }
            UI::EndContainer();

            UI::BeginContainer(S("sat_bar_right"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                if (BuildBezelPill(S("btn_sat_snap"), I18n::MagneticSnapBtn(lang), state->SatMagneticSnap, true, 21, 7, 10))
                {
                    const bool nextSnap = !state->SatMagneticSnap;
                    state->SatMagneticSnap = nextSnap;
                    Trade::Satellite::SetClientMagneticSnap(nextSnap);
                }

                UI::Button::Begin(S("btn_sat_dock"), UI::Button::Options{}
                                                         .FlexShrink(0)
                                                         .Height(UI::SizePixels(21))
                                                         .Padding(UI::Padding(0, 8))
                                                         .Border(UI::Border(0))
                                                         .BackgroundColor(Color(0, 0, 0, 0))
                                                         .JustifyContent(UI::JustifyContent::Center)
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .KeyboardFocusable(false)
                                                         .SuppressInteractionOverlays()
                                                         .RenderBackground(RenderDeckSatDockBtnBg));
                {
                    const SChar* dockLbl = I18n::DockIndicatorBtn(lang);
                    UI::Text(S("lbl"), FrameText(dockLbl),
                             UI::TextOptions{}
                                 .FontSize(Obsidian::HasCjk(dockLbl) ? 11 : 10)
                                 .FontWeight(Renderer::FontWeight::Medium)
                                 .FontFamily(Obsidian::FontForText(dockLbl, false))
                                 .FontColor(Obsidian::Tokens::NearBlack)
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                if (UI::Button::End().Activated())
                {
                    state->SatRedockRequested = true;
                    Trade::Satellite::RequestClientRedock();
                }
            }
            UI::EndContainer();

            UI::AppBar::PlatformControls();
        }
        UI::AppBar::End();

        UI::BeginContainer(S("sat_root"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .Height(UI::SizeFill())
                                              .Column()
                                              .Gap(0)
                                              .Padding(UI::Padding((u16)UI::AppBar::Height(), 0, 0, 0))
                                              .BackgroundColor(Obsidian::PanelBg())
                                              .Overflow(UI::Overflow::Hidden));
        {
            if (mod == Trade::DeckModuleId::Watchlist)
            {
                BuildLeftWatchlistRail(state, true, true, true);
            }
            else if (mod == Trade::DeckModuleId::Blotter)
            {
                BuildBlotterPanel(state, true, true);
            }
            else
            {
                const f64 pickedPx = Trade::Charts::BuildOrderBookPanel(S("orderbook_panel"), &state->Engine, state->ChartView.UseChinese);
                if (pickedPx > 0.0)
                {
                    Trade::Satellite::SatelliteDeckCmd cmd = {};
                    cmd.Kind = Trade::Satellite::SatelliteCmdKind::PickOrderPrice;
                    cmd.F64Arg1 = pickedPx;
                    Trade::Satellite::PushClientDeckCommand(cmd);
                }
                if (hasInst)
                {
                    BuildOrderBookTelemetryCard(state, instIdx, spec);
                }
            }
        }
        UI::EndContainer();

        FlushEngineToast(state);
        BuildToastHost(state);
    }
} // namespace Trade::Panels
