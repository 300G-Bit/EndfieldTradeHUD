#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "services/window_placement.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void RenderCal4BandMark(UI::Element* el)
        {
            Obsidian::DrawCalibration4Band(el->Geometry.BorderRect);
        }

        void RenderAppBarAccentEdge(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            Renderer::FillRect(r, Obsidian::AppBarBg());
            Renderer::FillRect({r.Left, r.Bottom - 1, r.Right, r.Bottom}, Obsidian::CadLineColor());
        }

        void RenderSatelliteAppBarBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            Renderer::FillRect(r, Obsidian::Tokens::ObsidianBezel);
            Renderer::FillRect({r.Left, r.Top, r.Right, r.Top + 2}, Obsidian::Tokens::Yellow);
            Renderer::FillRect({r.Left, r.Bottom - 1, r.Right, r.Bottom}, Obsidian::Tokens::NearBlack);
        }

        void RenderSatelliteDockBtnBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool hot = el->State.SampleHotT() > 0.1f;
            const Color top = hot ? Color(0xFFFF8C) : Obsidian::Tokens::YellowHigh;
            const Color bot = hot ? Obsidian::Tokens::Yellow : Obsidian::Tokens::YellowLow;
            Obsidian::DrawChamferPlate(r, top, bot, Obsidian::Tokens::NearBlack, 4.0f, true);
        }

        void RenderBezelPillIdleBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 rawHot = el->State.SampleHotT();
            const f32 hot = rawHot < 0.0f ? 0.0f : (rawHot > 1.0f ? 1.0f : rawHot);
            const f32 rawAct = el->State.SampleActiveT();
            const f32 act = rawAct < 0.0f ? 0.0f : (rawAct > 1.0f ? 1.0f : rawAct);
            Color fill = Color::Lerp(Color(255, 255, 255, 10), Color(0x262B29), hot);
            if (act > 0.01f) fill = Color::Lerp(fill, Color(0x121514), act);
            const Color border = Color::Lerp(Color(165, 172, 168, 52), Color(0x565E5A), hot);
            Obsidian::DrawChamferPlate(r, fill, fill, border, 3.5f, false);
        }

        void RenderBezelPillActiveModeBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 rawHot = el->State.SampleHotT();
            const f32 hot = rawHot < 0.0f ? 0.0f : (rawHot > 1.0f ? 1.0f : rawHot);
            const Color top = Color::Lerp(Obsidian::Tokens::PlateHigh, Color(0xEFF0EC), hot * 0.45f);
            const Color bot = Color::Lerp(Obsidian::Tokens::PlateLow, Obsidian::Tokens::PlateMid, hot * 0.45f);
            Obsidian::DrawChamferPlate(r, top, bot, Obsidian::Tokens::PlateBorder, 3.5f, true);
            if (r.Right - r.Left > 6 && r.Bottom - r.Top > 5)
            {
                Renderer::FillRect({r.Left + 1, r.Bottom - 2, r.Right - 1, r.Bottom}, Obsidian::Tokens::Yellow);
            }
        }

        void RenderBezelPillActiveOverlayBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 rawHot = el->State.SampleHotT();
            const f32 hot = rawHot < 0.0f ? 0.0f : (rawHot > 1.0f ? 1.0f : rawHot);
            const Color top = Color::Lerp(Color(0x1D282A), Color(0x253436), hot);
            const Color bot = Color::Lerp(Color(0x141D1E), Color(0x1B2628), hot);
            Obsidian::DrawChamferPlate(r, top, bot, Obsidian::Tokens::Cyan.WithOpacity(0.72f), 3.5f, false);
            if (r.Right - r.Left > 6 && r.Bottom - r.Top > 5)
            {
                Renderer::FillRect({r.Left + 1, r.Bottom - 2, r.Right - 1, r.Bottom}, Obsidian::Tokens::Cyan);
            }
        }
    } // namespace

    bool BuildBezelPill(const SChar* id, const SChar* label, bool active, bool overlayAccent, u16 heightPx, u16 padX, u8 fontSize)
    {
        UI::ElementRenderFn bgFn = RenderBezelPillIdleBg;
        Color textCol = Color(0xC4C9C6);
        if (active)
        {
            bgFn = overlayAccent ? RenderBezelPillActiveOverlayBg : RenderBezelPillActiveModeBg;
            textCol = overlayAccent ? Obsidian::Tokens::Cyan : Obsidian::Tokens::PlateInk;
        }

        UI::Button::Begin(id, UI::Button::Options{}
                                  .FlexShrink(0)
                                  .Height(UI::SizePixels(heightPx))
                                  .Padding(UI::Padding(0, padX))
                                  .Border(UI::Border(0))
                                  .BackgroundColor(Color(0, 0, 0, 0))
                                  .JustifyContent(UI::JustifyContent::Center)
                                  .AlignItems(UI::AlignItems::Center)
                                  .KeyboardFocusable(false)
                                  .SuppressInteractionOverlays()
                                  .RenderBackground(bgFn));
        {
            UI::TextOptions txtOpts{};
            txtOpts.FontSize(fontSize).FontFamily(Obsidian::FontForText(label, false)).FontColor(textCol).TextWrap(UI::TextWrap::NoWrap);
            if (active) txtOpts.Bold();
            UI::Text(S("lbl"), FrameText(label), txtOpts);
        }
        const UI::ElementResult res = UI::Button::End();
        if (res.MousePressed(::Input::PointerButton::Left) || res.Activated())
        {
            UI::ClearKeyboardFocus();
        }
        return res.Activated();
    }

    const SChar* SubIndicatorBtnId(u32 idx) noexcept
    {
        static constexpr const SChar* kIds[Trade::MaxSubIndicators] = {
            S("btn_sub_vol"), S("btn_sub_macd"), S("btn_sub_rsi"), S("btn_sub_kdj"), S("btn_sub_atr"),
            S("btn_sub_obv"), S("btn_sub_cci"),  S("btn_sub_wr"),  S("btn_sub_cvd"), S("btn_sub_roc"),
        };
        return idx < Trade::MaxSubIndicators ? kIds[idx] : S("btn_sub_vol");
    }

    const SChar* SettingsSubIndicatorBtnId(u32 idx) noexcept
    {
        static constexpr const SChar* kIds[Trade::MaxSubIndicators] = {
            S("set_sub_vol"), S("set_sub_macd"), S("set_sub_rsi"), S("set_sub_kdj"), S("set_sub_atr"),
            S("set_sub_obv"), S("set_sub_cci"),  S("set_sub_wr"),  S("set_sub_cvd"), S("set_sub_roc"),
        };
        return idx < Trade::MaxSubIndicators ? kIds[idx] : S("set_sub_vol");
    }

    void SyncChartSubIndicatorsFromPrefs(AppState* state)
    {
        if (!state) return;
        state->Engine.Prefs.SyncLegacySubBoolsFromMask();
        state->ChartView.SubActiveMask = state->Engine.Prefs.SubIndicatorActiveMask;
        state->ChartView.DetachedSubMask = state->Engine.Prefs.DetachedIndicatorMask;
        state->ChartView.SyncSubBoolsFromMask();
        for (u32 i = 0; i < Trade::MaxSubIndicators; i++)
        {
            const f32 w = state->Engine.Prefs.SubPaneWeights[i];
            state->ChartView.SubPaneWeights[i] = (std::isfinite(w) && w >= 0.35f && w <= 3.0f) ? w : 1.0f;
            state->LastSavedSubWeights[i] = state->ChartView.SubPaneWeights[i];
        }
        state->LastSavedSubActiveMask = state->Engine.Prefs.SubIndicatorActiveMask;
        state->LastSavedDetachedMask = state->Engine.Prefs.DetachedIndicatorMask;
    }

    void ToggleSubIndicatorPill(AppState* state, u8 indIdx)
    {
        if (!state || indIdx >= Trade::MaxSubIndicators) return;
        if (state->Engine.Prefs.IsSubDetached(indIdx))
        {
            Trade::Satellite::DockIndicator(&state->Engine, indIdx);
        }
        else if (state->Engine.Prefs.IsSubActive(indIdx))
        {
            Trade::Satellite::DockIndicator(&state->Engine, indIdx);
            state->Engine.Prefs.SetSubActive(indIdx, false);
        }
        else
        {
            state->Engine.Prefs.SetSubActive(indIdx, true);
        }
        SyncChartSubIndicatorsFromPrefs(state);
        Trade::SaveEngineState(&state->Engine);
    }

    void DockAllSubIndicators(AppState* state)
    {
        DockAllDetachedWindows(state);
    }

    namespace
    {
        bool ComputeMasterHoverBar(const Trade::EngineState& eng, const Trade::Charts::ViewState& vs, u32* outBarIdx)
        {
            if (outBarIdx) *outBarIdx = 0u;
            if (!vs.ShowCrosshair || vs.CrosshairAlpha <= 0.5f || vs.AnimCrossY < 0.0f || vs.LastKnownPlotWidth <= 40) return false;
            const u32 inst = eng.SelectedInstrument < eng.InstrumentCount ? eng.SelectedInstrument : 0u;
            const u32 total = inst < eng.InstrumentCount ? eng.CandleCounts[inst] : 0u;
            if (total < 2u) return false;

            const f32 visF = vs.VisibleBarsF > 2.0f ? vs.VisibleBarsF : 64.0f;
            const f32 maxPan = (f32)total > visF ? ((f32)total - visF) : 0.0f;
            const f32 panF = vs.PanBarsF < 0.0f ? 0.0f : (vs.PanBarsF > maxPan ? maxPan : vs.PanBarsF);
            const f32 startF = ((f32)total - panF) - visF > 0.0f ? (((f32)total - panF) - visF) : 0.0f;
            const f32 originX = (f32)vs.LastKnownPlotLeft + 6.0f;
            const f32 innerW = (f32)vs.LastKnownPlotWidth - 14.0f > 16.0f ? ((f32)vs.LastKnownPlotWidth - 14.0f) : 16.0f;
            const f32 stepX = innerW / (visF > 1.0f ? visF : 1.0f);
            const i32 rawIdx = (i32)roundf(((vs.AnimCrossX - originX) / stepX) + startF - 0.5f);
            if (outBarIdx) *outBarIdx = (u32)(rawIdx < 0 ? 0 : (rawIdx >= (i32)total ? (i32)total - 1 : rawIdx));
            return true;
        }
    } // namespace

    void SyncSatelliteBeginFrame(SatelliteWindowState* sat)
    {
        if (!sat) return;
        Trade::WindowPlacement::TrackLive(&sat->Placement, 360, 160);
        if (!Trade::Satellite::ReadClientSnapshot(&sat->Snapshot, &sat->Placement)) return;

        const bool wantDark = sat->Snapshot.DarkTheme;
        if (!sat->ThemeInitialized || sat->AppliedThemeDark != wantDark)
        {
            UI::Settings::SetTheme(wantDark ? UI::Theme::Dark : UI::Theme::Light);
            sat->AppliedThemeDark = wantDark;
            sat->ThemeInitialized = true;
        }
        Obsidian::SetLightChartPaperWell(sat->Snapshot.LightPaperWell);
        const bool isZh = Trade::IsZh(sat->Snapshot.Language);
        sat->ChartView.UseChinese = isZh;
        Obsidian::SetLanguageTypography(isZh);

        const bool masterVisChanged = !sat->ViewportInitialized ||
                                      fabsf(sat->Snapshot.VisibleBarsF - sat->LastObservedMasterVisF) > 1e-3f ||
                                      fabsf(sat->Snapshot.PanBarsF - sat->LastObservedMasterPanF) > 1e-3f;
        if (masterVisChanged)
        {
            sat->LastObservedMasterVisF = sat->Snapshot.VisibleBarsF;
            sat->LastObservedMasterPanF = sat->Snapshot.PanBarsF;
            sat->ViewportInitialized = true;
            if (!sat->ChartView.WasDragging)
            {
                sat->ChartView.VisibleBarsF = sat->Snapshot.VisibleBarsF;
                sat->ChartView.TargetVisibleBarsF = sat->Snapshot.VisibleBarsF;
                sat->ChartView.PanBarsF = sat->Snapshot.PanBarsF;
                sat->ChartView.TargetPanBarsF = sat->Snapshot.PanBarsF;
            }
        }
        sat->ChartView.RemoteHoverInspectIdx = sat->Snapshot.HoverInspectIdx;
        sat->ChartView.RemoteHoverActive = sat->Snapshot.HoverActive;
    }

    void SyncMasterSatellitesBeginFrame(AppState* state)
    {
        if (!state) return;
        if (state->ChartView.PendingDetachRequest)
        {
            const u8 detIdx = state->ChartView.PendingDetachIndIdx;
            const bool atCursor = state->ChartView.PendingDetachAtCursor;
            state->ChartView.PendingDetachRequest = false;
            state->ChartView.PendingDetachAtCursor = false;
            Trade::Satellite::PopOutIndicator(&state->Engine, detIdx, atCursor);
            SyncChartSubIndicatorsFromPrefs(state);
            Trade::SaveEngineState(&state->Engine);
        }

        const bool mouseLeftDown = UI::IsMouseButtonDown(::Input::PointerButton::Left);
        bool weightsChangedOnRelease = false;
        if (state->SubSplitterWasDown && !mouseLeftDown)
        {
            for (u32 i = 0; i < Trade::MaxSubIndicators; i++)
            {
                if (fabsf(state->Engine.Prefs.SubPaneWeights[i] - state->LastSavedSubWeights[i]) > 1e-3f) weightsChangedOnRelease = true;
            }
        }
        state->SubSplitterWasDown = mouseLeftDown;
        if (state->Engine.Prefs.SubIndicatorActiveMask != state->LastSavedSubActiveMask || weightsChangedOnRelease)
        {
            SyncChartSubIndicatorsFromPrefs(state);
            Trade::SaveEngineState(&state->Engine);
        }

        u32 masterHoverIdx = 0u;
        const bool masterHoverActive = ComputeMasterHoverBar(state->Engine, state->ChartView, &masterHoverIdx);
        const u32 preActiveMask = state->Engine.Prefs.SubIndicatorActiveMask;
        const u32 preDetachedMask = state->Engine.Prefs.DetachedIndicatorMask;
        Trade::Satellite::SyncMasterFrame(
            &state->Engine, Obsidian::IsDark(), &state->ChartView.VisibleBarsF, &state->ChartView.TargetVisibleBarsF,
            &state->ChartView.PanBarsF, &state->ChartView.TargetPanBarsF, masterHoverIdx, masterHoverActive,
            &state->ChartView.RemoteHoverInspectIdx, &state->ChartView.RemoteHoverActive, Trade::Bridge::IsOkxSyncInFlight());
        if (state->Engine.Prefs.SubIndicatorActiveMask != preActiveMask || state->Engine.Prefs.DetachedIndicatorMask != preDetachedMask)
        {
            SyncChartSubIndicatorsFromPrefs(state);
        }
        ExecutePendingMasterDeckCommands(state);
    }

    void SyncMasterSatellitesEndFrame(AppState* state)
    {
        if (!state) return;
        u32 masterHoverIdx = 0u;
        const bool masterHoverActive = ComputeMasterHoverBar(state->Engine, state->ChartView, &masterHoverIdx);
        const u32 preActiveMask = state->Engine.Prefs.SubIndicatorActiveMask;
        const u32 preDetachedMask = state->Engine.Prefs.DetachedIndicatorMask;
        Trade::Satellite::SyncMasterFrame(
            &state->Engine, Obsidian::IsDark(), &state->ChartView.VisibleBarsF, &state->ChartView.TargetVisibleBarsF,
            &state->ChartView.PanBarsF, &state->ChartView.TargetPanBarsF, masterHoverIdx, masterHoverActive,
            &state->ChartView.RemoteHoverInspectIdx, &state->ChartView.RemoteHoverActive, Trade::Bridge::IsOkxSyncInFlight());
        if (state->Engine.Prefs.SubIndicatorActiveMask != preActiveMask || state->Engine.Prefs.DetachedIndicatorMask != preDetachedMask)
        {
            SyncChartSubIndicatorsFromPrefs(state);
        }
    }

    // =========================================================================
    // 1. Industrial Top AppBar (Master Terminal)
    // =========================================================================
    void BuildTopAppBar(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isSim = (state->Engine.Mode == Trade::TradingMode::Sim);

        UI::AppBar::Begin(S("app_bar"),
                          UI::AppBar::Options{}.JustifyContent(UI::JustifyContent::SpaceBetween).RenderBackground(RenderAppBarAccentEdge));
        {
            // Left cluster: 4-band calibration strip + Brand identity + SIM/LIVE mode switcher
            UI::BeginContainer(S("bar_left"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(9));
            {
                UI::BeginContainer(S("brand_cluster"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(7));
                {
                    UI::MakeElement(
                        S("cal_4band"),
                        UI::ElementOptions{}.Width(UI::SizePixels(4)).Height(UI::SizePixels(16)).RenderForeground(RenderCal4BandMark));

                    const SChar* brandTxt = I18n::BrandTitle(lang);
                    UI::Text(S("brand"), FrameText(brandTxt),
                             UI::TextOptions{}
                                 .FontSize(13)
                                 .Bold()
                                 .FontFamily(Obsidian::FontForText(brandTxt, false))
                                 .FontColor(Obsidian::TitleText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                UI::MakeElement(S("bar_sep"), UI::ElementOptions{}
                                                  .FlexShrink(0)
                                                  .Width(UI::SizePixels(1))
                                                  .Height(UI::SizePixels(14))
                                                  .BackgroundColor(Obsidian::CadLineColor()));

                UI::BeginContainer(S("mode_switch"), UI::ElementOptions{}
                                                         .FlexShrink(0)
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .Gap(3)
                                                         .Padding(UI::Padding(2))
                                                         .BackgroundColor(Obsidian::SunkenBg())
                                                         .Border(UI::Border(1))
                                                         .BorderColor(Obsidian::SubtleRingColor()));
                {
                    if (BuildToolbarPill(S("btn_mode_sim"), I18n::ModeSimBtn(lang), isSim && !state->SettingsOpen, false, 22, 11, 11))
                    {
                        if (state->SettingsOpen) ClearApiCredentialInputs(state);
                        state->SettingsOpen = false;
                        DismissConfirmBand(state);
                        if (!isSim)
                        {
                            state->Engine.Mode = Trade::TradingMode::Sim;
                            state->BlotterTab = 0;
                            Trade::SaveEngineState(&state->Engine);
                        }
                    }
                    if (BuildToolbarPill(S("btn_mode_live"), I18n::ModeLiveBtn(lang), !isSim && !state->SettingsOpen, true, 22, 11, 11))
                    {
                        if (state->SettingsOpen) ClearApiCredentialInputs(state);
                        state->SettingsOpen = false;
                        DismissConfirmBand(state);
                        if (isSim)
                        {
                            state->Engine.Mode = Trade::TradingMode::Live;
                            state->BlotterTab = 0;
                            state->ChartPostOnly = false;
                            state->ChartDraftWasActive = false;
                            state->ChartCardHasPos = false;
                            state->ChartCardDragging = false;
                            ResetChartOrderFields(state);
                            Trade::Charts::DismissChartOrder(&state->ChartView);
                            Trade::SaveEngineState(&state->Engine);
                        }
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // Right cluster: Collapsible Side Order Rail toggle + Command Palette (Ctrl+K) + Settings
            UI::BeginContainer(S("bar_right"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(6));
            {
                if (BuildToolbarPill(S("btn_toggle_right_rail"), I18n::OrderRailBtn(lang),
                                     state->Engine.Prefs.ShowRightOrderRail && !state->SettingsOpen, false, 23, 9, 10))
                {
                    if (state->SettingsOpen)
                    {
                        ClearApiCredentialInputs(state);
                        state->SettingsOpen = false;
                    }
                    state->Engine.Prefs.ShowRightOrderRail = !state->Engine.Prefs.ShowRightOrderRail;
                    Trade::SaveEngineState(&state->Engine);
                }

                const SChar* cmdLbl = Trade::Tr(lang, S("搜索 · Ctrl+K"), S("SEARCH · Ctrl+K"));
                if (UI::Button::Build(S("btn_open_cmd_palette"), FrameText(cmdLbl),
                                      UI::Button::Options{}.Small().Outline().KeyboardFocusable(false).Leading(
                                          UI::Button::Affix{}.Icon(Icons::Id::Search)))
                        .Activated())
                {
                    if (state->CmdPaletteOpen)
                        CloseCommandPalette(state);
                    else
                        OpenCommandPalette(state);
                }

                const SChar* setLbl = state->SettingsOpen ? I18n::SettingsBackBtn(lang) : I18n::SettingsBtn(lang);
                const Icons::Id setIcon = state->SettingsOpen ? Icons::Id::Back : Icons::Id::Settings;
                UI::Button::Options setBtnOpts =
                    UI::Button::Options{}.Small().KeyboardFocusable(false).Leading(UI::Button::Affix{}.Icon(setIcon));
                if (state->SettingsOpen)
                    setBtnOpts.Secondary();
                else
                    setBtnOpts.Outline();
                if (UI::Button::Build(S("btn_open_settings"), FrameText(setLbl), setBtnOpts).Activated())
                {
                    state->SettingsOpen = !state->SettingsOpen;
                    DismissConfirmBand(state);
                    if (state->SettingsOpen)
                    {
                        state->SimCapitalDraft = state->Engine.Prefs.SimInitialUsdt;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                    else
                    {
                        ClearApiCredentialInputs(state);
                    }
                    UI::ClearKeyboardFocus();
                }
            }
            UI::EndContainer();

            UI::AppBar::PlatformControls();
        }
        UI::AppBar::End();
    }

    // =========================================================================
    // 2. Detached Native OS Indicator Satellite Window (AppBar + Full-Bleed Canvas)
    // =========================================================================
    void BuildSatelliteIndicatorWindow(SatelliteWindowState* sat)
    {
        if (!sat) return;
        const Trade::UiLang lang = sat->Snapshot.Language;
        const u8 indIdx = sat->Snapshot.IndicatorIdx < Trade::MaxSubIndicators ? sat->Snapshot.IndicatorIdx : 0u;
        const Trade::InstrumentSpec& spec = sat->Snapshot.Spec;
        const SChar* indCode = I18n::SubIndicatorCode((u32)indIdx);
        const SChar* instId = spec.InstId[0] != u'\0' ? spec.InstId : S("SYNCING...");
        const SChar* tfName = Trade::BarIntervalName(sat->Snapshot.SelectedBarIndex < 6u ? sat->Snapshot.SelectedBarIndex : 2u);
        const i32 winW = UI::GetWindowSize().Width;

        UI::AppBar::Begin(S("sat_app_bar"),
                          UI::AppBar::Options{}.JustifyContent(UI::JustifyContent::SpaceBetween).RenderBackground(RenderSatelliteAppBarBg));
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
                                                  .RenderForeground(RenderCal4BandMark));

                SChar titleBuf[96];
                SStr_Format(titleBuf, 96, S("SUB // %s · %s [%s]"), indCode, instId, tfName);
                UI::Text(S("sat_title"), FrameText(titleBuf),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .Bold()
                             .TabularNums(true)
                             .FontFamily(Obsidian::MonoFontFamily())
                             .FontColor(Color(0xF0F2F0))
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));

                if (winW >= 460 && spec.LastPrice > 0.0)
                {
                    SChar pxBuf[32];
                    Trade::FormatPrice(pxBuf, 32, spec.LastPrice, spec.TickSize);
                    UI::Text(S("sat_px"), FrameText(pxBuf),
                             UI::TextOptions{}
                                 .FlexShrink(0)
                                 .FontSize(11)
                                 .Bold()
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
                if (BuildBezelPill(S("btn_sat_snap"), I18n::MagneticSnapBtn(lang), sat->Snapshot.MagneticSnap, true, 21, 7, 10))
                {
                    const bool nextSnap = !sat->Snapshot.MagneticSnap;
                    sat->Snapshot.MagneticSnap = nextSnap;
                    Trade::Satellite::SetClientMagneticSnap(nextSnap);
                }

                if (BuildBezelPill(S("btn_sat_zoom_reset"), I18n::ZoomResetBtn(lang), false, true, 21, 7, 10))
                {
                    Trade::Charts::ResetChartViewport(&sat->ChartView);
                    Trade::Satellite::PushClientViewport(sat->ChartView.TargetVisibleBarsF, sat->ChartView.TargetPanBarsF);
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
                                                         .RenderBackground(RenderSatelliteDockBtnBg));
                {
                    const SChar* dockLbl = I18n::DockIndicatorBtn(lang);
                    UI::Text(S("lbl"), FrameText(dockLbl),
                             UI::TextOptions{}
                                 .FontSize(10)
                                 .Bold()
                                 .FontFamily(Obsidian::FontForText(dockLbl, false))
                                 .FontColor(Obsidian::Tokens::NearBlack)
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                if (UI::Button::End().Activated())
                {
                    sat->RedockRequested = true;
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
                                              .Padding(UI::Padding((u16)UI::AppBar::Height(), 0, 0, 0))
                                              .BackgroundColor(Obsidian::ChartBg())
                                              .Overflow(UI::Overflow::Hidden));
        {
            const f32 preVis = sat->ChartView.TargetVisibleBarsF;
            const f32 prePan = sat->ChartView.TargetPanBarsF;
            u32 localHoverIdx = 0;
            bool localHoverActive = false;

            Trade::Charts::BuildDetachedIndicatorCanvas(S("sat_ind_canvas"), indIdx, spec, sat->Snapshot.Candles, sat->Snapshot.CandleCount,
                                                        sat->Snapshot.SelectedBarIndex, sat->Snapshot.CandleResetRev, &sat->ChartView,
                                                        &localHoverIdx, &localHoverActive);

            if (fabsf(sat->ChartView.TargetVisibleBarsF - preVis) > 1e-3f || fabsf(sat->ChartView.TargetPanBarsF - prePan) > 1e-3f)
            {
                Trade::Satellite::PushClientViewport(sat->ChartView.TargetVisibleBarsF, sat->ChartView.TargetPanBarsF);
            }
            Trade::Satellite::PushClientHover(localHoverIdx, localHoverActive);
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
