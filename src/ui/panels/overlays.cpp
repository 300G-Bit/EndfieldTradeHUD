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
    // 6. Overlays: Endfield ConfirmBand + Toasts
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
                    if (UI::Button::Build(S("btn_confirm_cancel"), FrameText(I18n::ConfirmCancelBtn(lang)),
                                          UI::Button::Options{}.Secondary())
                            .Activated())
                    {
                        state->Engine.Confirm.Active = false;
                    }
                    if (UI::Button::Build(S("btn_confirm_accept"), FrameText(I18n::ConfirmAcceptBtn(lang)), UI::Button::Options{}.Primary())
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

    void BuildToastHost(AppState* state)
    {
        UI::Toast::Build(
            S("toast_host"), state->Toasts,
            UI::Toast::Options{}.Corner(UI::Toast::Corner::BottomRight).Width(UI::SizePixels(268)).WindowMargins(Edges(14, 18, 16, 14)));
    }
} // namespace Trade::Panels
