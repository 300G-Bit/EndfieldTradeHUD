#include "loopui/loopui.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/theme/theme_internal.h"
#include <cmath>

namespace Obsidian
{
    namespace
    {
        struct HeaderRulePayload
        {
            u64 RuleElementId;
            SChar Counter[32];
        };
        static_assert(__is_trivially_destructible(HeaderRulePayload));

        struct WireframeEmptyPayload
        {
            u64 ElementId;
            SChar Chip[96];
        };
        static_assert(__is_trivially_destructible(WireframeEmptyPayload));

        constexpr u32 kMaxRulePayloads = 32;
        HeaderRulePayload g_rulePayloads[kMaxRulePayloads] = {};
        u32 g_rulePayloadCursor = 0;

        constexpr u32 kMaxEmptyPayloads = 16;
        WireframeEmptyPayload g_emptyPayloads[kMaxEmptyPayloads] = {};
        u32 g_emptyPayloadCursor = 0;

        void RenderTickLadderFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w < 9 || h < 4) return;

            for (i32 x = r.Left, idx = 0; x < r.Right; x += 9, idx++)
            {
                const bool major = (idx % 5 == 0);
                const i32 tickH = major ? (h < 9 ? h : 9) : (h < 5 ? h : 5);
                const Color col = major ? Color(255, 250, 0, 145) : Color(164, 172, 168, 92);
                Renderer::FillRect({x, r.Bottom - tickH, x + 1, r.Bottom}, col);
            }
        }

        void RenderTechnicalRuleFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w <= 20 || h <= 0) return;

            const bool dark = IsDark();
            const Color lineCol = RingColor();
            const Color tickCol = dark ? Color(255, 255, 255, 78) : Color(18, 18, 18, 82);
            const i32 midY = r.Top + h / 2;

            Renderer::FillRect({r.Left, midY, r.Right, midY + 1}, lineCol);

            // 56x3 Signal Yellow lead bar with 1px #101210 containment in both polarities
            const i32 leadW = w < 96 ? (w / 3) : 56;
            const Rect32 leadR = {r.Left, midY - 1, r.Left + leadW, midY + 2};
            Renderer::FillRect(leadR, Tokens::Yellow);
            if (!dark)
            {
                Renderer::DrawRect({leadR.Left, leadR.Top - 1, leadR.Right, leadR.Bottom + 1}, Tokens::NearBlack, 1);
            }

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
                                                        (u8)(Renderer::FontFeature_TabularNums | Renderer::FontFeature_SlashedZero)};
                const Size16 sz = Renderer::MeasureString(sCounter, counterSpec);
                const i32 plateW = (i32)sz.Width + 14;
                const Rect32 plateRect = {r.Right - plateW, r.Top, r.Right, r.Bottom};
                Renderer::FillRect(plateRect, Tokens::ObsidianBezel);
                Renderer::DrawRect(plateRect, Tokens::NearBlack, 1);
                Renderer::DrawString(sCounter, plateRect, Tokens::Yellow, counterSpec, Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                ladderRight = plateRect.Left - 8;
            }

            const i32 ladderW = 54;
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
            const Color c = IsDark() ? Color(160, 168, 164, 42) : Color(40, 44, 42, 36);
            DrawDiagonalHatch(r, c, 4.5f);
            Renderer::DrawRect(r, RingColor(), 1);
        }

        void RenderWireframeEmptyElementBg(UI::Element* el)
        {
            const SChar* chip = S("");
            for (u32 k = 0; k < kMaxEmptyPayloads; ++k)
            {
                if (g_emptyPayloads[k].ElementId == el->ID.Value)
                {
                    chip = g_emptyPayloads[k].Chip;
                    break;
                }
            }
            DrawHatchedWireframeEmpty(el->Geometry.BorderRect, chip);
        }

        void RenderStatPlateAccentFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
            const i32 len = 8 + (i32)roundf(hot * 2.0f);
            DrawLCorner(r, AccentInk(), len, false);

            const i32 insetY = (i32)roundf(9.0f - hot * 3.0f);
            if (r.Bottom - r.Top > insetY * 2 + 6)
            {
                Renderer::FillRect({r.Left, r.Top + insetY, r.Left + 3, r.Bottom - insetY}, Tokens::Yellow);
            }
        }

        void RenderStatPlateNormalFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
            const Color restCol = IsDark() ? Color(0x646A67) : Color(0x6E7370);
            const Color cornerCol = Color::Lerp(restCol, AccentInk(), hot * 0.65f);
            const i32 len = 7 + (i32)roundf(hot * 2.0f);
            DrawLCorner(r, cornerCol, len, false);
        }
    } // namespace

    void RenderNotchedPrimaryCtaBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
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

        Detail::DrawChamferPlateInternal(r, top, bot, Tokens::NearBlack, 8.0f, Color(255, 255, 255, specAlpha));

        if (act > 0.15f && r.Right - r.Left > 14)
        {
            const u8 pressAlpha = (u8)roundf(act * 52.0f);
            Renderer::FillRect({r.Left + 1, r.Top + 1, r.Right - 9, r.Top + 2}, Color(16, 18, 16, pressAlpha));
        }

        // Signature 4x4 #101210 bottom-left registration pixel notch
        if (r.Right - r.Left > 20 && r.Bottom - r.Top > 16)
        {
            const i32 notchX = r.Left + 4 + (hot > 0.45f ? 1 : 0);
            Renderer::FillRect({notchX, r.Bottom - 8, notchX + 4, r.Bottom - 4}, Tokens::NearBlack);
        }
    }

    void RenderPrimaryYellowBtnBg(UI::Element* el)
    {
        RenderNotchedPrimaryCtaBg(el);
    }

    void RenderHudFieldFrameBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        if (r.Right - r.Left <= 4 || r.Bottom - r.Top <= 4) return;

        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        bool focused = Detail::Clamp01(el->State.SampleFocusT()) > 0.15f || el->State.IsKeyboardHot() || el->State.IsKeyboardActive();
        for (const UI::Element* child = UI::FirstChildOf(el); child != nullptr && !focused; child = UI::NextSiblingOf(child))
        {
            if (Detail::Clamp01(child->State.SampleFocusT()) > 0.15f || child->State.IsKeyboardHot() || child->State.IsKeyboardActive())
                focused = true;
        }

        Renderer::FillRect(r, SunkenBg());
        const Color ring = focused ? (dark ? Tokens::Yellow : Tokens::NearBlack) : Color::Lerp(RingColor(), StrongRingColor(), hot);
        Renderer::DrawRect(r, ring, 1);

        const Color spineCol = (focused || hot > 0.35f) ? Tokens::Yellow : RingColor();
        Renderer::FillRect({r.Left + 1, r.Top + 1, r.Left + 4, r.Bottom - 1}, spineCol);
    }

    void RenderToolbarPillBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        const Color restFill = dark ? Color(255, 255, 255, 6) : Color(16, 18, 16, 6);
        const Color hoverFill = dark ? Color(0x222625) : Color(0xE0E2E2);
        const Color pressFill = dark ? Color(0x181B1A) : Color(0xD4D7D7);

        Color fill = Color::Lerp(restFill, hoverFill, hot);
        if (act > 0.01f) fill = Color::Lerp(fill, pressFill, act);

        const Color restBorder = dark ? Color(155, 160, 158, 40) : Color(16, 18, 16, 30);
        const Color border = Color::Lerp(restBorder, StrongRingColor(), hot);
        Detail::DrawChamferPlateInternal(r, fill, fill, border, 4.0f, Color(0, 0, 0, 0));
    }

    void RenderToolbarPillAnimatedBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());
        f32 activeT = 0.0f;
        bool isActive = false;
        bool overlayAccent = false;
        bool darkBezel = false;
        if (!Detail::QueryPillVisual(el->ID.Value, &activeT, &isActive, &overlayAccent, &darkBezel))
        {
            activeT = isActive ? 1.0f : 0.0f;
        }
        activeT = Detail::Clamp01(activeT);

        const Color idleFill = dark ? Color(255, 255, 255, 6) : Color(16, 18, 16, 6);
        const Color idleHover = dark ? Color(0x222625) : Color(0xE0E2E2);
        const Color idlePress = dark ? Color(0x181B1A) : Color(0xD4D7D7);
        Color idleCol = Color::Lerp(idleFill, idleHover, hot);
        if (act > 0.01f) idleCol = Color::Lerp(idleCol, idlePress, act);
        const Color idleBorder = Color::Lerp(dark ? Color(155, 160, 158, 40) : Color(16, 18, 16, 30), StrongRingColor(), hot);

        if (activeT <= 0.005f)
        {
            Detail::DrawChamferPlateInternal(r, idleCol, idleCol, idleBorder, 4.0f, Color(0, 0, 0, 0));
            return;
        }

        Color actTop =
            overlayAccent ? (dark ? Color::Lerp(Color(0x1E2627), Color(0x253032), hot) : Color::Lerp(Color(0xE3EEEE), Color(0xEAF4F4), hot))
                          : (dark ? Color::Lerp(Tokens::PlateHigh, Color(0xEFF0EC), hot * 0.45f)
                                  : Color::Lerp(Tokens::BraunPlateTop, Color(0x272B29), hot * 0.45f));
        Color actBot =
            overlayAccent ? (dark ? Color::Lerp(Color(0x161D1E), Color(0x1C2526), hot) : Color::Lerp(Color(0xD7E6E7), Color(0xCFE0E1), hot))
                          : (dark ? Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.45f)
                                  : Color::Lerp(Tokens::BraunPlateBot, Color(0x1D201F), hot * 0.45f));
        if (act > 0.01f) actTop = Color::Lerp(actTop, actBot, act * 0.55f);

        const Color actBorder = overlayAccent ? CyanBorder() : (dark ? Tokens::PlateBorder : Tokens::BraunPlateBorder);
        const Color actSpec = overlayAccent ? (dark ? Color(255, 255, 255, 18) : Color(255, 255, 255, 175))
                                            : (dark ? Color(255, 255, 255, 200) : Color(255, 255, 255, 20));
        const Color top = Color::Lerp(idleCol, actTop, activeT);
        const Color bot = Color::Lerp(idleCol, actBot, activeT);
        const Color border = Color::Lerp(idleBorder, actBorder, activeT);
        const Color spec = actSpec.WithOpacity(((f32)actSpec.A / 255.0f) * activeT);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 4.5f, spec);

        if (r.Right - r.Left > 6 && r.Bottom - r.Top > 6)
        {
            const f32 innerW = (f32)(r.Right - r.Left - 2);
            const f32 barW = innerW * activeT;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const i32 bx0 = (i32)roundf(cx - barW * 0.5f);
            const i32 bx1 = (i32)roundf(cx + barW * 0.5f);
            if (bx1 > bx0)
            {
                const Color accentBar = overlayAccent ? CyanInk() : Tokens::Yellow;
                Renderer::FillRect({bx0, r.Bottom - 2, bx1, r.Bottom}, accentBar.WithOpacity(0.35f + 0.65f * activeT));
            }
        }
    }

    void RenderBezelPillAnimatedBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());
        f32 activeT = 0.0f;
        bool isActive = false;
        bool overlayAccent = false;
        bool darkBezel = true;
        if (!Detail::QueryPillVisual(el->ID.Value, &activeT, &isActive, &overlayAccent, &darkBezel))
        {
            activeT = isActive ? 1.0f : 0.0f;
        }
        activeT = Detail::Clamp01(activeT);

        Color idleFill = Color::Lerp(Color(255, 255, 255, 10), Color(0x262B29), hot);
        if (act > 0.01f) idleFill = Color::Lerp(idleFill, Color(0x121514), act);
        const Color idleBorder = Color::Lerp(Color(165, 172, 168, 52), Color(0x565E5A), hot);

        if (activeT <= 0.005f)
        {
            Detail::DrawChamferPlateInternal(r, idleFill, idleFill, idleBorder, 3.5f, Color(0, 0, 0, 0));
            return;
        }

        const Color actTop = overlayAccent ? Color::Lerp(Color(0x1D282A), Color(0x253436), hot)
                                           : Color::Lerp(Tokens::PlateHigh, Color(0xEFF0EC), hot * 0.45f);
        const Color actBot = overlayAccent ? Color::Lerp(Color(0x141D1E), Color(0x1B2628), hot)
                                           : Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.45f);
        const Color actBorder = overlayAccent ? Tokens::Cyan.WithOpacity(0.72f) : Tokens::PlateBorder;
        const Color spec = overlayAccent ? Color(0, 0, 0, 0) : Color(255, 255, 255, (u8)(200.0f * activeT));
        Detail::DrawChamferPlateInternal(r, Color::Lerp(idleFill, actTop, activeT), Color::Lerp(idleFill, actBot, activeT),
                                         Color::Lerp(idleBorder, actBorder, activeT), 3.5f, spec);

        if (r.Right - r.Left > 6 && r.Bottom - r.Top > 5)
        {
            const f32 innerW = (f32)(r.Right - r.Left - 2);
            const f32 barW = innerW * activeT;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const i32 bx0 = (i32)roundf(cx - barW * 0.5f);
            const i32 bx1 = (i32)roundf(cx + barW * 0.5f);
            if (bx1 > bx0)
            {
                const Color barCol = overlayAccent ? Tokens::Cyan : Tokens::Yellow;
                Renderer::FillRect({bx0, r.Bottom - 2, bx1, r.Bottom}, barCol.WithOpacity(0.35f + 0.65f * activeT));
            }
        }
    }

    void RenderAnodizedMineralRowBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        // Dark mode: #E4E5E0->#D3D4CF Anodized Mineral Plate | Light mode Braun flip: #1E2120->#141615 Obsidian Plate
        Color top = dark ? Color::Lerp(Tokens::PlateHigh, Color(0xEFF0EC), hot * 0.45f)
                         : Color::Lerp(Tokens::BraunPlateTop, Color(0x262A28), hot * 0.45f);
        Color bot = dark ? Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.45f)
                         : Color::Lerp(Tokens::BraunPlateBot, Color(0x1C201E), hot * 0.45f);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, bot, act * 0.55f);
        }

        const Color border = dark ? Tokens::PlateBorder : Tokens::BraunPlateBorder;
        const Color spec = dark ? Color(255, 255, 255, 210) : Color(255, 255, 255, 22);
        const f32 cut = (r.Bottom - r.Top) >= 28 ? 8.0f : 5.0f;
        Detail::DrawChamferPlateInternal(r, top, bot, border, cut, spec);

        // 3px Signal Yellow active spine
        if (r.Bottom - r.Top > 6)
        {
            Renderer::FillRect({r.Left + 1, r.Top + 1, r.Left + 4, r.Bottom - 1}, Tokens::Yellow);
        }

        // Outset 6-rect corner selection brackets
        const Color bracketCol = dark ? Tokens::Yellow : Tokens::NearBlack;
        Detail::DrawOutsetSelectionBrackets(r, bracketCol, (r.Bottom - r.Top) >= 28 ? 2 : 1, (r.Bottom - r.Top) >= 28 ? 6 : 4);
    }

    void RenderActiveModeBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        // Physical Anodized Mineral Cell Plate (#E4E5E0->#D3D4CF dark / #1E2120->#141615 Braun light flip) + 2px #FFFA00 bottom bar
        Color top = dark ? Color::Lerp(Tokens::PlateHigh, Color(0xEFF0EC), hot * 0.45f)
                         : Color::Lerp(Tokens::BraunPlateTop, Color(0x272B29), hot * 0.45f);
        Color bot = dark ? Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.45f)
                         : Color::Lerp(Tokens::BraunPlateBot, Color(0x1D201F), hot * 0.45f);
        if (act > 0.01f) top = Color::Lerp(top, bot, act * 0.55f);

        const Color border = dark ? Tokens::PlateBorder : Tokens::BraunPlateBorder;
        const Color spec = dark ? Color(255, 255, 255, 200) : Color(255, 255, 255, 20);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 4.5f, spec);

        if (r.Right - r.Left > 6 && r.Bottom - r.Top > 6)
        {
            Renderer::FillRect({r.Left + 1, r.Bottom - 2, r.Right - 1, r.Bottom}, Tokens::Yellow);
        }
    }

    void RenderActiveOverlayBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = dark ? Color::Lerp(Color(0x1E2627), Color(0x253032), hot) : Color::Lerp(Color(0xE3EEEE), Color(0xEAF4F4), hot);
        Color bot = dark ? Color::Lerp(Color(0x161D1E), Color(0x1C2526), hot) : Color::Lerp(Color(0xD7E6E7), Color(0xCFE0E1), hot);
        if (act > 0.01f) top = Color::Lerp(top, bot, act * 0.5f);

        const Color border = CyanBorder();
        const Color spec = dark ? Color(255, 255, 255, 18) : Color(255, 255, 255, 175);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 4.5f, spec);

        if (r.Right - r.Left > 6 && r.Bottom - r.Top > 6)
        {
            Renderer::FillRect({r.Left + 1, r.Bottom - 2, r.Right - 1, r.Bottom}, CyanInk());
        }
    }

    void RenderWatchlistRowBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = dark ? Color::Lerp(Color(0x151817), Color(0x1D2120), hot) : Color::Lerp(Color(0xEAEBEB), Color(0xF3F4F4), hot);
        Color bot = dark ? Color::Lerp(Color(0x121413), Color(0x181B1A), hot) : Color::Lerp(Color(0xE1E3E3), Color(0xEAECEC), hot);
        if (act > 0.01f) top = Color::Lerp(top, WellBg(), act * 0.6f);

        const Color border = Color::Lerp(SubtleRingColor(), RingColor(), hot);
        Detail::DrawChamferPlateInternal(r, top, bot, border, 7.0f, Color(0, 0, 0, 0));

        if (hot > 0.06f)
        {
            const u8 brA = (u8)roundf(hot * 165.0f);
            const Color brCol = dark ? Color(255, 250, 0, brA) : Color(16, 18, 16, brA);
            Detail::DrawOutsetSelectionBrackets(r, brCol, 2, 5);
        }
    }

    void RenderWatchlistActiveRowBg(UI::Element* el)
    {
        RenderAnodizedMineralRowBg(el);
    }

    void BuildMicroBezel(const SChar* id, const SChar* codeTitle, const SChar* counterTag, Color pipCol, bool showTickLadder)
    {
        UI::BeginContainer(id, UI::ElementOptions{}
                                   .Width(UI::SizeFill())
                                   .Height(UI::SizePixels(21))
                                   .FlexShrink(0)
                                   .Row()
                                   .AlignItems(UI::AlignItems::Center)
                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                   .Padding(UI::Padding(0, 0, 0, 8))
                                   .BackgroundColor(Tokens::ObsidianBezel)
                                   .Border(UI::Border(0, 0, 1, 0))
                                   .BorderColor(Tokens::NearBlack));
        {
            UI::BeginContainer(
                S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(7));
            {
                UI::MakeElement(
                    S("pip"),
                    UI::ElementOptions{}.FlexShrink(0).Width(UI::SizePixels(3)).Height(UI::SizePixels(8)).BackgroundColor(pipCol));
                UI::Text(S("code"), SString_FromCStr(UI::GetArena(), codeTitle ? codeTitle : S("")),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(HasCjk(codeTitle) ? 11 : 10)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .FontFamily(FontForText(codeTitle, true))
                             .FontColor(Color(0xF0F2F0))
                             .TabularNums(true)
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();

            UI::BeginContainer(S("rhs"),
                               UI::ElementOptions{}.FlexShrink(0).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(6));
            {
                if (showTickLadder)
                {
                    UI::MakeElement(
                        S("ticks"),
                        UI::ElementOptions{}.Width(UI::SizePixels(46)).Height(UI::SizePixels(10)).RenderForeground(RenderTickLadderFg));
                }
                if (counterTag && counterTag[0] != u'\0')
                {
                    UI::BeginContainer(S("cnt"), UI::ElementOptions{}
                                                     .Height(UI::SizeFill())
                                                     .Padding(UI::Padding(0, 7))
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .BackgroundColor(Tokens::ChartWellDark)
                                                     .Border(UI::Border(0, 0, 0, 1))
                                                     .BorderColor(Color(0x2C312F)));
                    {
                        UI::Text(S("t"), SString_FromCStr(UI::GetArena(), counterTag),
                                 UI::TextOptions{}
                                     .FontSize(HasCjk(counterTag) ? 11 : 10)
                                     .FontWeight(Renderer::FontWeight::Medium)
                                     .FontFamily(FontForText(counterTag, true))
                                     .FontColor(Tokens::Yellow)
                                     .TabularNums(true)
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }

    void BuildSteppedUnitGroove(const SChar* id, const SChar* unitCode)
    {
        UI::BeginContainer(
            id, UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(14)).FlexShrink(0).Row().AlignItems(UI::AlignItems::End));
        {
            UI::BeginContainer(S("tab"), UI::ElementOptions{}
                                             .Height(UI::SizePixels(14))
                                             .Padding(UI::Padding(0, 6))
                                             .Row()
                                             .AlignItems(UI::AlignItems::Center)
                                             .BackgroundColor(Tokens::NearBlack));
            {
                UI::Text(S("u"), SString_FromCStr(UI::GetArena(), unitCode ? unitCode : S("UNIT // #00")),
                         UI::TextOptions{}
                             .FontSize(10)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .FontFamily(MonoFontFamily())
                             .FontColor(Tokens::Yellow)
                             .TabularNums(true)
                             .TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();

            UI::MakeElement(S("grv"), UI::ElementOptions{}.FlexGrow(1).Height(UI::SizePixels(3)).BackgroundColor(RingColor()));
        }
        UI::EndContainer();
    }

    void BuildHatchedWireframeEmpty(const SChar* id, const SChar* chipText, u16 heightPx)
    {
        UI::Element& el = UI::MakeElement(
            id,
            UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(heightPx)).RenderBackground(RenderWireframeEmptyElementBg));
        u32 slot = kMaxEmptyPayloads;
        for (u32 k = 0; k < kMaxEmptyPayloads; ++k)
        {
            if (g_emptyPayloads[k].ElementId == el.ID.Value)
            {
                slot = k;
                break;
            }
        }
        if (slot == kMaxEmptyPayloads)
        {
            slot = g_emptyPayloadCursor++ & (kMaxEmptyPayloads - 1u);
            g_emptyPayloads[slot].ElementId = el.ID.Value;
        }
        SStr_Copy(g_emptyPayloads[slot].Chip, chipText ? chipText : S(""));
    }

    void BuildSectionHeader(const SChar* id, const SChar* breadcrumb, const SChar* title, const SChar* subtitle, const SChar* counterText)
    {
        UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(3));
        {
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
                             .FontSize(HasCjk(breadcrumb) ? 11 : 10)
                             .FontFamily(FontForText(breadcrumb, true))
                             .FontColor(SteelText())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::MakeElement(S("hatch"), UI::ElementOptions{}
                                                .FlexShrink(0)
                                                .Width(UI::SizePixels(48))
                                                .Height(UI::SizePixels(8))
                                                .RenderForeground(RenderHatchTailFg));
            }
            UI::EndContainer();

            UI::BeginContainer(S("title_row"),
                               UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Baseline).Gap(8));
            {
                UI::Text(S("title"), SString_FromCStr(UI::GetArena(), title),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(14)
                             .FontWeight(Renderer::FontWeight::SemiBold)
                             .FontFamily(FontForText(title, false))
                             .FontColor(TitleText())
                             .TextWrap(UI::TextWrap::NoWrap));
                if (subtitle && subtitle[0] != u'\0')
                {
                    UI::Text(S("sub"), SString_FromCStr(UI::GetArena(), subtitle),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(HasCjk(subtitle) ? 11 : 10)
                                 .FontFamily(FontForText(subtitle, true))
                                 .FontColor(SteelText())
                                 .TabularNums(true)
                                 .TextWrap(UI::TextWrap::NoWrap)
                                 .TextOverflow(Renderer::TextOverflow::Ellipsis));
                }
            }
            UI::EndContainer();

            UI::Element& ruleEl = UI::MakeElement(
                S("rule"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(15)).RenderForeground(RenderTechnicalRuleFg));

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
        UI::BeginContainer(id, UI::ElementOptions{}
                                   .FlexGrow(1)
                                   .MinWidth(UI::SizePixels(140))
                                   .Height(UI::SizePixels(56))
                                   .Column()
                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                   .Padding(UI::Padding(4, 10, 4, 11))
                                   .Hoverable()
                                   .SuppressInteractionOverlays()
                                   .RenderBackground(RenderStatPlateBg)
                                   .RenderForeground(highlightCorner ? RenderStatPlateAccentFg : RenderStatPlateNormalFg));
        {
            UI::Text(S("lbl"), SString_FromCStr(UI::GetArena(), label),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(11)
                         .FontFamily(FontForText(label, true))
                         .FontColor(SteelText())
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

            UI::Text(S("val"), SString_FromCStr(UI::GetArena(), valueText),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(16)
                         .FontWeight(Renderer::FontWeight::SemiBold)
                         .FontFamily(FontForText(valueText, false))
                         .FontColor(valueColor)
                         .TabularNums(true)
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

            UI::Text(S("sub"), SString_FromCStr(UI::GetArena(), subText),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(HasCjk(subText) ? 11 : 10)
                         .FontFamily(FontForText(subText, true))
                         .FontColor(subColor)
                         .TabularNums(true)
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
        }
        UI::EndContainer();
    }
} // namespace Obsidian
