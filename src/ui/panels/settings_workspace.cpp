#include "ui/panels/settings_internal.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels::SettingsDetail
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        Color ToggleActiveColor()
        {
            return Obsidian::IsDark() ? Obsidian::Tokens::Yellow : Obsidian::Tokens::NearBlack;
        }
    } // namespace

    void BuildSimSettingsPane(AppState* state, Trade::UiLang lang)
    {
        const Trade::PaperLedger& sim = state->Engine.SimLedger;

        BuildSettingSectionHeader(S("hdr_sim"), I18n::SettingsTabSim(lang),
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
                             .FontWeight(Renderer::FontWeight::Medium)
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
        BeginSettingBlockCard(S("card_sim_cap"), Icons::Id::Payment, I18n::SettingsSimCapitalLabel(lang), I18n::SettingsSimHint(lang));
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
                                 .FontWeight(Renderer::FontWeight::Medium)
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
            UI::BeginContainer(S("cap_presets"),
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
                if (BuildToolbarPill(S("btn_cap_1m"), S("1,000,000"), fabs(state->SimCapitalDraft - 1000000.0) < 0.5, false, 26, 11, 11))
                {
                    state->SimCapitalDraft = 1000000.0;
                    ResetNumberFieldState(state->SimCapitalField);
                }
            }
            UI::EndContainer();
        }
        EndSettingBlockCard();
    }

    void BuildChartSettingsPane(AppState* state, Trade::UiLang lang)
    {
        BuildSettingSectionHeader(S("hdr_chart"), I18n::SettingsTabChart(lang),
                                  Trade::Tr(lang, S("控制 K 线主图标注、持仓标尺与默认绘制形态，保持看盘纯粹清晰"),
                                            S("Configure K-line viewport callouts, position/order lines, and default series rendering")));

        BeginSettingRowCard(S("card_extremes"), Icons::Id::Ruler, I18n::SettingsChartExtremesChk(lang),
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
        EndSettingRowCard();

        BeginSettingRowCard(S("card_pos_lines"), Icons::Id::Chart, I18n::SettingsChartPosLinesChk(lang),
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
        EndSettingRowCard();

        BeginSettingRowCard(S("card_crosshair"), Icons::Id::View, I18n::SettingsChartCrosshairChk(lang),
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
        EndSettingRowCard();

        BeginSettingRowCard(S("card_fill_markers"), Icons::Id::Chart,
                            Trade::Tr(lang, S("显示图上历史成交标记"), S("Show trade fill markers on chart")),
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
        EndSettingRowCard();

        BeginSettingRowCard(S("card_light_paper_well"), Icons::Id::Brightness, I18n::SettingsLightPaperWellChk(lang),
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
        EndSettingRowCard();

        BeginSettingRowCard(S("card_magnetic_snap"), Icons::Id::Grid, I18n::SettingsMagneticSnapChk(lang),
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
        EndSettingRowCard();

        BeginSettingRowCard(S("card_popout_btns"), Icons::Id::OpenInNewWindow, I18n::SettingsShowPopoutBtnsChk(lang),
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
        EndSettingRowCard();

        BeginSettingBlockCard(S("card_chart_mode"), Icons::Id::Edit, I18n::SettingsChartModeLabel(lang), I18n::SettingsChartModeDesc(lang));
        {
            UI::BeginContainer(S("cm_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).Gap(6));
            {
                for (u32 m = 0; m < (u32)Trade::Charts::ChartMode::Count; m++)
                {
                    SChar mid[20];
                    SStr_Format(mid, S("set_mode_%u"), m);
                    const auto mv = (Trade::Charts::ChartMode)m;
                    if (BuildToolbarPill(UI::CopyFrameText(mid), I18n::ChartModeName(lang, m), state->ChartView.Mode == mv, false, 28, 12,
                                         11))
                    {
                        state->ChartView.Mode = mv;
                        state->Engine.Prefs.PrimaryChartMode = (u8)mv;
                        Trade::SaveEngineState(&state->Engine);
                    }
                }
            }
            UI::EndContainer();
        }
        EndSettingBlockCard();

        BeginSettingBlockCard(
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
        EndSettingBlockCard();
    }
} // namespace Trade::Panels::SettingsDetail
