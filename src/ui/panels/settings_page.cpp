#include "ui/panels/settings_internal.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        f32 Clamp01(f32 v)
        {
            return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        }

        void RenderNavIdleBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool dark = Obsidian::IsDark();
            const f32 hot = Clamp01(el->State.SampleHotT());
            const f32 act = Clamp01(el->State.SampleActiveT());
            if (hot <= 0.01f && act <= 0.01f) return;

            const Color baseTone = dark ? Obsidian::Tokens::DarkTitle : Obsidian::Tokens::NearBlack;
            const Color hoverFill = baseTone.WithOpacity(dark ? 0.05f : 0.045f);
            const Color pressFill = baseTone.WithOpacity(dark ? 0.08f : 0.07f);
            Color fill = baseTone.WithOpacity((f32)hoverFill.A / 255.0f * hot);
            if (act > 0.01f) fill = Color::Lerp(fill, pressFill, act);
            Renderer::FillRect(r, fill);
        }

        void RenderNavActiveBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool dark = Obsidian::IsDark();
            const f32 hot = Clamp01(el->State.SampleHotT());

            const Color bg = Color::Lerp(Obsidian::PanelBg(), Obsidian::ElevatedBg(), dark ? (0.45f + hot * 0.45f) : (0.55f + hot * 0.45f));
            Renderer::FillRect(r, bg);
            Renderer::DrawRect(r, Obsidian::StrongRingColor(), 1);

            // Argus-inspired clean left spine rendered in Obsidian Signal Yellow / Amber border
            if (r.Bottom - r.Top > 10)
            {
                Renderer::FillRect({r.Left, r.Top + 5, r.Left + 3, r.Bottom - 5}, Obsidian::AccentBorder());
            }
        }

        bool BuildSettingsNavItem(const SChar* id, Icons::Id icon, const SChar* label, bool active)
        {
            UI::Button::Begin(id, UI::Button::Options{}
                                      .Width(UI::SizeFill())
                                      .Height(UI::SizePixels(38))
                                      .Padding(UI::Padding(0, 14, 0, 14))
                                      .Border(UI::Border(0))
                                      .BackgroundColor(Color(0, 0, 0, 0))
                                      .Row()
                                      .Gap(10)
                                      .JustifyContent(UI::JustifyContent::Start)
                                      .AlignItems(UI::AlignItems::Center)
                                      .KeyboardFocusable(false)
                                      .SuppressInteractionOverlays()
                                      .RenderBackground(active ? RenderNavActiveBg : RenderNavIdleBg));
            {
                UI::Icon(S("ico"), icon, UI::IconOptions{}.FontSize(14).FontColor(active ? Obsidian::AccentText() : Obsidian::SteelText()));

                UI::TextOptions opts{};
                opts.FlexShrink(1)
                    .MinWidth(UI::SizePixels(0))
                    .FontSize(12)
                    .FontFamily(Obsidian::FontForText(label, false))
                    .FontColor(active ? Obsidian::TitleText() : Obsidian::SecondaryText())
                    .TextWrap(UI::TextWrap::NoWrap)
                    .TextOverflow(Renderer::TextOverflow::Ellipsis);
                if (active) opts.Bold();
                UI::Text(S("lbl"), FrameText(label), opts);
            }
            return UI::Button::End().Activated();
        }

        void BuildCardIconBadge(Icons::Id icon, bool accent = false)
        {
            UI::BeginContainer(S("ico_box"), UI::ElementOptions{}
                                                 .FlexShrink(0)
                                                 .Width(UI::SizePixels(24))
                                                 .Height(UI::SizePixels(24))
                                                 .JustifyContent(UI::JustifyContent::Center)
                                                 .AlignItems(UI::AlignItems::Center));
            {
                UI::Icon(S("ico"), icon, UI::IconOptions{}.FontSize(16).FontColor(accent ? Obsidian::AccentText() : Obsidian::SteelText()));
            }
            UI::EndContainer();
        }

        Color ToggleActiveColor()
        {
            return Obsidian::IsDark() ? Obsidian::Tokens::Yellow : Obsidian::Tokens::NearBlack;
        }

        void BuildGeneralSettingsPane(AppState* state, Trade::UiLang lang)
        {
            SettingsDetail::BuildSettingSectionHeader(
                S("hdr_gen"), I18n::SettingsTabGeneral(lang),
                Trade::Tr(lang, S("自定义界面语言、工业深浅主题与默认下单工作区"),
                          S("Customize display language, Ink/Paper visual theme, and default order workspace")));

            // 1. Language Card
            SettingsDetail::BeginSettingRowCard(S("card_lang"), Icons::Id::Globe, I18n::SettingsLangLabel(lang),
                                                I18n::SettingsLangDesc(lang));
            {
                const bool zh = Trade::IsZh(lang);
                if (BuildToolbarPill(S("btn_set_lang_zh"), I18n::SettingsLangZh(lang), zh, false, 28, 12, 11))
                {
                    if (!zh)
                    {
                        Trade::SetLanguage(&state->Engine, Trade::UiLang::ZhCN);
                        state->ChartView.UseChinese = true;
                        Obsidian::SetLanguageTypography(true);
                    }
                }
                if (BuildToolbarPill(S("btn_set_lang_en"), I18n::SettingsLangEn(lang), !zh, false, 28, 12, 11))
                {
                    if (zh)
                    {
                        Trade::SetLanguage(&state->Engine, Trade::UiLang::EnUS);
                        state->ChartView.UseChinese = false;
                        Obsidian::SetLanguageTypography(false);
                    }
                }
            }
            SettingsDetail::EndSettingRowCard();

            // 2. Theme Mode Card
            SettingsDetail::BeginSettingRowCard(S("card_theme"), Icons::Id::Brightness, I18n::SettingsThemeLabel(lang),
                                                I18n::SettingsThemeDesc(lang));
            {
                const bool dark = Obsidian::IsDark();
                if (BuildToolbarPill(S("btn_set_theme_dark"), I18n::SettingsThemeDark(lang), dark, false, 28, 12, 11))
                {
                    UI::Settings::SetTheme(UI::Theme::Dark);
                }
                if (BuildToolbarPill(S("btn_set_theme_light"), I18n::SettingsThemeLight(lang), !dark, false, 28, 12, 11))
                {
                    UI::Settings::SetTheme(UI::Theme::Light);
                }
            }
            SettingsDetail::EndSettingRowCard();

            // 3. Right Order Rail Toggle Card
            SettingsDetail::BeginSettingRowCard(S("card_right_rail"), Icons::Id::Grid, I18n::SettingsShowRightRailChk(lang),
                                                I18n::SettingsShowRightRailDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_show_right_rail"), state->Engine.Prefs.ShowRightOrderRail,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->Engine.Prefs.ShowRightOrderRail = !state->Engine.Prefs.ShowRightOrderRail;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            // 4. Confirm Band Toggle Card (Right-Side Ticket)
            SettingsDetail::BeginSettingRowCard(S("card_confirm"), Icons::Id::Shield, I18n::SettingsConfirmBandChk(lang),
                                                I18n::SettingsConfirmBandDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_set_confirm_band"), state->Engine.Prefs.UseConfirmBand,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->Engine.Prefs.UseConfirmBand = !state->Engine.Prefs.UseConfirmBand;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            // 5. Floating Chart Quick-Order Confirm Band Toggle Card
            SettingsDetail::BeginSettingRowCard(S("card_chart_confirm"), Icons::Id::Shield, I18n::SettingsChartConfirmBandChk(lang),
                                                I18n::SettingsChartConfirmBandDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_set_chart_confirm_band"), state->Engine.Prefs.UseChartOrderConfirm,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->Engine.Prefs.UseChartOrderConfirm = !state->Engine.Prefs.UseChartOrderConfirm;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();
        }

        void BuildSimSettingsPane(AppState* state, Trade::UiLang lang)
        {
            const Trade::PaperLedger& sim = state->Engine.SimLedger;

            SettingsDetail::BuildSettingSectionHeader(
                S("hdr_sim"), I18n::SettingsTabSim(lang),
                Trade::Tr(lang, S("配置完全本地化的模拟盘本金，支持任意正数 USDT 与即时重置"),
                          S("Configure local shadow simulation capital with arbitrary USDT amount and instant reset")));

            // 1. Live Simulation Account Telemetry Card
            UI::BeginContainer(S("sim_summary"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Padding(UI::Padding(14, 16))
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                     .Gap(12)
                                                     .BackgroundColor(Obsidian::WellBg())
                                                     .Border(UI::Border(1, 1, 1, 3))
                                                     .BorderColor(Obsidian::AccentBorder()));
            {
                UI::BeginContainer(S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(4));
                {
                    SChar curEq[96], curMeta[110];
                    if (Trade::IsZh(lang))
                    {
                        SStr_Format(curEq, S("当前模拟净值 %.2f USDT  ·  初始本金 %.2f USDT"), sim.TotalEquityUsdt, sim.InitialEquityUsdt);
                        SStr_Format(curMeta, S("可用保证金 %.2f USDT   |   活跃持仓 %u   |   当前挂单 %u   |   历史成交 %u"), sim.CashUsdt,
                                    sim.PositionCount, sim.OpenOrderCount, sim.FillCount);
                    }
                    else
                    {
                        SStr_Format(curEq, S("EQUITY %.2f USDT  ·  INITIAL %.2f USDT"), sim.TotalEquityUsdt, sim.InitialEquityUsdt);
                        SStr_Format(curMeta, S("FREE %.2f USDT   |   POS %u   |   OPEN %u   |   FILLS %u"), sim.CashUsdt, sim.PositionCount,
                                    sim.OpenOrderCount, sim.FillCount);
                    }
                    UI::Text(S("eq"), FrameText(curEq),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(13)
                                 .Bold()
                                 .FontFamily(Obsidian::FontForText(curEq, true))
                                 .FontColor(Obsidian::TitleText())
                                 .TextWrap(UI::TextWrap::Wrap));
                    UI::Text(S("meta"), FrameText(curMeta),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(11)
                                 .FontFamily(Obsidian::FontForText(curMeta, true))
                                 .FontColor(Obsidian::SteelText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // 2. Custom Capital Block Card
            SettingsDetail::BeginSettingBlockCard(S("card_sim_cap"), Icons::Id::Payment, I18n::SettingsSimCapitalLabel(lang),
                                                  I18n::SettingsSimHint(lang));
            {
                UI::BeginContainer(S("cap_input_row"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(10));
                {
                    const UI::NumberField::Result capRes =
                        UI::NumberField::Build(S("sim_capital_field"), state->SimCapitalField, state->SimCapitalDraft,
                                               UI::NumberField::Options{}.Min(1.0).Max(1000000000.0).Step(1000.0).Decimals(2).FlexGrow(1));
                    if (capRes.Changed) state->SimCapitalDraft = capRes.Value;

                    UI::Button::Begin(S("btn_apply_sim_capital"), UI::Button::Options{}
                                                                      .FlexShrink(0)
                                                                      .Width(UI::SizePixels(186))
                                                                      .Height(UI::SizePixels(32))
                                                                      .Border(UI::Border(0))
                                                                      .JustifyContent(UI::JustifyContent::Center)
                                                                      .AlignItems(UI::AlignItems::Center)
                                                                      .KeyboardFocusable(false)
                                                                      .SuppressInteractionOverlays()
                                                                      .RenderBackground(Obsidian::RenderPrimaryYellowBtnBg));
                    {
                        const SChar* applyTxt = I18n::SettingsSimApplyBtn(lang);
                        UI::Text(S("lbl"), FrameText(applyTxt),
                                 UI::TextOptions{}
                                     .FontSize(12)
                                     .Bold()
                                     .FontFamily(Obsidian::FontForText(applyTxt, false))
                                     .FontColor(Obsidian::Tokens::NearBlack));
                    }
                    const UI::ElementResult applyRes = UI::Button::End();
                    if (applyRes.MousePressed(::Input::PointerButton::Left))
                    {
                        UI::ClearKeyboardFocus();
                    }
                    if (applyRes.Activated())
                    {
                        state->Engine.Mode = Trade::TradingMode::Sim;
                        Trade::ResetSimLedger(&state->Engine, state->SimCapitalDraft, NowSeconds());
                        state->SimCapitalDraft = state->Engine.Prefs.SimInitialUsdt;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                }
                UI::EndContainer();

                // Quick Preset Chips
                UI::BeginContainer(
                    S("cap_presets"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(6));
                {
                    const SChar* preLbl = Trade::Tr(lang, S("快捷本金:"), S("Presets:"));
                    UI::Text(S("p_lbl"), FrameText(preLbl),
                             UI::TextOptions{}
                                 .FontSize(11)
                                 .FontFamily(Obsidian::FontForText(preLbl, false))
                                 .FontColor(Obsidian::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                    if (BuildToolbarPill(S("btn_cap_10k"), S("10,000"), fabs(state->SimCapitalDraft - 10000.0) < 0.5, false, 26, 11, 11))
                    {
                        state->SimCapitalDraft = 10000.0;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                    if (BuildToolbarPill(S("btn_cap_50k"), S("50,000"), fabs(state->SimCapitalDraft - 50000.0) < 0.5, false, 26, 11, 11))
                    {
                        state->SimCapitalDraft = 50000.0;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                    if (BuildToolbarPill(S("btn_cap_100k"), S("100,000"), fabs(state->SimCapitalDraft - 100000.0) < 0.5, false, 26, 11, 11))
                    {
                        state->SimCapitalDraft = 100000.0;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                    if (BuildToolbarPill(S("btn_cap_500k"), S("500,000"), fabs(state->SimCapitalDraft - 500000.0) < 0.5, false, 26, 11, 11))
                    {
                        state->SimCapitalDraft = 500000.0;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                    if (BuildToolbarPill(S("btn_cap_1m"), S("1,000,000"), fabs(state->SimCapitalDraft - 1000000.0) < 0.5, false, 26, 11,
                                         11))
                    {
                        state->SimCapitalDraft = 1000000.0;
                        ResetNumberFieldState(state->SimCapitalField);
                    }
                }
                UI::EndContainer();
            }
            SettingsDetail::EndSettingBlockCard();
        }

        void BuildChartSettingsPane(AppState* state, Trade::UiLang lang)
        {
            SettingsDetail::BuildSettingSectionHeader(
                S("hdr_chart"), I18n::SettingsTabChart(lang),
                Trade::Tr(lang, S("控制 K 线主图标注、持仓标尺与默认绘制形态，保持看盘纯粹清晰"),
                          S("Configure K-line viewport callouts, position/order lines, and default series rendering")));

            SettingsDetail::BeginSettingRowCard(S("card_extremes"), Icons::Id::Ruler, I18n::SettingsChartExtremesChk(lang),
                                                I18n::SettingsChartExtremesDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_chart_extremes"), state->ChartView.ShowExtremes,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->ChartView.ShowExtremes = !state->ChartView.ShowExtremes;
                    state->Engine.Prefs.ShowExtremes = state->ChartView.ShowExtremes;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingRowCard(S("card_pos_lines"), Icons::Id::Chart, I18n::SettingsChartPosLinesChk(lang),
                                                I18n::SettingsChartPosLinesDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_chart_pos_lines"), state->ChartView.ShowPositionLines,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->ChartView.ShowPositionLines = !state->ChartView.ShowPositionLines;
                    state->Engine.Prefs.ShowPositionLines = state->ChartView.ShowPositionLines;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingRowCard(S("card_crosshair"), Icons::Id::View, I18n::SettingsChartCrosshairChk(lang),
                                                I18n::SettingsChartCrosshairDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_chart_crosshair"), state->ChartView.ShowCrosshair,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->ChartView.ShowCrosshair = !state->ChartView.ShowCrosshair;
                    state->Engine.Prefs.ShowCrosshair = state->ChartView.ShowCrosshair;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingRowCard(
                S("card_fill_markers"), Icons::Id::Chart, Trade::Tr(lang, S("显示图上历史成交标记"), S("Show trade fill markers on chart")),
                Trade::Tr(lang, S("在对应 K 线上标注历史模拟买/卖成交点位与悬停成交明细"),
                          S("Plot historical Buy/Sell execution markers and hover fill details on matching candles")));
            {
                if (UI::Toggle::Build(S("chk_chart_fill_markers"), state->ChartView.ShowFillMarkers,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->ChartView.ShowFillMarkers = !state->ChartView.ShowFillMarkers;
                    state->Engine.Prefs.ShowFillMarkers = state->ChartView.ShowFillMarkers;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingRowCard(S("card_light_paper_well"), Icons::Id::Brightness, I18n::SettingsLightPaperWellChk(lang),
                                                I18n::SettingsLightPaperWellDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_chart_light_paper_well"), state->Engine.Prefs.LightChartPaperWell,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->Engine.Prefs.LightChartPaperWell = !state->Engine.Prefs.LightChartPaperWell;
                    Obsidian::SetLightChartPaperWell(state->Engine.Prefs.LightChartPaperWell);
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingRowCard(S("card_magnetic_snap"), Icons::Id::Grid, I18n::SettingsMagneticSnapChk(lang),
                                                I18n::SettingsMagneticSnapDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_magnetic_window_snap"), state->Engine.Prefs.MagneticWindowSnap,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->Engine.Prefs.MagneticWindowSnap = !state->Engine.Prefs.MagneticWindowSnap;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingRowCard(S("card_popout_btns"), Icons::Id::OpenInNewWindow, I18n::SettingsShowPopoutBtnsChk(lang),
                                                I18n::SettingsShowPopoutBtnsDesc(lang));
            {
                if (UI::Toggle::Build(S("chk_show_popout_buttons"), state->Engine.Prefs.ShowPopoutButtons,
                                      UI::Toggle::Options{}.OnColor(ToggleActiveColor()).KeyboardFocusable(false))
                        .Toggled)
                {
                    state->Engine.Prefs.ShowPopoutButtons = !state->Engine.Prefs.ShowPopoutButtons;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            SettingsDetail::EndSettingRowCard();

            SettingsDetail::BeginSettingBlockCard(S("card_chart_mode"), Icons::Id::Edit, I18n::SettingsChartModeLabel(lang),
                                                  I18n::SettingsChartModeDesc(lang));
            {
                UI::BeginContainer(S("cm_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).Gap(6));
                {
                    for (u32 m = 0; m < (u32)Trade::Charts::ChartMode::Count; m++)
                    {
                        SChar mid[20];
                        SStr_Format(mid, S("set_mode_%u"), m);
                        const auto mv = (Trade::Charts::ChartMode)m;
                        if (BuildToolbarPill(UI::CopyFrameText(mid), I18n::ChartModeName(lang, m), state->ChartView.Mode == mv, false, 28,
                                             12, 11))
                        {
                            state->ChartView.Mode = mv;
                            state->Engine.Prefs.PrimaryChartMode = (u8)mv;
                            Trade::SaveEngineState(&state->Engine);
                        }
                    }
                }
                UI::EndContainer();
            }
            SettingsDetail::EndSettingBlockCard();

            SettingsDetail::BeginSettingBlockCard(
                S("card_chart_indicators"), Icons::Id::Chart,
                Trade::Tr(lang, S("默认技术指标与副图面板"), S("Default Technical Overlays & Sub-Charts")),
                Trade::Tr(lang, S("选择启动时默认激活的主图技术指标与副图指标（与主图工具栏实时同步持久化）"),
                          S("Toggle default main-chart overlays and synchronized sub-chart panes (persisted across sessions)")));
            {
                UI::BeginContainer(S("set_ov_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).Gap(6));
                {
                    if (BuildToolbarPill(S("set_ov_ema"), I18n::ChartOverlayEma(lang), state->ChartView.ShowEma, true, 26, 10, 11))
                    {
                        state->ChartView.ShowEma = !state->ChartView.ShowEma;
                        state->Engine.Prefs.ShowEma = state->ChartView.ShowEma;
                        Trade::SaveEngineState(&state->Engine);
                    }
                    if (BuildToolbarPill(S("set_ov_ma"), I18n::ChartOverlayMa(lang), state->ChartView.ShowMa, true, 26, 10, 11))
                    {
                        state->ChartView.ShowMa = !state->ChartView.ShowMa;
                        state->Engine.Prefs.ShowMa = state->ChartView.ShowMa;
                        Trade::SaveEngineState(&state->Engine);
                    }
                    if (BuildToolbarPill(S("set_ov_boll"), I18n::ChartOverlayBoll(lang), state->ChartView.ShowBollinger, true, 26, 10, 11))
                    {
                        state->ChartView.ShowBollinger = !state->ChartView.ShowBollinger;
                        state->Engine.Prefs.ShowBoll = state->ChartView.ShowBollinger;
                        Trade::SaveEngineState(&state->Engine);
                    }
                    if (BuildToolbarPill(S("set_ov_vwap"), I18n::ChartOverlayVwap(lang), state->ChartView.ShowVwap, true, 26, 10, 11))
                    {
                        state->ChartView.ShowVwap = !state->ChartView.ShowVwap;
                        state->Engine.Prefs.ShowVwap = state->ChartView.ShowVwap;
                        Trade::SaveEngineState(&state->Engine);
                    }
                    if (BuildToolbarPill(S("set_ov_sar"), I18n::ChartOverlaySar(lang), state->ChartView.ShowSar, true, 26, 10, 11))
                    {
                        state->ChartView.ShowSar = !state->ChartView.ShowSar;
                        state->Engine.Prefs.ShowSar = state->ChartView.ShowSar;
                        Trade::SaveEngineState(&state->Engine);
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("set_sub_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).Gap(6));
                {
                    for (u32 si = 0; si < Trade::MaxSubIndicators; si++)
                    {
                        const bool active = state->Engine.Prefs.IsSubActive(si);
                        const bool detached = state->Engine.Prefs.IsSubDetached(si);
                        const SChar* baseLbl = I18n::SubChartShortName(lang, si);
                        SChar pillLbl[32];
                        if (detached)
                            SStr_Format(pillLbl, S("%s↗"), baseLbl);
                        else
                            SStr_Copy(pillLbl, 32, baseLbl);

                        if (BuildToolbarPill(SettingsSubIndicatorBtnId(si), pillLbl, active, !detached, 26, 10, 11))
                        {
                            ToggleSubIndicatorPill(state, (u8)si);
                        }
                    }
                }
                UI::EndContainer();
            }
            SettingsDetail::EndSettingBlockCard();
        }
    } // namespace

    namespace SettingsDetail
    {
        void RenderSettingCardBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Clamp01(el->State.SampleHotT());

            const Color bg = Color::Lerp(Obsidian::PanelBg(), Obsidian::ElevatedBg(), hot * 0.65f);
            const Color ring = Color::Lerp(Obsidian::RingColor(), Obsidian::StrongRingColor(), hot * 0.7f);
            Renderer::FillRect(r, bg);
            if (r.Right - r.Left > 2)
            {
                Renderer::FillRect({r.Left + 1, r.Top + 1, r.Right - 1, r.Top + 2}, Obsidian::SpecularHairline());
            }
            Renderer::DrawRect(r, ring, 1);
        }

        void BuildSettingSectionHeader(const SChar* id, const SChar* title, const SChar* subtitle)
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(4).Margin(UI::Margin(0, 0, 4, 0)));
            {
                UI::Text(S("t"), FrameText(title),
                         UI::TextOptions{}
                             .Width(UI::SizeFill())
                             .FontSize(18)
                             .Bold()
                             .FontFamily(Obsidian::FontForText(title, false))
                             .FontColor(Obsidian::TitleText())
                             .TextWrap(UI::TextWrap::Wrap));
                if (subtitle && subtitle[0])
                {
                    UI::Text(S("sub"), FrameText(subtitle),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(12)
                                 .FontFamily(Obsidian::FontForText(subtitle, false))
                                 .FontColor(Obsidian::SteelText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
            }
            UI::EndContainer();
        }

        void BeginSettingRowCard(const SChar* id, Icons::Id icon, const SChar* title, const SChar* desc)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .Width(UI::SizeFill())
                                       .MinHeight(UI::SizePixels(62))
                                       .Padding(UI::Padding(12, 16))
                                       .Row()
                                       .AlignItems(UI::AlignItems::Center)
                                       .JustifyContent(UI::JustifyContent::SpaceBetween)
                                       .Gap(16)
                                       .Hoverable()
                                       .SuppressInteractionOverlays()
                                       .RenderBackground(RenderSettingCardBg));
            {
                UI::BeginContainer(
                    S("info"),
                    UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(12));
                {
                    BuildCardIconBadge(icon);
                    UI::BeginContainer(S("txts"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(2));
                    {
                        UI::Text(S("title"), FrameText(title),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(13)
                                     .Bold()
                                     .FontFamily(Obsidian::FontForText(title, false))
                                     .FontColor(Obsidian::TitleText())
                                     .TextWrap(UI::TextWrap::Wrap));
                        if (desc && desc[0])
                        {
                            UI::Text(S("desc"), FrameText(desc),
                                     UI::TextOptions{}
                                         .Width(UI::SizeFill())
                                         .FontSize(11)
                                         .FontFamily(Obsidian::FontForText(desc, false))
                                         .FontColor(Obsidian::SteelText())
                                         .TextWrap(UI::TextWrap::Wrap));
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                UI::BeginContainer(S("ctrl"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(6));
            }
        }

        void EndSettingRowCard()
        {
            UI::EndContainer(); // ctrl
            UI::EndContainer(); // card
        }

        void BeginSettingBlockCard(const SChar* id, Icons::Id icon, const SChar* title, const SChar* desc)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .Width(UI::SizeFill())
                                       .Padding(UI::Padding(14, 16))
                                       .Column()
                                       .Gap(12)
                                       .Hoverable()
                                       .SuppressInteractionOverlays()
                                       .RenderBackground(RenderSettingCardBg));
            {
                UI::BeginContainer(S("hdr"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(12));
                {
                    BuildCardIconBadge(icon);
                    UI::BeginContainer(S("txts"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(2));
                    {
                        UI::Text(S("title"), FrameText(title),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(13)
                                     .Bold()
                                     .FontFamily(Obsidian::FontForText(title, false))
                                     .FontColor(Obsidian::TitleText())
                                     .TextWrap(UI::TextWrap::Wrap));
                        if (desc && desc[0])
                        {
                            UI::Text(S("desc"), FrameText(desc),
                                     UI::TextOptions{}
                                         .Width(UI::SizeFill())
                                         .FontSize(11)
                                         .FontFamily(Obsidian::FontForText(desc, false))
                                         .FontColor(Obsidian::SteelText())
                                         .TextWrap(UI::TextWrap::Wrap));
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
        }

        void EndSettingBlockCard()
        {
            UI::EndContainer();
        }
    } // namespace SettingsDetail

    // =========================================================================
    // Full-Page Settings View (Argus Architecture × Obsidian Visual System)
    // =========================================================================
    void BuildSettingsPage(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;

        UI::BeginContainer(S("settings_page"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .FlexGrow(1)
                                                   .MinHeight(UI::SizePixels(0))
                                                   .Row()
                                                   .BackgroundColor(Obsidian::PanelBg())
                                                   .Border(UI::Border(1))
                                                   .BorderColor(Obsidian::RingColor()));
        {
            // Flush-Left Argus Navigation Rail (zero dead left void; aligned directly with section heading)
            UI::BeginContainer(S("settings_nav"), UI::ElementOptions{}
                                                      .FlexShrink(0)
                                                      .Width(UI::SizePixels(216))
                                                      .Height(UI::SizeFill())
                                                      .Column()
                                                      .Gap(4)
                                                      .Padding(UI::Padding(16, 12, 14, 12))
                                                      .BackgroundColor(Obsidian::WellBg())
                                                      .Border(UI::Border(0, 1, 0, 0))
                                                      .BorderColor(Obsidian::RingColor()));
            {
                const SChar* navHead = I18n::SettingsTitle(lang);
                UI::Text(S("nav_title"), FrameText(navHead),
                         UI::TextOptions{}
                             .Margin(UI::Margin(2, 0, 8, 12))
                             .FontSize(11)
                             .Bold()
                             .FontFamily(Obsidian::FontForText(navHead, true))
                             .FontColor(Obsidian::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap));

                if (BuildSettingsNavItem(S("btn_set_tab_general"), Icons::Id::Globe, I18n::SettingsTabGeneral(lang),
                                         state->SettingsTab == 0))
                    state->SettingsTab = 0;
                if (BuildSettingsNavItem(S("btn_set_tab_sim"), Icons::Id::Payment, I18n::SettingsTabSim(lang), state->SettingsTab == 1))
                    state->SettingsTab = 1;
                if (BuildSettingsNavItem(S("btn_set_tab_live"), Icons::Id::Shield, I18n::SettingsTabLive(lang), state->SettingsTab == 2))
                    state->SettingsTab = 2;
                if (BuildSettingsNavItem(S("btn_set_tab_chart"), Icons::Id::Chart, I18n::SettingsTabChart(lang), state->SettingsTab == 3))
                    state->SettingsTab = 3;

                UI::MakeElement(S("nav_sp"), UI::ElementOptions{}.FlexGrow(1).MinHeight(UI::SizePixels(8)));

                SChar verTag[64];
                SStr_Format(verTag, Trade::IsZh(lang) ? S("版本 %s · 本地模拟只读") : S("VER %s · SIM-ONLY"), AppVersionTag);
                UI::Text(S("settings_ver_tag"), FrameText(verTag),
                         UI::TextOptions{}
                             .Width(UI::SizeFill())
                             .Margin(UI::Margin(6, 0, 0, 10))
                             .FontSize(9)
                             .FontFamily(Obsidian::FontForText(verTag, true))
                             .FontColor(Obsidian::SteelText())
                             .TextWrap(UI::TextWrap::Wrap));
            }
            UI::EndContainer();

            // Right Scrollable Settings Canvas with calm reading measure (max 860px)
            UI::BeginContainer(S("settings_pane"), UI::ElementOptions{}
                                                       .FlexGrow(1)
                                                       .MinWidth(UI::SizePixels(0))
                                                       .Height(UI::SizeFill())
                                                       .Column()
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .Padding(UI::Padding(18, 28, 24, 28))
                                                       .Overflow(UI::Overflow::Auto));
            {
                UI::BeginContainer(S("settings_content"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).MaxWidth(UI::SizePixels(860)).Column().Gap(10));
                {
                    if (state->SettingsTab == 0)
                        BuildGeneralSettingsPane(state, lang);
                    else if (state->SettingsTab == 1)
                        BuildSimSettingsPane(state, lang);
                    else if (state->SettingsTab == 2)
                        SettingsDetail::BuildOkxAccountSettingsPane(state, lang);
                    else
                        BuildChartSettingsPane(state, lang);
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
