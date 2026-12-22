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

        if (state->Engine.Mode == Trade::TradingMode::Live)
        {
            state->Engine.Confirm.Active = false;
            return;
        }

        if (UI::CancelPressed())
        {
            state->Engine.Confirm.Active = false;
            return;
        }

        const Trade::UiLang lang = state->Engine.Language;
        const Trade::PendingConfirmOrder c = state->Engine.Confirm;
        bool cancelActivated = false;
        bool acceptActivated = false;
        UI::ElementID bandId = {};

        UI::BeginFloatingLayer(UI::Layer::Modal);
        UI::BeginContainer(S("confirm_scrim"), UI::ElementOptions{}
                                                   .Position(UI::Position::Absolute)
                                                   .Inset(UI::Inset(0))
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizeFill())
                                                   .JustifyContent(UI::JustifyContent::Center)
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .Hoverable()
                                                   .Clickable()
                                                   .SuppressInteractionOverlays()
                                                   .BackgroundColor(Color(0, 0, 0, 155)));
        {
            UI::Element& bandEl = UI::BeginContainer(S("confirm_band"), UI::ElementOptions{}
                                                                            .Width(UI::SizeFill())
                                                                            .Padding(UI::Padding(18, 48))
                                                                            .Row()
                                                                            .AlignItems(UI::AlignItems::Center)
                                                                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                            .Gap(24)
                                                                            .Hoverable()
                                                                            .Clickable()
                                                                            .FocusScope(true)
                                                                            .PixelSnapping(false)
                                                                            .SuppressInteractionOverlays()
                                                                            .RenderBackground(Endfield::RenderConfirmBandBg));
            bandId = bandEl.ID;
            UI::PushFocusScope(bandId, {.HoldsCancel = true});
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

                    const i32 cInstIdx = Trade::FindInstrumentIndex(&state->Engine, c.InstId);
                    const f64 cTick = (cInstIdx >= 0) ? state->Engine.Instruments[(u32)cInstIdx].TickSize : 0.0;
                    SChar qStr[24], pStr[28], desc[288];
                    Trade::FormatQty(qStr, 24, c.Quantity);
                    Trade::FormatPrice(pStr, 28, c.Price, cTick);
                    I18n::FormatConfirmDesc(desc, 288, lang, c.Side, c.OrdType, qStr, pStr, c.Leverage, c.EstMargin, c.EstFee);
                    if (c.OrdType == Trade::OrderType::Limit && c.PostOnly)
                    {
                        SStr_Append(desc, 288, Trade::Tr(lang, S("  [只做Maker]"), S("  [POST-ONLY]")));
                    }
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
                        cancelActivated = true;
                    }
                    if (UI::Button::Build(S("btn_confirm_accept"), FrameText(I18n::ConfirmAcceptBtn(lang)), UI::Button::Options{}.Primary())
                            .Activated())
                    {
                        acceptActivated = true;
                    }
                }
                UI::EndContainer();
            }
            const UI::ElementResult bandRes = UI::EndContainer();
            (void)bandRes;
        }
        const UI::ElementResult scrimRes = UI::EndContainer();
        UI::EndFloatingLayer();

        if (!cancelActivated && !acceptActivated)
        {
            constexpr u16 c_blockMods = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
            for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
            {
                if (evt->Kind == UI::EventKind::Key && evt->KeyPhase == ::Input::KeyPhase::Press && (evt->Modifiers & c_blockMods) == 0 &&
                    (evt->Key == ::Input::Keys::Enter || evt->Key == ::Input::Key::FromCode(::Input::KeyCode::NumpadEnter)))
                {
                    UI::ConsumeEvent(evt);
                    acceptActivated = true;
                    break;
                }
            }
            if (!acceptActivated && scrimRes.Activated())
            {
                cancelActivated = true;
            }
        }

        if (cancelActivated)
        {
            state->Engine.Confirm.Active = false;
            if (bandId.IsValid()) UI::PopFocusScope(bandId);
        }
        else if (acceptActivated)
        {
            state->Engine.Confirm.Active = false;
            if (bandId.IsValid()) UI::PopFocusScope(bandId);
            const i32 idx = Trade::FindInstrumentIndex(&state->Engine, c.InstId);
            if (idx >= 0)
            {
                Trade::ExecuteOrderNow(&state->Engine, (u32)idx, c.Side, c.OrdType, c.Price, c.Quantity, c.Leverage, c.TpPrice, c.SlPrice,
                                       c.ReduceOnly, c.Source, NowSeconds(), c.PostOnly);
            }
        }
    }

    void BuildToastHost(AppState* state)
    {
        UI::Toast::Build(
            S("toast_host"), state->Toasts,
            UI::Toast::Options{}.Corner(UI::Toast::Corner::BottomRight).Width(UI::SizePixels(268)).WindowMargins(Edges(14, 18, 16, 14)));
    }
} // namespace Trade::Panels
