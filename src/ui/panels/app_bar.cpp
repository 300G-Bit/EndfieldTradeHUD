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

        void RenderTriStripLogo(UI::Element* el)
        {
            Endfield::DrawTriStrip(el->Geometry.BorderRect);
        }
    } // namespace

    // =========================================================================
    // 1. Top Industrial AppBar
    // =========================================================================
    void BuildTopAppBar(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;

        UI::BeginAppBar(
            S("app_bar"),
            UI::AppBarOptions{}.BackgroundColor(Endfield::AppBarBg()).Border(UI::Border(0, 0, 1, 0)).BorderColor(Endfield::RingColor()));
        {
            UI::BeginContainer(S("bar_inner"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizeFill())
                                                   .Row()
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .Gap(6)
                                                   .Padding(UI::Padding(0, 10)));
            {
                // Signature Endfield 3-band hardware strip + localized brand title
                UI::MakeElement(
                    S("tri_strip"),
                    UI::ElementOptions{}.Width(UI::SizePixels(5)).Height(UI::SizePixels(18)).RenderForeground(RenderTriStripLogo));

                const SChar* brandTxt = I18n::BrandTitle(lang);
                UI::Text(S("brand"), FrameText(brandTxt),
                         UI::TextOptions{}
                             .FontSize(13)
                             .Bold()
                             .FontFamily(Endfield::FontForText(brandTxt, false))
                             .FontColor(Endfield::TitleText())
                             .TextWrap(UI::TextWrap::NoWrap));

                UI::Badge(S("paper_guard"), FrameText(I18n::SimGuardBadge(lang)), UI::BadgeOptions{}.Small().Accent());

                // Dual Ledger Switcher: 01 MIRROR vs 02 SANDBOX
                const bool isMirror = state->Engine.ActiveLedger == Trade::LedgerKind::Mirror;
                if (BuildToolbarPill(S("btn_ledger_mirror"), I18n::LedgerMirror(lang), isMirror, false, 24, 9, 11))
                {
                    state->Engine.ActiveLedger = Trade::LedgerKind::Mirror;
                    Trade::Ai::RunLocalQuantAnalysis(&state->Engine, I18n::QuantMirrorNote(lang));
                    Trade::SaveEngineState(&state->Engine);
                }
                if (BuildToolbarPill(S("btn_ledger_sandbox"), I18n::LedgerSandbox(lang), !isMirror, false, 24, 9, 11))
                {
                    state->Engine.ActiveLedger = Trade::LedgerKind::Sandbox;
                    Trade::Ai::RunLocalQuantAnalysis(&state->Engine, I18n::QuantSandboxNote(lang));
                    Trade::SaveEngineState(&state->Engine);
                }

                // Spacer drag area
                UI::Element& dragSpacer =
                    UI::MakeElement(S("drag_spacer"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(6)).Height(UI::SizeFill()));
                UI::AppBarDragArea(dragSpacer.ID);

                // OKX Read-Only Sync & Ledger Actions
                const bool syncing = Trade::Bridge::IsOkxSyncInFlight();
                if (UI::Button(S("btn_sync_okx"), FrameText(I18n::SyncOkxBtn(lang, syncing)),
                               UI::ButtonOptions{}
                                   .Small()
                                   .Outline()
                                   .KeyboardFocusable(false)
                                   .Leading(UI::ButtonAffix{}.Icon(Icons::Id::Sync))
                                   .Disabled(syncing))
                        .Activated())
                {
                    Trade::Bridge::RequestOkxCliReadOnlySync(&state->Engine, false);
                }

                if (UI::Button(S("btn_clone_mirror"), FrameText(I18n::CloneMirrorBtn(lang)),
                               UI::ButtonOptions{}.Small().Secondary().KeyboardFocusable(false).Disabled(syncing))
                        .Activated())
                {
                    if (state->Engine.RealOkx.Synced)
                        Trade::CloneRealAccountToMirror(&state->Engine, NowSeconds());
                    else
                        Trade::Bridge::RequestOkxCliReadOnlySync(&state->Engine, true);
                    state->Engine.ActiveLedger = Trade::LedgerKind::Mirror;
                }

                if (!isMirror)
                {
                    if (UI::Button(S("btn_reset_sandbox"), FrameText(I18n::ResetSandboxBtn(lang)),
                                   UI::ButtonOptions{}.Small().Ghost().KeyboardFocusable(false))
                            .Activated())
                    {
                        Trade::ResetSandboxLedger(&state->Engine, 100000.0, NowSeconds());
                    }
                }

                // AI Config Modal trigger
                if (UI::Button(
                        S("btn_ai_settings"), FrameText(I18n::AiConfigBtn(lang)),
                        UI::ButtonOptions{}.Small().Outline().KeyboardFocusable(false).Leading(UI::ButtonAffix{}.Icon(Icons::Id::Settings)))
                        .Activated())
                {
                    UI::TextInput::SetText(state->AiBaseUrlInput, state->Engine.AiCfg.BaseUrl, SStr_Length(state->Engine.AiCfg.BaseUrl));
                    UI::TextInput::SetText(state->AiModelInput, state->Engine.AiCfg.ModelName, SStr_Length(state->Engine.AiCfg.ModelName));
                    UI::TextInput::SetText(state->AiApiKeyInput, state->Engine.AiCfg.ApiKey, SStr_Length(state->Engine.AiCfg.ApiKey));
                    UI::Modal::Open(state->AiConfigModal);
                }

                // Ink Dark <-> Mineral Paper Theme Toggle
                if (UI::Button(
                        S("btn_toggle_theme"), FrameText(I18n::ThemeToggleBtn(lang, Endfield::IsDark())),
                        UI::ButtonOptions{}.Small().Ghost().KeyboardFocusable(false).Leading(UI::ButtonAffix{}.Icon(Icons::Id::Brightness)))
                        .Activated())
                {
                    UI::Settings::SetThemeMode(Endfield::IsDark() ? UI::Settings::ThemeMode::Light : UI::Settings::ThemeMode::Dark);
                }

                // Bilingual Chinese (简体中文) <-> English (EN) Toggle
                if (BuildToolbarPill(S("btn_toggle_lang"), I18n::LangToggleBtn(lang), false, false, 24, 8, 11))
                {
                    Trade::ToggleLanguage(&state->Engine);
                    state->ChartView.UseChinese = Trade::IsZh(state->Engine.Language);
                    Endfield::SetLanguageTypography(state->ChartView.UseChinese);
                    Trade::Ai::RunLocalQuantAnalysis(&state->Engine);
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            UI::EndContainer();

            UI::AppBarPlatformControls();
        }
        UI::EndAppBar();
    }
} // namespace Trade::Panels
