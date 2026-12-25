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

        void RenderNavBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool dark = Obsidian::IsDark();
            const f32 hot = Clamp01(Obsidian::Motion::SampleHover(el));
            const f32 act = Clamp01(el->State.SampleActiveT());
            f32 activeT = 0.0f;
            bool isActive = false;
            bool ov = false;
            bool bz = false;
            if (!Obsidian::Detail::QueryPillVisual(el->ID.Value, &activeT, &isActive, &ov, &bz)) activeT = isActive ? 1.0f : 0.0f;
            activeT = Clamp01(activeT);

            if (activeT <= 0.005f)
            {
                if (hot <= 0.01f && act <= 0.01f) return;
                const Color baseTone = dark ? Obsidian::Tokens::DarkTitle : Obsidian::Tokens::NearBlack;
                const Color hoverFill = baseTone.WithOpacity(dark ? 0.05f : 0.045f);
                const Color pressFill = baseTone.WithOpacity(dark ? 0.08f : 0.07f);
                Color fill = baseTone.WithOpacity((f32)hoverFill.A / 255.0f * hot);
                if (act > 0.01f) fill = Color::Lerp(fill, pressFill, act);
                Renderer::FillRect(r, fill);
                return;
            }

            const Color idleBg =
                (dark ? Obsidian::Tokens::DarkTitle : Obsidian::Tokens::NearBlack).WithOpacity((dark ? 0.05f : 0.045f) * hot);
            const Color actBg =
                Color::Lerp(Obsidian::PanelBg(), Obsidian::ElevatedBg(), dark ? (0.45f + hot * 0.45f) : (0.55f + hot * 0.45f));
            Renderer::FillRect(r, Color::Lerp(idleBg, actBg, activeT));
            Renderer::DrawRect(r, Obsidian::StrongRingColor().WithOpacity(activeT), 1);

            if (r.Bottom - r.Top > 10)
            {
                const f32 fullH = (f32)(r.Bottom - r.Top - 10);
                const f32 spineH = fullH * activeT;
                const f32 midY = (f32)(r.Top + r.Bottom) * 0.5f;
                const i32 y0 = (i32)roundf(midY - spineH * 0.5f);
                const i32 y1 = (i32)roundf(midY + spineH * 0.5f);
                if (y1 > y0) Renderer::FillRect({r.Left, y0, r.Left + 3, y1}, Obsidian::AccentBorder().WithOpacity(activeT));
            }
        }

        bool BuildSettingsNavItem(const SChar* id, Icons::Id icon, const SChar* label, bool active)
        {
            UI::Element& btnEl = UI::Button::Begin(id, UI::Button::Options{}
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
                                                           .RenderBackground(RenderNavBg));
            const f32 activeT = Obsidian::Motion::SampleState(btnEl.ID.Value ^ 0x5E770011ull, active ? 1.0f : 0.0f, 167.0f);
            Obsidian::Detail::RecordPillVisual(btnEl.ID.Value, activeT, active, false, false);
            {
                UI::Icon(S("ico"), icon,
                         UI::IconOptions{}.FontSize(14).FontColor(Color::Lerp(Obsidian::SteelText(), Obsidian::AccentText(), activeT)));

                UI::TextOptions opts{};
                opts.FlexShrink(1)
                    .MinWidth(UI::SizePixels(0))
                    .FontSize(12)
                    .FontFamily(Obsidian::FontForText(label, false))
                    .FontColor(Color::Lerp(Obsidian::SecondaryText(), Obsidian::TitleText(), activeT))
                    .TextWrap(UI::TextWrap::NoWrap)
                    .TextOverflow(Renderer::TextOverflow::Ellipsis);
                if (active || activeT > 0.55f) opts.FontWeight(Renderer::FontWeight::Medium);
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

            // 2B. Font Rendering Stack Card (Argus Windows ClearType vs Bundled CAD Fonts)
            SettingsDetail::BeginSettingRowCard(S("card_font_stack"), Icons::Id::Font, I18n::SettingsFontStackLabel(lang),
                                                I18n::SettingsFontStackDesc(lang));
            {
                const bool bundled = state->Engine.Prefs.UseBundledFonts;
                if (BuildToolbarPill(S("btn_set_font_native"), I18n::SettingsFontNative(lang), !bundled, false, 28, 12, 11))
                {
                    if (bundled)
                    {
                        state->Engine.Prefs.UseBundledFonts = false;
                        Trade::SaveEngineState(&state->Engine);
                        UI::RequestNextFrame(UI::FrameReason::Layout);
                    }
                }
                if (BuildToolbarPill(S("btn_set_font_bundled"), I18n::SettingsFontBundled(lang), bundled, false, 28, 12, 11))
                {
                    if (!bundled)
                    {
                        state->Engine.Prefs.UseBundledFonts = true;
                        Trade::SaveEngineState(&state->Engine);
                        UI::RequestNextFrame(UI::FrameReason::Layout);
                    }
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
    } // namespace

    namespace SettingsDetail
    {
        void RenderSettingCardBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Clamp01(Obsidian::Motion::SampleHover(el));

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
                                     .FontWeight(Renderer::FontWeight::Medium)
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
                                     .FontWeight(Renderer::FontWeight::Medium)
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
                             .FontWeight(Renderer::FontWeight::Medium)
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
                             .FontSize(Trade::IsZh(lang) ? 11 : 10)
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
                const f32 paneT = Obsidian::Motion::SampleEntrance(0x5E77C0DEull, (u64)(state->SettingsTab + 1), 155.0f, true);
                UI::Element& contentEl = UI::BeginContainer(
                    S("settings_content"), UI::ElementOptions{}.Width(UI::SizeFill()).MaxWidth(UI::SizePixels(860)).Column().Gap(10));
                Obsidian::Motion::ApplySlideEntrance(contentEl, paneT, 5.0f);
                {
                    if (state->SettingsTab == 0)
                        BuildGeneralSettingsPane(state, lang);
                    else if (state->SettingsTab == 1)
                        SettingsDetail::BuildSimSettingsPane(state, lang);
                    else if (state->SettingsTab == 2)
                        SettingsDetail::BuildOkxAccountSettingsPane(state, lang);
                    else
                        SettingsDetail::BuildChartSettingsPane(state, lang);
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
