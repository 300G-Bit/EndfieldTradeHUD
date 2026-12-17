#include "loopui/loopui.h"
#include "ui/theme/endfield_theme.h"
#include "ui/theme/theme_internal.h"
#include <cmath>

namespace Endfield
{
    namespace
    {
        struct HeaderRulePayload
        {
            u64 RuleElementId;
            SChar Counter[32];
        };
        static_assert(__is_trivially_destructible(HeaderRulePayload));

        constexpr u32 kMaxRulePayloads = 32;
        HeaderRulePayload g_rulePayloads[kMaxRulePayloads] = {};
        u32 g_rulePayloadCursor = 0;

        void RenderTechnicalRuleFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w <= 20 || h <= 0) return;

            const bool dark = IsDark();
            const Color lineCol = dark ? Color(255, 255, 255, 44) : Color(18, 18, 18, 46);
            const Color tickCol = dark ? Color(255, 255, 255, 78) : Color(18, 18, 18, 82);
            const i32 midY = r.Top + h / 2;

            // 1px full-width baseline rule
            Renderer::FillRect({r.Left, midY, r.Right, midY + 1}, lineCol);

            // 56x3 Signal Yellow lead bar (EndfieldHUD HUDModuleHeader)
            const i32 leadW = w < 96 ? (w / 3) : 56;
            const Color leadCol = dark ? Tokens::Yellow : Tokens::YellowLow;
            Renderer::FillRect({r.Left, midY - 1, r.Left + leadW, midY + 2}, leadCol);

            // Match deterministic rule payload by retained ElementID value
            const SChar* counter = S("");
            for (u32 k = 0; k < kMaxRulePayloads; ++k)
            {
                if (g_rulePayloads[k].RuleElementId == el->ID.Value)
                {
                    counter = g_rulePayloads[k].Counter;
                    break;
                }
            }

            i32 ladderRight = r.Right - 4;
            if (counter && counter[0] != u'\0')
            {
                const Font::Family counterFont = FontForText(counter, true);
                const SString sCounter = SString_FromCStr(UI::GetArena(), counter);
                const Renderer::FontSpec counterSpec = {counterFont, 10, Renderer::FontStyle_Bold, Renderer::FontWeight::Default,
                                                        Renderer::FontFeature_TabularNums};
                const Size16 sz = Renderer::MeasureString(sCounter, counterSpec);
                const i32 plateW = (i32)sz.Width + 14;
                const Rect32 plateRect = {r.Right - plateW, r.Top, r.Right, r.Bottom};
                Renderer::FillRect(plateRect, Tokens::CounterBg);
                Renderer::DrawRect(plateRect, Color(0x30333A), 1);
                Renderer::DrawString(sCounter, plateRect, Tokens::Yellow, counterSpec, Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                ladderRight = plateRect.Left - 8;
            }

            // 1px vertical tick ladder (pitch 9px, 8 crisp calibration ticks)
            const i32 ladderW = 63;
            const i32 ladderLeft = ladderRight - ladderW;
            if (ladderLeft > r.Left + leadW + 14)
            {
                for (i32 x = ladderLeft; x <= ladderRight; x += 9)
                {
                    Renderer::FillRect({x, midY - 3, x + 1, midY + 4}, tickCol);
                }
            }
        }

