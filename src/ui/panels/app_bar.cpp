#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void RenderTriStripLogo(UI::Element* el)
        {
            Endfield::DrawTriStrip(el->Geometry.BorderRect);
        }

        void RenderAppBarAccentEdge(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            Renderer::FillRect(r, Endfield::AppBarBg());
            Renderer::FillRect({r.Left, r.Bottom - 1, r.Right, r.Bottom}, Endfield::RingColor());
        }
    } // namespace

    // =========================================================================
    // 1. Minimal Industrial Top AppBar
    //    Left: Brand + SIM/LIVE switcher | Center: Native Drag Gap | Right: Settings
    // =========================================================================
    void BuildTopAppBar(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isSim = (state->Engine.Mode == Trade::TradingMode::Sim);

        UI::AppBar::Begin(S("app_bar"), UI::AppBar::Options{}
                                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                                            .PixelSnapping(false)
                                            .RenderBackground(RenderAppBarAccentEdge));
        {
            // Left cluster: Brand identity + structural divider + SIM/LIVE mode switcher
            UI::BeginContainer(S("bar_left"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(10));
            {
                UI::BeginContainer(S("brand_cluster"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(7));
                {
                    UI::MakeElement(
                        S("tri_strip"),
                        UI::ElementOptions{}.Width(UI::SizePixels(4)).Height(UI::SizePixels(16)).RenderForeground(RenderTriStripLogo));

                    const SChar* brandTxt = I18n::BrandTitle(lang);
                    UI::Text(S("brand"), FrameText(brandTxt),
                             UI::TextOptions{}
                                 .FontSize(13)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(brandTxt, false))
                                 .FontColor(Endfield::TitleText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                UI::MakeElement(S("bar_sep"), UI::ElementOptions{}
                                                  .FlexShrink(0)
                                                  .Width(UI::SizePixels(1))
                                                  .Height(UI::SizePixels(14))
                                                  .BackgroundColor(Endfield::RingColor()));

                UI::BeginContainer(S("mode_switch"), UI::ElementOptions{}
                                                         .FlexShrink(0)
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .Gap(3)
                                                         .Padding(UI::Padding(2))
                                                         .BackgroundColor(Endfield::WellBg())
                                                         .Border(UI::Border(1))
                                                         .BorderColor(Endfield::SubtleRingColor()));
                {
                    if (BuildToolbarPill(S("btn_mode_sim"), I18n::ModeSimBtn(lang), isSim && !state->SettingsOpen, false, 22, 12, 11))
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
                    if (BuildToolbarPill(S("btn_mode_live"), I18n::ModeLiveBtn(lang), !isSim && !state->SettingsOpen, true, 22, 12, 11))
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
                            ResetChartOrderFields(state);
                            Trade::Charts::DismissChartOrder(&state->ChartView);
                            Trade::SaveEngineState(&state->Engine);
                        }
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // Right cluster: Command Palette trigger (Ctrl+K) + Single Settings toggle
            UI::BeginContainer(S("bar_right"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(6));
            {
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
} // namespace Trade::Panels
