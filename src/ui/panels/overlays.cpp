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
        if (!state) return;
        const u32 writeSeq = state->Engine.ToastWriteSeq;
        if (writeSeq != state->LastFlushedToastSeq)
        {
            const u32 delta = writeSeq - state->LastFlushedToastSeq;
            const u32 count = delta > Trade::MaxToastSlots ? Trade::MaxToastSlots : delta;
            const Trade::EngineToastItem* latest = nullptr;
            for (u32 k = 0; k < count; k++)
            {
                const u32 seq = writeSeq - (count - 1u - k);
                if (seq == 0u) continue;
                const Trade::EngineToastItem& item = state->Engine.ToastRing[(seq - 1u) % Trade::MaxToastSlots];
                if (item.Seq == seq && item.Kind != 0u) latest = &item;
            }
            state->LastFlushedToastSeq = writeSeq;
            state->Engine.PendingToastKind = 0;
            if (latest)
            {
                UI::Toast::Kind kind = UI::Toast::Kind::Info;
                if (latest->Kind == 2)
                    kind = UI::Toast::Kind::Success;
                else if (latest->Kind == 3)
                    kind = UI::Toast::Kind::Warning;
                else if (latest->Kind == 4)
                    kind = UI::Toast::Kind::Danger;
                SChar titleBuf[96];
                if (count > 1u)
                    SStr_Format(titleBuf, 96, S("%s (+%u)"), latest->Title, count - 1u);
                else
                    SStr_Copy(titleBuf, 96, latest->Title);
                UI::Toast::Clear(state->Toasts);
                UI::Toast::Show(state->Toasts,
                                {.Title = FrameText(titleBuf), .Message = FrameText(latest->Message), .Kind = kind, .DurationMs = 2200});
            }
            return;
        }
        if (state->Engine.PendingToastKind == 0) return;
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

        const f32 confT = Obsidian::Motion::SampleEntrance(0xC07F1B01ull, 1ull, 155.0f, false);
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
                                                   .BackgroundColor(Obsidian::ModalScrim().ScaleAlpha(confT)));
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
            Obsidian::Motion::ApplySlideEntrance(bandEl, confT, 6.0f);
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
                        if (cInstIdx >= 0)
                        {
                            Trade::OrderSubmitParams pvP = {};
                            pvP.InstIdx = (u32)cInstIdx;
                            pvP.Side = c.Side;
                            pvP.OrdType = c.OrdType;
                            pvP.Tif = c.Tif;
                            pvP.LimitPrice = c.Price;
                            pvP.Quantity = c.Quantity;
                            pvP.Leverage = c.Leverage;
                            pvP.TpPrice = c.TpPrice;
                            pvP.SlPrice = c.SlPrice;
                            pvP.TpSlBasis = c.TpSlBasis;
                            pvP.TriggerPrice = c.IsTriggerOrder ? c.TriggerPrice : 0.0;
                            pvP.TriggerBasis = c.TriggerBasis;
                            pvP.ReduceOnly = c.ReduceOnly;
                            pvP.PostOnly = c.PostOnly;
                            pvP.Source = c.Source;
                            Trade::OrderExecutionPreview prev = {};
                            Trade::PreviewOrderExecution(&state->Engine, pvP, 0, &prev);
                            if (prev.Valid)
                            {
                                SChar extra[128] = {};
                                if (!c.IsTriggerOrder && prev.ImmediateTakerQty > 1e-12 && prev.SlippageBps >= 0.05)
                                {
                                    SChar vwapS[28];
                                    Trade::FormatPrice(vwapS, 28, prev.EstAvgFillPx, cTick);
                                    SStr_Format(extra, Trade::IsZh(lang) ? S("  [均价 %s / 滑点 %.1fbps]") : S("  [VWAP %s / +%.1fbps]"),
                                                vwapS, prev.SlippageBps);
                                    SStr_Append(desc, 288, extra);
                                }
                                if (!c.IsTriggerOrder && prev.ImmediateTakerQty > 1e-12 && prev.RestingMakerQty > 1e-12)
                                {
                                    SChar tS[24], mS[24];
                                    Trade::FormatQty(tS, 24, prev.ImmediateTakerQty);
                                    Trade::FormatQty(mS, 24, prev.RestingMakerQty);
                                    SStr_Format(extra, Trade::IsZh(lang) ? S("  [吃 %s / 挂 %s]") : S("  [T %s / M %s]"), tS, mS);
                                    SStr_Append(desc, 288, extra);
                                }
                                if (prev.EstLiqPrice > 0.0)
                                {
                                    SChar liqS[28];
                                    Trade::FormatPrice(liqS, 28, prev.EstLiqPrice, cTick);
                                    SStr_Format(extra, Trade::IsZh(lang) ? S("  [强平 %s]") : S("  [LIQ %s]"), liqS);
                                    SStr_Append(desc, 288, extra);
                                }
                            }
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
                                     .FontWeight(Renderer::FontWeight::Medium)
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