        void RenderHatchTailFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const Color c = IsDark() ? Color(255, 255, 255, 38) : Color(18, 18, 18, 38);
            DrawDiagonalHatch(r, c, 4.5f);
        }

        void RenderStatPlateAccentFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Detail::Clamp01(el->State.SampleHotT());
            const i32 len = 9 + (i32)roundf(hot * 2.0f);
            DrawLCorner(r, AccentInk(), len, false);

            // Subtle 2px focal spine bar on the primary equity KPI plate
            const i32 insetY = (i32)roundf(10.0f - hot * 3.0f);
            if (r.Bottom - r.Top > insetY * 2 + 6)
            {
                Renderer::FillRect({r.Left, r.Top + insetY, r.Left + 2, r.Bottom - insetY}, AccentInk());
            }
        }

        void RenderStatPlateNormalFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Detail::Clamp01(el->State.SampleHotT());
            const Color restCol = IsDark() ? Color(0x6C6F75) : Color(0x767772);
            const Color cornerCol = Color::Lerp(restCol, AccentInk(), hot * 0.65f);
            const i32 len = 8 + (i32)roundf(hot * 2.0f);
            DrawLCorner(r, cornerCol, len, false);
        }
    } // namespace

    void RenderPrimaryYellowBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = Color::Lerp(Tokens::YellowHigh, Color(0xFFFF96), hot * 0.45f);
        Color bot = Color::Lerp(Tokens::YellowLow, Tokens::Yellow, hot * 0.40f);
        u8 specAlpha = (u8)(196.0f + hot * 44.0f);

        if (act > 0.02f)
        {
            top = Color::Lerp(top, Tokens::YellowLow, act * 0.85f);
            bot = Color::Lerp(bot, Color(0xC6AE0D), act * 0.85f);
            specAlpha = (u8)((f32)specAlpha * (1.0f - act * 0.70f));
        }

        Detail::DrawChamferPlateInternal(r, top, bot, Tokens::NearBlack, 9.0f, Color(255, 255, 255, specAlpha));

        // Tactile press top inner damping line
        if (act > 0.15f && r.Right - r.Left > 14)
        {
            const u8 pressAlpha = (u8)roundf(act * 52.0f);
            Renderer::FillRect({r.Left + 1, r.Top + 1, r.Right - 10, r.Top + 2}, Color(17, 17, 17, pressAlpha));
        }

        // EndfieldHUD primary button signature: 4x4 #111111 registration pixel near bottom-left (+1px micro-step on hover)
        if (r.Right - r.Left > 20 && r.Bottom - r.Top > 16)
        {
            const i32 notchX = r.Left + 4 + (hot > 0.45f ? 1 : 0);
            Renderer::FillRect({notchX, r.Bottom - 8, notchX + 4, r.Bottom - 4}, Tokens::NearBlack);
        }
    }

    void RenderToolbarPillBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        const Color restFill = dark ? Color(255, 255, 255, 6) : Color(18, 18, 18, 6);
        const Color hoverFill = dark ? Color(0x25282E) : Color(0xEAEAE3);
        const Color pressFill = dark ? Color(0x1B1D22) : Color(0xDDDCD4);

        Color fill = Color::Lerp(restFill, hoverFill, hot);
        if (act > 0.01f) fill = Color::Lerp(fill, pressFill, act);

        const Color restBorder = dark ? Color(255, 255, 255, 16) : Color(18, 18, 18, 22);
        const Color hoverBorder = StrongRingColor();
        const Color border = Color::Lerp(restBorder, hoverBorder, hot);
        const Color spec = hot > 0.05f
                               ? (dark ? Color(255, 255, 255, (u8)roundf(hot * 18.0f)) : Color(255, 255, 255, (u8)roundf(hot * 180.0f)))
                               : Color(0, 0, 0, 0);

        Detail::DrawChamferPlateInternal(r, fill, fill, border, 5.0f, spec);
    }

    void RenderActiveModeBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = dark ? Color::Lerp(Color(0x272A31), Color(0x2F333B), hot) : Color::Lerp(Color(0xFFFFFF), Color(0xFFFFFF), hot);
        Color bot = dark ? Color::Lerp(Color(0x1E2026), Color(0x24272E), hot) : Color::Lerp(Color(0xECECE5), Color(0xE4E4DC), hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, bot, act * 0.55f);
        }

        const Color border = dark ? Color(0x464A54) : Color(0x9E9D95);
        const Color spec = dark ? Color(255, 255, 255, 24) : Color(255, 255, 255, 235);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 5.0f, spec);

        // Crisp 2px Signal Yellow bottom focal bar (preserves 80%+ greyscale restraint while reading active instantly)
        const i32 insetX = (i32)roundf(4.0f - hot * 2.0f);
        if (r.Right - r.Left > insetX * 2 + 4 && r.Bottom - r.Top > 6)
        {
            const Color barCol = dark ? Tokens::Yellow : Tokens::YellowLow;
            Renderer::FillRect({r.Left + insetX, r.Bottom - 2, r.Right - insetX, r.Bottom}, barCol);
        }
    }

    void RenderActiveOverlayBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = dark ? Color::Lerp(Color(0x212830), Color(0x27303A), hot) : Color::Lerp(Color(0xF5FAFD), Color(0xFFFFFF), hot);
        Color bot = dark ? Color::Lerp(Color(0x181E24), Color(0x1E252D), hot) : Color::Lerp(Color(0xE6F0F6), Color(0xDCEAF3), hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, bot, act * 0.5f);
        }

        const Color border = dark ? Color(0x2D526B) : Color(0x83B2D0);
        const Color spec = dark ? Color(255, 255, 255, 20) : Color(255, 255, 255, 220);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 5.0f, spec);

        const i32 insetX = (i32)roundf(4.0f - hot * 2.0f);
        if (r.Right - r.Left > insetX * 2 + 4 && r.Bottom - r.Top > 6)
        {
            Renderer::FillRect({r.Left + insetX, r.Bottom - 2, r.Right - insetX, r.Bottom}, CyanInk());
        }
    }

    void RenderWatchlistRowBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = dark ? Color::Lerp(Tokens::DarkWell, Color(0x1E2025), hot) : Color::Lerp(Tokens::LightWell, Color(0xF9F9F5), hot);
        Color bot = dark ? Color::Lerp(Tokens::DarkWell, Color(0x191B1F), hot) : Color::Lerp(Tokens::LightWell, Color(0xF1F1EB), hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, WellBg(), act * 0.6f);
        }

        const Color border = Color::Lerp(SubtleRingColor(), RingColor(), hot);
        const Color spec = hot > 0.05f
                               ? (dark ? Color(255, 255, 255, (u8)roundf(hot * 16.0f)) : Color(255, 255, 255, (u8)roundf(hot * 190.0f)))
                               : Color(0, 0, 0, 0);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 6.0f, spec);

        if (hot > 0.04f && r.Bottom - r.Top > 12)
        {
            const u8 spineA = (u8)roundf(hot * 170.0f);
            const Color spineCol = dark ? Color(142, 145, 150, spineA) : Color(89, 90, 86, spineA);
            Renderer::FillRect({r.Left, r.Top + 5, r.Left + 2, r.Bottom - 5}, spineCol);
        }
    }

    void RenderWatchlistActiveRowBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());

        // Crisp elevated neutral surface (zero muddy olive veil) + razor 3px Signal Yellow spine
        const Color top =
            dark ? Color::Lerp(Color(0x23252B), Color(0x292C33), hot * 0.6f) : Color::Lerp(Color(0xFFFFFF), Color(0xFFFFFF), hot * 0.6f);
        const Color bot =
            dark ? Color::Lerp(Color(0x1B1D22), Color(0x202228), hot * 0.6f) : Color::Lerp(Color(0xF0F0E9), Color(0xEAEAE2), hot * 0.6f);
        const Color border = dark ? Color(0x434750) : Color(0xA6A59D);
        const Color spec = dark ? Color(255, 255, 255, 22) : Color(255, 255, 255, 235);

        Detail::DrawChamferPlateInternal(r, top, bot, border, 6.0f, spec);

        if (r.Bottom - r.Top > 6)
        {
            const Color spine = dark ? Tokens::Yellow : Tokens::YellowLow;
            Renderer::FillRect({r.Left, r.Top + 2, r.Left + 3, r.Bottom - 2}, spine);
        }
    }

    void BuildSectionHeader(const SChar* id, const SChar* breadcrumb, const SChar* title, const SChar* subtitle, const SChar* counterText)
    {
        UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(3));
        {
            // Breadcrumb row + -45deg hatch tail
            UI::BeginContainer(S("crumb_row"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Row()
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                   .Gap(6));
            {
                UI::Text(S("crumb"), SString_FromCStr(UI::GetArena(), breadcrumb),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(10)
                             .FontFamily(FontForText(breadcrumb, true))
                             .FontColor(SteelText())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::MakeElement(S("hatch"), UI::ElementOptions{}
                                                .FlexShrink(0)
                                                .Width(UI::SizePixels(38))
                                                .Height(UI::SizePixels(7))
                                                .RenderForeground(RenderHatchTailFg));
            }
            UI::EndContainer();

            // Title + Subtitle row (CJK-safe line boxes via FontForText)
            UI::BeginContainer(S("title_row"),
                               UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Baseline).Gap(8));
            {
                UI::Text(S("title"), SString_FromCStr(UI::GetArena(), title),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(15)
                             .Bold()
                             .FontFamily(FontForText(title, false))
                             .FontColor(TitleText())
                             .TextWrap(UI::TextWrap::NoWrap));
                if (subtitle && subtitle[0] != u'\0')
                {
                    UI::Text(S("sub"), SString_FromCStr(UI::GetArena(), subtitle),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(11)
                                 .FontFamily(FontForText(subtitle, true))
                                 .FontColor(SteelText())
                                 .TabularNums(true)
                                 .TextWrap(UI::TextWrap::NoWrap)
                                 .TextOverflow(Renderer::TextOverflow::Ellipsis));
                }
            }
            UI::EndContainer();

            // Technical Rule with 56x3 Yellow Lead + Tick Ladder + 16px CJK-safe Counter Plate
            UI::Element& ruleEl = UI::MakeElement(S("rule"), UI::ElementOptions{}
                                                                 .Width(UI::SizeFill())
                                                                 .Height(UI::SizePixels(16))
                                                                 .PixelSnapping(false)
                                                                 .RenderForeground(RenderTechnicalRuleFg));

            u32 slot = kMaxRulePayloads;
            for (u32 k = 0; k < kMaxRulePayloads; ++k)
            {
                if (g_rulePayloads[k].RuleElementId == ruleEl.ID.Value)
                {
                    slot = k;
                    break;
                }
            }
            if (slot == kMaxRulePayloads)
            {
                slot = g_rulePayloadCursor++ & (kMaxRulePayloads - 1u);
                g_rulePayloads[slot].RuleElementId = ruleEl.ID.Value;
            }
            SStr_Copy(g_rulePayloads[slot].Counter, counterText ? counterText : S(""));
        }
        UI::EndContainer();
    }

    void BuildStatPlate(const SChar* id, const SChar* label, const SChar* valueText, Color valueColor, const SChar* subText, Color subColor,
                        bool highlightCorner)
    {
        // Compact 56px row height aligns 1:1 with BuildEquitySparkline; Padding(4,10,4,11) yields 48px inner vertical budget
        // which cleanly accommodates Noto Sans SC CJK line boxes (13 + 21 + 13 = 47px) with zero clipping.
        UI::BeginContainer(id, UI::ElementOptions{}
                                   .FlexGrow(1)
                                   .MinWidth(UI::SizePixels(140))
                                   .Height(UI::SizePixels(56))
                                   .Column()
                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                   .Padding(UI::Padding(4, 10, 4, 11))
                                   .Hoverable()
                                   .SuppressInteractionOverlays()
                                   .PixelSnapping(false)
                                   .RenderBackground(RenderStatPlateBg)
                                   .RenderForeground(highlightCorner ? RenderStatPlateAccentFg : RenderStatPlateNormalFg));
        {
            UI::Text(S("lbl"), SString_FromCStr(UI::GetArena(), label),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(9)
                         .FontFamily(FontForText(label, true))
                         .FontColor(SteelText())
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

            UI::Text(S("val"), SString_FromCStr(UI::GetArena(), valueText),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(16)
                         .Bold()
                         .FontFamily(FontForText(valueText, false))
                         .FontColor(valueColor)
                         .TabularNums(true)
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

            UI::Text(S("sub"), SString_FromCStr(UI::GetArena(), subText),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(9)
                         .FontFamily(FontForText(subText, true))
                         .FontColor(subColor)
                         .TabularNums(true)
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
        }
        UI::EndContainer();
    }
} // namespace Endfield
