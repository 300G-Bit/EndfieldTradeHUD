#include "loopui/loopui.h"
#include "ui/theme/endfield_theme.h"
#include "ui/theme/theme_internal.h"
#include <cmath>

namespace Endfield
{
    namespace Detail
    {
        void DrawChamferPlateInternal(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx, Color specularColor)
        {
            const f32 w = (f32)(rect.Right - rect.Left);
            const f32 h = (f32)(rect.Bottom - rect.Top);
            if (w <= 2.0f || h <= 2.0f) return;

            const f32 halfW = w * 0.5f;
            const f32 halfH = h * 0.5f;
            f32 n = cutPx < 0.0f ? 0.0f : cutPx;
            if (n > halfW) n = halfW;
            if (n > halfH) n = halfH;

            const i32 nc = n > 0.25f ? (i32)ceilf(n) : 0;
            if (nc <= 0)
            {
                Renderer::FillGradient(rect, {topColor, bottomColor, 90.0f});
                if (specularColor.A > 0 && rect.Right - rect.Left > 2)
                {
                    Renderer::FillRect({rect.Left + 1, rect.Top + 1, rect.Right - 1, rect.Top + 2}, specularColor);
                }
                if (borderColor.A > 0)
                {
                    Renderer::DrawRect(rect, borderColor, 1);
                }
                return;
            }

            const f32 x0 = (f32)rect.Left;
            const f32 y0 = (f32)rect.Top;
            const f32 x1 = (f32)rect.Right;
            const f32 y1 = (f32)rect.Bottom;

            const bool solidColor = (topColor == bottomColor);
            if (!solidColor && topColor.A == 255 && bottomColor.A == 255 && rect.Top + nc < rect.Bottom - 1)
            {
                // Seamless two-stage fill: antialiased 45-deg top-right chamfer cap + smooth GPU vertical gradient body
                const f32 tCut = Clamp01((f32)nc / h);
                const Color colorAtCut = Color::Lerp(topColor, bottomColor, tCut);
                const f32 yOverlap = (y0 + (f32)nc + 1.0f < y1) ? (y0 + (f32)nc + 1.0f) : y1;

                Renderer::PathBuilder capPb(UI::GetArena(), 8);
                capPb.MoveTo(x0, y0).LineTo(x1 - n, y0).LineTo(x1, y0 + n).LineTo(x1, yOverlap).LineTo(x0, yOverlap).Close();
                Renderer::DrawPath(capPb.View(), Renderer::PathStyle{}.Fill(Color::Lerp(topColor, colorAtCut, 0.45f)));

                Renderer::FillGradient({rect.Left, rect.Top + nc, rect.Right, rect.Bottom}, {colorAtCut, bottomColor, 90.0f});
            }
            else if (topColor.A > 0 || bottomColor.A > 0)
            {
                Renderer::PathBuilder fillPb(UI::GetArena(), 8);
                fillPb.MoveTo(x0, y0).LineTo(x1 - n, y0).LineTo(x1, y0 + n).LineTo(x1, y1).LineTo(x0, y1).Close();
                Renderer::DrawPath(fillPb.View(),
                                   Renderer::PathStyle{}.Fill(solidColor ? topColor : Color::Lerp(topColor, bottomColor, 0.48f)));
            }

            // 1px inner top specular hairline (taste-skill physical card edge catchlight)
            if (specularColor.A > 0 && (rect.Right - nc - 1) > (rect.Left + 1))
            {
                Renderer::FillRect({rect.Left + 1, rect.Top + 1, rect.Right - nc - 1, rect.Top + 2}, specularColor);
            }

            // 0.5px-inset crisp 1px chamfer border so stroke lands cleanly inside BorderRect
            if (borderColor.A > 0)
            {
                Renderer::PathBuilder ringPb(UI::GetArena(), 8);
                ringPb.MoveTo(x0 + 0.5f, y0 + 0.5f)
                    .LineTo(x1 - n, y0 + 0.5f)
                    .LineTo(x1 - 0.5f, y0 + n)
                    .LineTo(x1 - 0.5f, y1 - 0.5f)
                    .LineTo(x0 + 0.5f, y1 - 0.5f)
                    .Close();
                Renderer::DrawPath(ringPb.View(), Renderer::PathStyle{}.Stroke(borderColor, 1.0f).Join(Renderer::PathStrokeJoin::Miter));
            }
        }
    } // namespace Detail

