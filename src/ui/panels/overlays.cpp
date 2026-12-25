#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void RenderConfirmTriStripFg(UI::Element* el)
        {
            Obsidian::DrawTriStrip(el->Geometry.BorderRect);
        }
    } // namespace

    // =========================================================================
    // 6. Overlays: Obsidian ConfirmBand + Toasts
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

    void DismissConfirmBand(AppState* state)
    {
        if (!state) return;
        state->Engine.Confirm.Active = false;
        if (state->ConfirmFocusPushed)
        {
            if (state->ConfirmFocusScopeId.IsValid())
            {
                UI::PopFocusScope(state->ConfirmFocusScopeId);
            }
            state->ConfirmFocusPushed = false;
            state->ConfirmFocusScopeId = {};
        }
    }

    void BuildConfirmBandOverlay(AppState* state)
    {
        if (!state) return;

        if (state->SettingsOpen || state->Engine.Mode == Trade::TradingMode::Live)
        {
            if (state->Engine.Confirm.Active || state->ConfirmFocusPushed)
            {
                DismissConfirmBand(state);
            }
            return;
        }

        if (!state->Engine.Confirm.Active)
        {
            if (state->ConfirmFocusPushed)
            {
                DismissConfirmBand(state);
            }
            return;
        }

        if (UI::CancelPressed())
        {
            DismissConfirmBand(state);
            return;
        }

        const Trade::UiLang lang = state->Engine.Language;
        const Trade::PendingConfirmOrder c = state->Engine.Confirm;
        bool cancelActivated = false;
        bool acceptActivated = false;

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
                                                   .BackgroundColor(Obsidian::ModalScrim()));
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
                                                                            .SuppressInteractionOverlays()
                                                                            .RenderBackground(Obsidian::RenderConfirmBandBg));
            state->ConfirmFocusScopeId = bandEl.ID;
            state->ConfirmFocusPushed = true;
            UI::PushFocusScope(bandEl.ID, {.HoldsCancel = true});
            {
                UI::BeginContainer(
                    S("cb_lhs"),
                    UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(14));
                {
                    UI::MakeElement(S("cb_tristrip"), UI::ElementOptions{}
                                                          .FlexShrink(0)
                                                          .Width(UI::SizePixels(5))
                                                          .Height(UI::SizePixels(40))
                                                          .RenderForeground(RenderConfirmTriStripFg));

                    UI::BeginContainer(S("cb_text"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(4));
                    {
                        SChar title[160];
                        I18n::FormatConfirmTitle(title, 160, lang, c.InstId, Trade::ActiveLedger(&state->Engine).Name);
                        UI::Text(S("t"), FrameText(title),
                                 UI::TextOptions{}
                                     .FontSize(15)
                                     .Bold()
                                     .FontFamily(Obsidian::FontForText(title, false))
                                     .FontColor(Obsidian::Tokens::Yellow));

                        const i32 cInstIdx = Trade::FindInstrumentIndex(&state->Engine, c.InstId);
                        const f64 cTick = (cInstIdx >= 0) ? state->Engine.Instruments[(u32)cInstIdx].TickSize : 0.0;
                        SChar qStr[24], pStr[28], desc[288];
                        Trade::FormatQty(qStr, 24, c.Quantity);
                        Trade::FormatPrice(pStr, 28, c.Price, cTick);
                        I18n::FormatConfirmDesc(desc, 288, lang, c.Side, c.OrdType, qStr, pStr, c.Leverage, c.EstMargin, c.EstFee);
                        if (c.IsTriggerOrder)
                        {
                            SChar tStr[28], tTag[64];
                            Trade::FormatPrice(tStr, 28, c.TriggerPrice, cTick);
                            SStr_Format(tTag, Trade::IsZh(lang) ? S("  [计划触发 @ %s %s]") : S("  [STOP @ %s %s]"), tStr,
                                        c.TriggerBasis == Trade::TriggerPriceBasis::Mark ? Trade::Tr(lang, S("标记"), S("MARK"))
                                                                                         : Trade::Tr(lang, S("最新"), S("LAST")));
                            SStr_Append(desc, 288, tTag);
                        }
                        else if (c.OrdType == Trade::OrderType::Limit && c.PostOnly)
                        {
                            SStr_Append(desc, 288, Trade::Tr(lang, S("  [只做Maker]"), S("  [POST-ONLY]")));
                        }
                        else if (c.OrdType == Trade::OrderType::Limit && c.Tif == Trade::TimeInForce::IOC)
                        {
                            SStr_Append(desc, 288, S("  [IOC]"));
                        }
                        else if (c.OrdType == Trade::OrderType::Limit && c.Tif == Trade::TimeInForce::FOK)
                        {
                            SStr_Append(desc, 288, S("  [FOK]"));
                        }
                        UI::Text(S("d"), FrameText(desc),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(12)
                                     .FontFamily(Obsidian::FontForText(desc, true))
                                     .FontColor(Color(0xF0F2F0))
                                     .TextWrap(UI::TextWrap::Wrap));
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                UI::BeginContainer(S("cb_btns"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(10));
                {
                    if (UI::Button::Build(S("btn_confirm_cancel"), FrameText(I18n::ConfirmCancelBtn(lang)),
                                          UI::Button::Options{}.Secondary())
                            .Activated())
                    {
                        cancelActivated = true;
                    }

                    UI::Button::Begin(S("btn_confirm_accept"), UI::Button::Options{}
                                                                   .Height(UI::SizePixels(34))
                                                                   .Padding(UI::Padding(0, 18))
                                                                   .Border(UI::Border(0))
                                                                   .BackgroundColor(Color(0, 0, 0, 0))
                                                                   .JustifyContent(UI::JustifyContent::Center)
                                                                   .AlignItems(UI::AlignItems::Center)
                                                                   .SuppressInteractionOverlays()
                                                                   .RenderBackground(Obsidian::RenderNotchedPrimaryCtaBg));
                    {
                        const SChar* accTxt = I18n::ConfirmAcceptBtn(lang);
                        UI::Text(S("lbl"), FrameText(accTxt),
                                 UI::TextOptions{}
                                     .FontSize(12)
                                     .Bold()
                                     .FontFamily(Obsidian::FontForText(accTxt, false))
                                     .FontColor(Obsidian::Tokens::NearBlack)
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    if (UI::Button::End().Activated())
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
            DismissConfirmBand(state);
        }
        else if (acceptActivated)
        {
            DismissConfirmBand(state);
            const i32 idx = Trade::FindInstrumentIndex(&state->Engine, c.InstId);
            if (idx >= 0)
            {
                Trade::OrderSubmitParams p = {};
                p.InstIdx = (u32)idx;
                p.Side = c.Side;
                p.OrdType = c.OrdType;
                p.Tif = c.Tif;
                p.LimitPrice = c.Price;
                p.Quantity = c.Quantity;
                p.Leverage = c.Leverage;
                p.TpPrice = c.TpPrice;
                p.SlPrice = c.SlPrice;
                p.TpSlBasis = c.TpSlBasis;
                p.TriggerPrice = c.IsTriggerOrder ? c.TriggerPrice : 0.0;
                p.TriggerBasis = c.TriggerBasis;
                p.ReduceOnly = c.ReduceOnly;
                p.PostOnly = c.PostOnly;
                p.Source = c.Source;
                p.NowSec = NowSeconds();
                Trade::ExecuteOrderNowEx(&state->Engine, p);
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
