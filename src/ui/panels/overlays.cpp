#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;
    } // namespace

    // =========================================================================
    // 6. Overlays: Endfield ConfirmBand + AI Config Modal + Toasts
    // =========================================================================
    void FlushEngineToast(AppState* state)
    {
        if (!state || state->Engine.PendingToastKind == 0) return;
        UI::Toast::Kind kind = UI::Toast::Kind::Info;
        if (state->Engine.PendingToastKind == 2)
            kind = UI::Toast::Kind::Success;
        else if (state->Engine.PendingToastKind == 3)
            kind = UI::Toast::Kind::Warning;
        else if (state->Engine.PendingToastKind == 4)
            kind = UI::Toast::Kind::Danger;

        UI::Toast::Clear(state->Toasts);
        UI::Toast::Show(state->Toasts, {.Title = FrameText(state->Engine.LastToastTitle),
                                        .Message = FrameText(state->Engine.LastToastMsg),
                                        .Kind = kind,
                                        .DurationMs = 2200});
        state->Engine.PendingToastKind = 0;
    }

    void BuildConfirmBandOverlay(AppState* state)
    {
        if (!state->Engine.Confirm.Active) return;

        if (UI::CancelPressed())
        {
            state->Engine.Confirm.Active = false;
            return;
        }

        const Trade::UiLang lang = state->Engine.Language;
        const Trade::PendingConfirmOrder c = state->Engine.Confirm;

        UI::BeginFloatingLayer(UI::Layer::Modal);
        UI::BeginContainer(S("confirm_scrim"), UI::ElementOptions{}
                                                   .Position(UI::Position::Absolute)
                                                   .Inset(UI::Inset(0))
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizeFill())
                                                   .JustifyContent(UI::JustifyContent::Center)
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .BackgroundColor(Color(0, 0, 0, 155)));
        {
            UI::BeginContainer(S("confirm_band"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Padding(UI::Padding(18, 48))
                                                      .Row()
                                                      .AlignItems(UI::AlignItems::Center)
                                                      .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                      .Gap(24)
                                                      .PixelSnapping(false)
                                                      .RenderBackground(Endfield::RenderConfirmBandBg));
            {
                UI::BeginContainer(S("cb_text"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(4));
                {
                    SChar title[160];
                    I18n::FormatConfirmTitle(title, 160, lang, c.InstId, Trade::ActiveLedger(&state->Engine).Name);
                    UI::Text(S("t"), FrameText(title),
                             UI::TextOptions{}
                                 .FontSize(15)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(title, false))
                                 .FontColor(Endfield::Tokens::Yellow));

                    SChar qStr[24], pStr[24], desc[256];
                    Trade::FormatQty(qStr, 24, c.Quantity);
                    Trade::FormatPrice(pStr, 24, c.Price);
                    I18n::FormatConfirmDesc(desc, 256, lang, c.Side, c.OrdType, qStr, pStr, c.Leverage, c.EstMargin, c.EstFee);
                    UI::Text(S("d"), FrameText(desc),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(12)
                                 .FontFamily(Endfield::FontForText(desc, true))
                                 .FontColor(Color(0xE8E8E2))
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                UI::EndContainer();

                UI::BeginContainer(S("cb_btns"), UI::ElementOptions{}.FlexShrink(0).Row().Gap(10));
                {
                    if (UI::Button(S("btn_confirm_cancel"), FrameText(I18n::ConfirmCancelBtn(lang)), UI::ButtonOptions{}.Secondary())
                            .Activated())
                    {
                        state->Engine.Confirm.Active = false;
                    }
                    if (UI::Button(S("btn_confirm_accept"), FrameText(I18n::ConfirmAcceptBtn(lang)), UI::ButtonOptions{}.Primary())
                            .Activated())
                    {
                        state->Engine.Confirm.Active = false;
                        const i32 idx = Trade::FindInstrumentIndex(&state->Engine, c.InstId);
                        if (idx >= 0)
                        {
                            Trade::ExecuteOrderNow(&state->Engine, (u32)idx, c.Side, c.OrdType, c.Price, c.Quantity, c.Leverage, c.TpPrice,
                                                   c.SlPrice, c.ReduceOnly, c.Source, NowSeconds());
                        }
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        UI::EndContainer();
        UI::EndFloatingLayer();
    }

    void BuildAiConfigModal(AppState* state)
    {
        if (!UI::Modal::IsOpen(state->AiConfigModal)) return;

        const Trade::UiLang lang = state->Engine.Language;

        if (UI::Modal::Begin(S("ai_config_modal"), state->AiConfigModal,
                             UI::Modal::Options{}.Title(I18n::AiModalTitle(lang)).Width(UI::SizePixels(480))))
        {
            UI::BeginContainer(S("cfg_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(10));
            {
                const SChar* pLbl = I18n::AiModalProtoLabel(lang);
                UI::Text(S("p_lbl"), FrameText(pLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(pLbl, true)).FontColor(Endfield::SteelText()));

                UI::SegmentedButtonItem protos[3] = {{FrameText(I18n::AiModalProtoOpenAi(lang))},
                                                     {FrameText(I18n::AiModalProtoGemini(lang))},
                                                     {FrameText(I18n::AiModalProtoLocalQuant(lang))}};
                const i32 picked = UI::SegmentedButton(S("ai_proto_seg"), protos, 3, (i32)state->Engine.AiCfg.Protocol,
                                                       UI::SegmentedButtonOptions{}.Small().Width(UI::SizeFill()))
                                       .ClickedIndex;
                if (picked >= 0 && picked != (i32)state->Engine.AiCfg.Protocol)
                {
                    state->Engine.AiCfg.Protocol = (Trade::AiProtocol)picked;
                    if (picked == 1)
                    {
                        UI::TextInput::SetText(state->AiBaseUrlInput, S("https://generativelanguage.googleapis.com/v1beta"), 48);
                        UI::TextInput::SetText(state->AiModelInput, S("gemini-2.5-flash"), 16);
                    }
                    else if (picked == 0)
                    {
                        UI::TextInput::SetText(state->AiBaseUrlInput, S("https://api.openai.com/v1"), 25);
                        UI::TextInput::SetText(state->AiModelInput, S("gpt-4o-mini"), 11);
                    }
                }

                const SChar* uLbl = I18n::AiModalBaseUrlLabel(lang);
                UI::Text(S("u_lbl"), FrameText(uLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(uLbl, true)).FontColor(Endfield::SteelText()));
                UI::TextInput::Build(S("ai_cfg_url"), state->AiBaseUrlInput,
                                     UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Placeholder(S("https://api.openai.com/v1")));

                const SChar* mLbl = I18n::AiModalModelLabel(lang);
                UI::Text(S("m_lbl"), FrameText(mLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(mLbl, true)).FontColor(Endfield::SteelText()));
                UI::TextInput::Build(
                    S("ai_cfg_model"), state->AiModelInput,
                    UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Placeholder(S("gpt-4o-mini / gemini-2.5-flash")));

                const SChar* kLbl = I18n::AiModalApiKeyLabel(lang);
                UI::Text(S("k_lbl"), FrameText(kLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(kLbl, true)).FontColor(Endfield::SteelText()));
                UI::TextInput::Build(
                    S("ai_cfg_key"), state->AiApiKeyInput,
                    UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Password().Revealable().Placeholder(S("sk-... / AIza...")));
            }
            UI::EndContainer();

            UI::Modal::BeginFooter(state->AiConfigModal);
            {
                if (UI::Button(S("btn_ai_cfg_cancel"), FrameText(I18n::AiModalCancelBtn(lang)), UI::ButtonOptions{}.Secondary())
                        .Activated())
                {
                    UI::Modal::Close(state->AiConfigModal);
                }
                if (UI::Button(S("btn_ai_cfg_save"), FrameText(I18n::AiModalSaveBtn(lang)), UI::ButtonOptions{}.Primary()).Activated())
                {
                    const SString uStr = UI::TextInput::Text(state->AiBaseUrlInput);
                    const SString mStr = UI::TextInput::Text(state->AiModelInput);
                    const SString kStr = UI::TextInput::Text(state->AiApiKeyInput);
                    SStr_Copy(state->Engine.AiCfg.BaseUrl, uStr.Data ? uStr.Data->Base : S(""));
                    SStr_Copy(state->Engine.AiCfg.ModelName, mStr.Data ? mStr.Data->Base : S(""));
                    SStr_Copy(state->Engine.AiCfg.ApiKey, kStr.Data ? kStr.Data->Base : S(""));
                    Trade::SaveEngineState(&state->Engine);
                    UI::Modal::Close(state->AiConfigModal);
                }
            }
            UI::Modal::EndFooter(state->AiConfigModal);
        }
        UI::Modal::End(state->AiConfigModal);
    }

    void BuildToastHost(AppState* state)
    {
        UI::Toast::Build(
            S("toast_host"), state->Toasts,
            UI::Toast::Options{}.Corner(UI::Toast::Corner::BottomLeft).Width(UI::SizePixels(236)).WindowMargins(Edges(14, 14, 16, 256)));
    }
} // namespace Trade::Panels