    void DrawChamferPlate(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx, bool topHighlight)
    {
        const u32 avgLum = ((u32)topColor.R + (u32)topColor.G + (u32)topColor.B) / 3u;
        const Color spec =
            topHighlight ? Color(255, 255, 255, 196) : (avgLum < 128u ? Color(255, 255, 255, 18) : Color(255, 255, 255, 185));
        Detail::DrawChamferPlateInternal(rect, topColor, bottomColor, borderColor, cutPx, spec);
    }

    void DrawDiagonalHatch(Rect32 rect, Color stripeColor, f32 spacingPx)
    {
        const i32 w = rect.Right - rect.Left;
        const i32 h = rect.Bottom - rect.Top;
        if (w <= 1 || h <= 1 || stripeColor.A == 0) return;

        Renderer::PushClipRect(rect);
        const f32 step = spacingPx < 2.5f ? 2.5f : spacingPx;
        const f32 y0 = (f32)rect.Top;
        const f32 y1 = (f32)rect.Bottom;
        const f32 fh = (f32)h;

        Renderer::PathBuilder pb(UI::GetArena(), 64);
        for (f32 offset = (f32)rect.Left - fh; offset < (f32)rect.Right + fh; offset += step)
        {
            pb.MoveTo(offset, y1).LineTo(offset + 1.35f, y1).LineTo(offset + 1.35f + fh, y0).LineTo(offset + fh, y0).Close();
        }
        Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(stripeColor));
        Renderer::PopClipRect();
    }

    void DrawLCorner(Rect32 rect, Color color, i32 len, bool allFour)
    {
        if (rect.Right - rect.Left < len * 2 || rect.Bottom - rect.Top < len * 2) return;
        // Top-Left L-corner (EndfieldHUD StatPlate signature)
        Renderer::FillRect({rect.Left, rect.Top, rect.Left + len, rect.Top + 1}, color);
        Renderer::FillRect({rect.Left, rect.Top, rect.Left + 1, rect.Top + len}, color);
        if (allFour)
        {
            // Top-Right
            Renderer::FillRect({rect.Right - len, rect.Top, rect.Right, rect.Top + 1}, color);
            Renderer::FillRect({rect.Right - 1, rect.Top, rect.Right, rect.Top + len}, color);
            // Bottom-Left
            Renderer::FillRect({rect.Left, rect.Bottom - 1, rect.Left + len, rect.Bottom}, color);
            Renderer::FillRect({rect.Left, rect.Bottom - len, rect.Left + 1, rect.Bottom}, color);
            // Bottom-Right
            Renderer::FillRect({rect.Right - len, rect.Bottom - 1, rect.Right, rect.Bottom}, color);
            Renderer::FillRect({rect.Right - 1, rect.Bottom - len, rect.Right, rect.Bottom}, color);
        }
    }

    void DrawTriStrip(Rect32 rect)
    {
        const i32 h = rect.Bottom - rect.Top;
        if (h < 3 || rect.Right <= rect.Left) return;
        const i32 b1 = rect.Top + h / 3;
        const i32 b2 = rect.Top + (h * 2) / 3;
        Renderer::FillRect({rect.Left, rect.Top, rect.Right, b1}, Tokens::TriMagenta);
        Renderer::FillRect({rect.Left, b1, rect.Right, b2}, Tokens::TriMint);
        Renderer::FillRect({rect.Left, b2, rect.Right, rect.Bottom}, Tokens::TriYellow);
    }

    void RenderDarkChamferPanel(UI::Element* el)
    {
        const bool dark = IsDark();
        const Color top = dark ? Color(0x1C1E22) : Color(0xF8F8F4);
        const Color bot = dark ? Color(0x16171B) : Color(0xEFEFE9);
        const Color spec = dark ? Color(255, 255, 255, 17) : Color(255, 255, 255, 220);
        Detail::DrawChamferPlateInternal(el->Geometry.BorderRect, top, bot, RingColor(), 11.0f, spec);
    }

    void RenderStatPlateBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        const Color baseTop = dark ? Tokens::DarkStatTop : Color(0xF9F9F6);
        const Color baseBot = dark ? Tokens::DarkStatBot : Color(0xEEEEE8);
        const Color hoverTop = dark ? Color(0x282B31) : Color(0xFFFFFF);
        const Color hoverBot = dark ? Color(0x1E2025) : Color(0xF4F4EE);

        Color top = Color::Lerp(baseTop, hoverTop, hot);
        Color bot = Color::Lerp(baseBot, hoverBot, hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, baseBot, act * 0.45f);
        }

        const Color ring = Color::Lerp(RingColor(), StrongRingColor(), hot * 0.85f);
        const u8 specAlpha = dark ? (u8)(18.0f + hot * 12.0f) : (u8)(205.0f + hot * 35.0f);
        Detail::DrawChamferPlateInternal(r, top, bot, ring, 10.0f, Color(255, 255, 255, specAlpha));
    }

    void RenderMineralCardBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Detail::Clamp01(el->State.SampleHotT());
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = Color::Lerp(Tokens::PlateHigh, Color(0xF3F4EF), hot * 0.65f);
        Color bot = Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.55f);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, Tokens::PlateMid, act * 0.6f);
            bot = Color::Lerp(bot, Color(0xBCBDB8), act * 0.5f);
        }

        const Color ring = Color::Lerp(Tokens::PlateBorder, Color(0x757670), hot * 0.8f);
        const u8 specAlpha = (u8)(195.0f + hot * 45.0f - act * 40.0f);
        Detail::DrawChamferPlateInternal(r, top, bot, ring, 10.0f, Color(255, 255, 255, specAlpha));

        // 3px Left tactical spine: smoothly expands (inset 7 -> 4) and darkens (#2D2E2B -> #111111) with top yellow pip on hover
        const i32 insetY = (i32)roundf(7.0f - hot * 3.0f);
        if (r.Bottom - r.Top > insetY * 2 + 6)
        {
            const Color spine = Color::Lerp(Color(0x2D2E2B), Tokens::NearBlack, hot);
            Renderer::FillRect({r.Left, r.Top + insetY, r.Left + 3, r.Bottom - insetY}, spine);
            if (hot > 0.05f)
            {
                const u8 pipAlpha = (u8)roundf(hot * 255.0f);
                Renderer::FillRect({r.Left, r.Top + insetY, r.Left + 3, r.Top + insetY + 3},
                                   Color(Tokens::YellowLow.R, Tokens::YellowLow.G, Tokens::YellowLow.B, pipAlpha));
            }
        }
    }

    void RenderConfirmBandBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const i32 w = r.Right - r.Left;
        const i32 h = r.Bottom - r.Top;
        if (w <= 16 || h <= 16) return;

        Renderer::FillGradient(r, {Color(0x17, 0x18, 0x1C, 248), Color(0x11, 0x12, 0x15, 250), 90.0f});
        const i32 margin = w / 28;

        // Top & bottom 1px structural hairlines + reinforced 64x2 Signal Yellow lead
        Renderer::FillRect({r.Left + margin, r.Top, r.Right - margin, r.Top + 1}, Color(255, 250, 0, 165));
        if (r.Left + margin + 64 < r.Right - margin)
        {
            Renderer::FillRect({r.Left + margin, r.Top, r.Left + margin + 64, r.Top + 2}, Tokens::Yellow);
        }
        Renderer::FillRect({r.Left + margin, r.Bottom - 1, r.Right - margin, r.Bottom}, Color(255, 255, 255, 64));

        // Double vertical Signal Yellow tactical bars
        if (h > 36)
        {
            Renderer::FillRect({r.Left + 18, r.Top + 16, r.Left + 22, r.Bottom - 16}, Tokens::Yellow);
            Renderer::FillRect({r.Left + 26, r.Top + 16, r.Left + 28, r.Bottom - 16}, Tokens::YellowLow);
        }

        // Subtle Endfield top-right hazard hatch accent
        if (w > 240 && h > 28)
        {
            DrawDiagonalHatch({r.Right - margin - 52, r.Top + 6, r.Right - margin, r.Top + 13}, Color(255, 250, 0, 34), 4.5f);
        }
    }
} // namespace Endfield
