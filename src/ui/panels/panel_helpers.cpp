#include "ui/panels/ui_state.h"
#include "ui/theme/endfield_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        bool IsAnyTextEntryFocused()
        {
            const UI::KeyboardFocusInfo focus = UI::GetKeyboardFocus();
            if (focus.State != UI::KeyboardFocusState::Active || !focus.TargetID.IsValid()) return false;
            return UI::GetElement(focus.TargetID) != nullptr;
        }
    } // namespace

    u64 NowSeconds()
    {
        return UI::GetFrameTimeUs() / 1000000ull;
    }

    u8 PriceDecimalsForTick(f64 tick)
    {
        if (tick >= 0.01) return 2;
        if (tick >= 0.001) return 3;
        if (tick >= 0.0001) return 4;
        if (tick >= 0.00001) return 5;
        return 6;
    }

    u8 QtyDecimalsForLot(f64 lot)
    {
        if (lot >= 1.0) return 0;
        if (lot >= 0.1) return 1;
        if (lot >= 0.01) return 2;
        if (lot >= 0.001) return 3;
        return 4;
    }

    bool ContainsSubstringIgnoreCase(const SChar* haystack, const SChar* needle)
    {
        if (!needle || needle[0] == u'\0') return true;
        if (!haystack || haystack[0] == u'\0') return false;
        for (u32 i = 0; haystack[i] != u'\0'; i++)
        {
            u32 j = 0;
            while (needle[j] != u'\0' && haystack[i + j] != u'\0')
            {
                u32 hc = (u32)haystack[i + j];
                u32 nc = (u32)needle[j];
                if (hc >= u'A' && hc <= u'Z') hc += (u'a' - u'A');
                if (nc >= u'A' && nc <= u'Z') nc += (u'a' - u'A');
                if (hc != nc) break;
                j++;
            }
            if (needle[j] == u'\0') return true;
        }
        return false;
    }

    void HandleGlobalChartShortcuts(AppState* state)
    {
        if (!state) return;
        if (state->Engine.Confirm.Active || UI::Modal::IsOpen(state->AiConfigModal)) return;
        if (IsAnyTextEntryFocused()) return;

        constexpr u16 c_blockMods = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
        bool escTriggered = false;
        bool spaceTriggered = false;
        for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
        {
            if ((evt->Modifiers & c_blockMods) != 0) continue;
            const bool isEscKey = (evt->Kind == UI::EventKind::Key || evt->Kind == UI::EventKind::Action) &&
                                  evt->KeyPhase == ::Input::KeyPhase::Press && evt->Key == ::Input::Keys::Escape;
            if (isEscKey)
            {
                if (state->ChartView.Draft.Active || state->WatchAddOpen || state->ChartView.ChartMaximized)
                {
                    escTriggered = true;
                    UI::ConsumeEvent(evt);
                }
                continue;
            }

            const bool isSpaceKeyOrAction = (evt->Kind == UI::EventKind::Key || evt->Kind == UI::EventKind::Action) &&
                                            evt->KeyPhase == ::Input::KeyPhase::Press &&
                                            (evt->Key == ::Input::Keys::Space || evt->Key == ::Input::Keys::Character(u' '));
            const bool isSpaceText = (evt->Kind == UI::EventKind::Text && evt->CodePoint == u' ');
            if (isSpaceKeyOrAction || isSpaceText)
            {
                spaceTriggered = true;
                UI::ConsumeEvent(evt);
            }
        }

        if (escTriggered)
        {
            if (state->ChartView.Draft.Active)
                Trade::Charts::DismissChartOrder(&state->ChartView);
            else if (state->WatchAddOpen)
                state->WatchAddOpen = false;
            else if (state->ChartView.ChartMaximized)
                state->ChartView.ChartMaximized = false;
        }

        if (spaceTriggered)
        {
            Trade::Charts::OpenChartOrderFromSpaceKey(&state->Engine, &state->ChartView);
            UI::ClearKeyboardFocus();
        }
    }

    void SyncTicketToInstrument(AppState* state, u32 instIdx)
    {
        if (!state || instIdx >= state->Engine.InstrumentCount) return;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];
        state->TicketBoundInst = instIdx;
        state->TicketPrice = spec.LastPrice;
        const f64 rawQty = 1000.0 / (spec.LastPrice > 0.0 ? spec.LastPrice : 100.0);
        state->TicketQty = Trade::SnapQtyToLot(rawQty, spec.LotSize);
        if (spec.Type == Trade::InstType::Spot)
            state->TicketLeverage = 1.0;
        else if (state->TicketLeverage < 1.0)
            state->TicketLeverage = 3.0;
        state->TicketTp = 0.0;
        state->TicketSl = 0.0;
    }

    f64 ComputePercentOrderQty(const AppState* state, const Trade::InstrumentSpec& spec, Trade::OrderSide side, f64 refPrice, f64 leverage,
                               f64 fraction)
    {
        if (!state || refPrice <= 0.0) return spec.LotSize > 0.0 ? spec.LotSize : 0.001;
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

        if (spec.Type == Trade::InstType::Spot && side == Trade::OrderSide::Sell)
        {
            f64 held = 0.0;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (ledger.Positions[i].Type == Trade::InstType::Spot && SStr_Compare(ledger.Positions[i].InstId, spec.InstId) == 0)
                    held += ledger.Positions[i].Quantity;
            }
            const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0001;
            f64 q = floor((held * fraction) / lot) * lot;
            if (q < lot && held >= lot) q = lot;
            return q > 0.0 ? q : lot;
        }

        const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : (leverage > 1.0 ? leverage : 1.0);
        const f64 usableUsdt = (ledger.CashUsdt > 0.0 ? ledger.CashUsdt : 0.0) * fraction * 0.9975;
        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
        f64 qty = floor(((usableUsdt * lev) / refPrice) / lot) * lot;
        if (qty < lot) qty = lot;
        return qty;
    }

    void ApplyQuickPercentSize(AppState* state, f64 fraction)
    {
        if (!state) return;
        const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
        const f64 px = (state->TicketType == Trade::OrderType::Limit && state->TicketPrice > 0.0) ? state->TicketPrice : spec.LastPrice;
        if (px <= 0.0) return;
        state->TicketQty = ComputePercentOrderQty(state, spec, state->TicketSide, px, state->TicketLeverage, fraction);
    }

    void LoadAiSignalIntoTicket(AppState* state, const Trade::AiSignalCard& sig)
    {
        if (!state) return;
        const i32 idx = Trade::FindInstrumentIndex(&state->Engine, sig.InstId);
        if (idx >= 0)
        {
            state->Engine.SelectedInstrument = (u32)idx;
            state->TicketBoundInst = (u32)idx;
        }
        state->TicketSide = sig.Side;
        state->TicketType = sig.OrdType;
        state->TicketPrice = sig.EntryPrice;
        state->TicketQty = sig.Quantity;
        state->TicketLeverage = sig.Type == Trade::InstType::Spot ? 1.0 : sig.Leverage;
        state->TicketTp = sig.TpPrice;
        state->TicketSl = sig.SlPrice;
        state->TicketReduceOnly = false;
    }

    // Tactile Endfield x taste-skill chamfered pill button (Signal Yellow bottom bar for mode/tab, Cyan for overlay)
    bool BuildToolbarPill(const SChar* id, const SChar* label, bool active, bool overlayAccent, u16 heightPx, u16 padX, u8 fontSize)
    {
        UI::ElementRenderFn bgFn = Endfield::RenderToolbarPillBg;
        Color textCol = Endfield::SecondaryText();
        if (active)
        {
            bgFn = overlayAccent ? Endfield::RenderActiveOverlayBtnBg : Endfield::RenderActiveModeBtnBg;
            textCol = overlayAccent ? Endfield::CyanInk() : Endfield::TitleText();
        }

        UI::BeginButton(id, UI::ButtonOptions{}
                                .FlexShrink(0)
                                .Height(UI::SizePixels(heightPx))
                                .Padding(UI::Padding(0, padX))
                                .JustifyContent(UI::JustifyContent::Center)
                                .AlignItems(UI::AlignItems::Center)
                                .KeyboardFocusable(false)
                                .PixelSnapping(false)
                                .SuppressInteractionOverlays()
                                .RenderBackground(bgFn));
        {
            UI::TextOptions txtOpts{};
            txtOpts.FontSize(fontSize).FontFamily(Endfield::FontForText(label, false)).FontColor(textCol).TextWrap(UI::TextWrap::NoWrap);
            if (active) txtOpts.Bold();
            UI::Text(S("lbl"), Trade::FrameText(label), txtOpts);
        }
        return UI::EndButton().Activated();
    }
} // namespace Trade::Panels
