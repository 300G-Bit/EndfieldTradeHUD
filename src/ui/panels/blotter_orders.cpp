#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        f64 LookupOrderTick(const Trade::EngineState& eng, const SChar* instId)
        {
            const i32 idx = Trade::FindInstrumentIndex(&eng, instId);
            return (idx >= 0 && eng.Instruments[(u32)idx].TickSize > 0.0) ? eng.Instruments[(u32)idx].TickSize : 0.01;
        }
    } // namespace

    // =========================================================================
    // 2nd Sim Blotter Tab: Working Limit Orders (FIFO Queue / Partial Fills / TIF)
    //                      & Conditional Stop-Market / Stop-Limit Trigger Orders
    // =========================================================================
    void BuildBlotterOrdersTab(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isDeckSat = Trade::Satellite::IsDeckSatelliteProcess();
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);
        const Trade::InstrumentSpec& activeInst = Trade::ActiveInstrument(&state->Engine);
        const u64 nowSec = NowSeconds();

        bool editingOrdFound = false;
        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            if (ledger.OpenOrders[i].OrderId == state->EditingAmendOrderId) editingOrdFound = true;
        }
        if (!editingOrdFound) state->EditingAmendOrderId = 0;

        if (ledger.OpenOrderCount == 0)
        {
            Obsidian::BuildHatchedWireframeEmpty(S("empty_ord"), I18n::EmptyOrders(lang), 72);
        }

        u64 pendingCancelOrdId = 0;
        i32 pendingAmendOrdIdx = -1;
        i32 pendingFocusOrdInst = -1;

        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            const Trade::PaperOrder o = ledger.OpenOrders[i];
            const f64 oTick = LookupOrderTick(state->Engine, o.InstId);
            SChar rowId[32], focusId[32], amendId[32], canId[32], line[280], qStr[24], pStr[28];
            SStr_Format(rowId, S("ord_row_%u"), i);
            SStr_Format(focusId, S("focus_ord_%u"), i);
            SStr_Format(amendId, S("amend_ord_%u"), i);
            SStr_Format(canId, S("cancel_ord_%u"), i);
            Trade::FormatQty(qStr, 24, o.Quantity);
            Trade::FormatPrice(pStr, 28, o.IsTriggerOrder ? o.TriggerPrice : o.Price, oTick);
            I18n::FormatOpenOrderRow(line, 280, lang, o.OrderId, o.InstId, o.Side, qStr, pStr, o.Leverage);

            if (o.IsTriggerOrder)
            {
                SChar trigTag[96], execPxBuf[28];
                const SChar* op = o.TriggerAbove ? S("≥") : S("≤");
                const SChar* basisTxt = (o.TriggerBasis == Trade::TriggerPriceBasis::Mark) ? Trade::Tr(lang, S("标记"), S("MARK"))
                                                                                           : Trade::Tr(lang, S("最新"), S("LAST"));
                if (o.OrdType == Trade::OrderType::Limit)
                {
                    Trade::FormatPrice(execPxBuf, 28, o.Price, oTick);
                    SStr_Format(trigTag, Trade::IsZh(lang) ? S("  [计划%s%s·%s->限价%s]") : S("  [STOP %s%s %s->LMT %s]"), op, pStr,
                                basisTxt, execPxBuf);
                }
                else
                {
                    SStr_Format(trigTag, Trade::IsZh(lang) ? S("  [计划%s%s·%s->市价]") : S("  [STOP %s%s %s->MKT]"), op, pStr, basisTxt);
                }
                SStr_Append(line, 280, trigTag);
            }
            else
            {
                if (o.PostOnly)
                    SStr_Append(line, 280, Trade::Tr(lang, S("  [只做Maker]"), S("  [POST-ONLY]")));
                else if (o.Tif == Trade::TimeInForce::IOC)
                    SStr_Append(line, 280, S("  [IOC]"));
                else if (o.Tif == Trade::TimeInForce::FOK)
                    SStr_Append(line, 280, S("  [FOK]"));

                if (o.FilledQuantity > 1e-9)
                {
                    SChar fBuf[24], iBuf[24], pTag[72];
                    Trade::FormatQty(fBuf, 24, o.FilledQuantity);
                    Trade::FormatQty(iBuf, 24, o.InitialQuantity > 0.0 ? o.InitialQuantity : (o.FilledQuantity + o.Quantity));
                    SStr_Format(pTag, Trade::IsZh(lang) ? S("  [已成 %s/%s]") : S("  [PARTIAL %s/%s]"), fBuf, iBuf);
                    SStr_Append(line, 280, pTag);
                }
                if (o.QueueAheadQty > 1e-6)
                {
                    SChar qaBuf[24], qTag[48];
                    Trade::FormatQty(qaBuf, 24, o.QueueAheadQty);
                    SStr_Format(qTag, Trade::IsZh(lang) ? S("  排队~%s") : S("  Q~%s"), qaBuf);
                    SStr_Append(line, 280, qTag);
                }
            }

            if (o.ReduceOnly) SStr_Append(line, 280, Trade::Tr(lang, S("  [只减仓]"), S("  [RO]")));

            UI::BeginContainer(UI::CopyFrameText(rowId),
                               UI::ElementOptions{}
                                   .Width(UI::SizeFill())
                                   .Padding(UI::Padding(5, 10))
                                   .Row()
                                   .AlignItems(UI::AlignItems::Center)
                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                   .Gap(8)
                                   .BackgroundColor(Obsidian::PanelBg())
                                   .Border(UI::Border(1, 1, 1, 3))
                                   .BorderColor(o.IsTriggerOrder ? Obsidian::CyanBorder() : Obsidian::AccentBorder()));
            {
                UI::Text(S("txt"), FrameText(line),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .TabularNums(true)
                             .FontFamily(Obsidian::FontForText(line, true))
                             .FontColor(Obsidian::BodyText())
                             .TextWrap(UI::TextWrap::Wrap));

                UI::BeginContainer(S("rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(5));
                {
                    const i32 oInstIdx = Trade::FindInstrumentIndex(&state->Engine, o.InstId);
                    if (oInstIdx >= 0 && SStr_Compare(o.InstId, activeInst.InstId) != 0)
                    {
                        if (BuildToolbarPill(UI::CopyFrameText(focusId), Trade::Tr(lang, S("定位"), S("FOCUS")), false, true, 22, 6, 10))
                        {
                            pendingFocusOrdInst = oInstIdx;
                        }
                    }

                    const bool amendingThis = (state->EditingAmendOrderId == o.OrderId);
                    if (BuildToolbarPill(UI::CopyFrameText(amendId), Trade::Tr(lang, S("改价"), S("AMEND")), amendingThis, true, 22, 7, 10))
                    {
                        if (amendingThis)
                        {
                            state->EditingAmendOrderId = 0;
                        }
                        else
                        {
                            state->EditingAmendOrderId = o.OrderId;
                            state->BlotterAmendPxDraft = o.Price;
                            state->BlotterAmendTriggerPxDraft = o.IsTriggerOrder ? o.TriggerPrice : 0.0;
                            ResetNumberFieldState(state->BlotterAmendPxField);
                            ResetNumberFieldState(state->BlotterAmendTrigField);
                        }
                    }

                    if (UI::Button::Build(UI::CopyFrameText(canId), FrameText(I18n::CancelOrderBtn(lang)),
                                          UI::Button::Options{}.FlexShrink(0).Small().Secondary().KeyboardFocusable(false))
                            .Activated())
                    {
                        pendingCancelOrdId = o.OrderId;
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            if (state->EditingAmendOrderId == o.OrderId)
            {
                const u8 pxDec = PriceDecimalsForTick(oTick);
                const f64 pxStep = EffectiveNumberFieldStep(oTick, pxDec);

                UI::BeginContainer(S("ord_amend_editor"), UI::ElementOptions{}
                                                              .Width(UI::SizeFill())
                                                              .Padding(UI::Padding(5, 10))
                                                              .Row()
                                                              .FlexWrap(true)
                                                              .AlignItems(UI::AlignItems::Center)
                                                              .Gap(6, 4)
                                                              .BackgroundColor(Obsidian::PanelBg())
                                                              .Border(UI::Border(1, 1, 1, 2))
                                                              .BorderColor(Obsidian::CyanBorder()));
                {
                    if (o.IsTriggerOrder)
                    {
                        const SChar* tLbl = Trade::Tr(lang, S("新触发价"), S("TRIGGER PX"));
                        UI::Text(S("tl"), FrameText(tLbl),
                                 UI::TextOptions{}
                                     .FontSize(Obsidian::HasCjk(tLbl) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(tLbl, true))
                                     .FontColor(Obsidian::CyanText()));
                        const UI::NumberField::Result tr = UI::NumberField::Build(
                            S("blotter_amend_trig_field"), state->BlotterAmendTrigField, state->BlotterAmendTriggerPxDraft,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDec).Width(UI::SizePixels(116)));
                        if (tr.Changed) state->BlotterAmendTriggerPxDraft = Trade::SnapPriceToTick(tr.Value, oTick);
                    }

                    if (!o.IsTriggerOrder || o.OrdType == Trade::OrderType::Limit)
                    {
                        const SChar* lbl = Trade::Tr(lang, S("新限价"), S("NEW LIMIT PX"));
                        UI::Text(S("l"), FrameText(lbl),
                                 UI::TextOptions{}
                                     .FontSize(Obsidian::HasCjk(lbl) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(lbl, true))
                                     .FontColor(Obsidian::CyanText()));

                        const UI::NumberField::Result pr = UI::NumberField::Build(
                            S("blotter_amend_px_field"), state->BlotterAmendPxField, state->BlotterAmendPxDraft,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDec).Width(UI::SizePixels(126)));
                        if (pr.Changed) state->BlotterAmendPxDraft = Trade::SnapPriceToTick(pr.Value, oTick);
                    }

                    const UI::Button::Result saveRes =
                        UI::Button::Build(S("btn_blotter_amend_save"), FrameText(Trade::Tr(lang, S("确认改价"), S("SAVE"))),
                                          UI::Button::Options{}.Small().Primary().KeyboardFocusable(false));
                    if (saveRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                    if (saveRes.Activated()) pendingAmendOrdIdx = (i32)i;

                    if (UI::Button::Build(S("btn_blotter_amend_cancel"), FrameText(Trade::Tr(lang, S("取消"), S("CANCEL"))),
                                          UI::Button::Options{}.Small().Ghost().KeyboardFocusable(false))
                            .Activated())
                    {
                        state->EditingAmendOrderId = 0;
                    }
                }
                UI::EndContainer();
            }
        }

        if (pendingAmendOrdIdx >= 0 && (u32)pendingAmendOrdIdx < ledger.OpenOrderCount)
        {
            const Trade::PaperOrder ao = ledger.OpenOrders[(u32)pendingAmendOrdIdx];
            const f64 newTrig = ao.IsTriggerOrder ? state->BlotterAmendTriggerPxDraft : 0.0;
            const f64 newPx = (ao.IsTriggerOrder && ao.OrdType == Trade::OrderType::Market) ? newTrig : state->BlotterAmendPxDraft;
            if (isDeckSat)
            {
                Trade::Satellite::SatelliteDeckCmd cmd = {};
                cmd.Kind = Trade::Satellite::SatelliteCmdKind::AmendOrder;
                cmd.U64Arg = ao.OrderId;
                cmd.F64Arg1 = newPx;
                cmd.F64Arg2 = newTrig;
                Trade::Satellite::PushClientDeckCommand(cmd);
                state->EditingAmendOrderId = 0;
            }
            else if (Trade::AmendSimOrder(&state->Engine, ao.OrderId, newPx, ao.TpPrice, ao.SlPrice, nowSec, newTrig))
            {
                state->EditingAmendOrderId = 0;
            }
        }
        if (pendingCancelOrdId != 0)
        {
            if (isDeckSat)
            {
                Trade::Satellite::SatelliteDeckCmd cmd = {};
                cmd.Kind = Trade::Satellite::SatelliteCmdKind::CancelOrder;
                cmd.U64Arg = pendingCancelOrdId;
                Trade::Satellite::PushClientDeckCommand(cmd);
            }
            else
                Trade::CancelSimOrder(&state->Engine, pendingCancelOrdId);
        }
        if (pendingFocusOrdInst >= 0)
        {
            if (isDeckSat)
            {
                Trade::Satellite::SatelliteDeckCmd cmd = {};
                cmd.Kind = Trade::Satellite::SatelliteCmdKind::SelectInstrument;
                cmd.U32Arg = (u32)pendingFocusOrdInst;
                Trade::Satellite::PushClientDeckCommand(cmd);
            }
            else
                SelectInstrumentByIndex(state, (u32)pendingFocusOrdInst);
        }
    }
} // namespace Trade::Panels
