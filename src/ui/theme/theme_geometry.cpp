#include "loopui/loopui.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/theme/theme_internal.h"
#include <cmath>

namespace Obsidian
{
    namespace Detail
    {
        void DrawChamferPlateInternal(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx, Color specularColor)
        {
            const i32 iw = rect.Right - rect.Left;
            const i32 ih = rect.Bottom - rect.Top;
            if (iw <= 2 || ih <= 2) return;

            const f32 w = (f32)iw;
            const f32 h = (f32)ih;
            const f32 halfW = w * 0.5f;
            const f32 halfH = h * 0.5f;
            f32 n = cutPx < 0.0f ? 0.0f : cutPx;
            if (n > halfW) n = halfW;
            if (n > halfH) n = halfH;

            const i32 nc = n >= 0.5f ? (i32)roundf(n) : 0;
            const f32 fn = (f32)nc;
            if (nc <= 0)
            {
                Renderer::FillGradient(rect, {topColor, bottomColor, 90.0f});
                if (specularColor.A > 0 && iw > 2)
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
                for (i32 iy = 0; iy < nc; iy++)
                {
                    const i32 rowRight = rect.Right - (nc - iy);
                    const i32 safeRight = rowRight > (rect.Left + 1) ? rowRight : (rect.Left + 1);
                    const Color rowCol = Color::Lerp(topColor, bottomColor, ((f32)iy + 0.5f) / h);
                    Renderer::FillRect({rect.Left, rect.Top + iy, safeRight, rect.Top + iy + 1}, rowCol);
                }
                const f32 tCut = Clamp01(fn / h);
                const Color colorAtCut = Color::Lerp(topColor, bottomColor, tCut);
                Renderer::FillGradient({rect.Left, rect.Top + nc, rect.Right, rect.Bottom}, {colorAtCut, bottomColor, 90.0f});
            }
            else if (topColor.A > 0 || bottomColor.A > 0)
            {
                Renderer::PathBuilder fillPb(UI::GetArena(), 8);
                fillPb.MoveTo(x0, y0).LineTo(x1 - fn, y0).LineTo(x1, y0 + fn).LineTo(x1, y1).LineTo(x0, y1).Close();
                Renderer::DrawPath(fillPb.View(),
                                   Renderer::PathStyle{}.Fill(solidColor ? topColor : Color::Lerp(topColor, bottomColor, 0.48f)));
            }

            if (specularColor.A > 0 && (rect.Right - nc - 1) > (rect.Left + 1))
            {
                Renderer::FillRect({rect.Left + 1, rect.Top + 1, rect.Right - nc - 1, rect.Top + 2}, specularColor);
            }

            // Closed-seam 0.5px-inset 1px chamfer ring with exact 45-deg bevel slope
            if (borderColor.A > 0)
            {
                Renderer::PathBuilder ringPb(UI::GetArena(), 8);
                ringPb.MoveTo(x0 + 0.5f, y0 + 0.5f)
                    .LineTo(x1 - fn, y0 + 0.5f)
                    .LineTo(x1 - 0.5f, y0 + fn)
                    .LineTo(x1 - 0.5f, y1 - 0.5f)
                    .LineTo(x0 + 0.5f, y1 - 0.5f)
                    .Close();
                Renderer::DrawPath(ringPb.View(), Renderer::PathStyle{}.Stroke(borderColor, 1.0f).Join(Renderer::PathStrokeJoin::Miter));
            }
        }

        void DrawOutsetSelectionBrackets(Rect32 rect, Color color, i32 outsetPx, i32 armLen)
        {
            const Rect32 b = {rect.Left - outsetPx, rect.Top - outsetPx, rect.Right + outsetPx, rect.Bottom + outsetPx};
            if (b.Right - b.Left < armLen * 2 + 4 || b.Bottom - b.Top < armLen * 2 + 2) return;

            // Top-Left 2px L-bracket
            Renderer::FillRect({b.Left, b.Top, b.Left + armLen, b.Top + 2}, color);
            Renderer::FillRect({b.Left, b.Top, b.Left + 2, b.Top + armLen}, color);
            // Bottom-Left 2px L-bracket
            Renderer::FillRect({b.Left, b.Bottom - 2, b.Left + armLen, b.Bottom}, color);
            Renderer::FillRect({b.Left, b.Bottom - armLen, b.Left + 2, b.Bottom}, color);
            // Bottom-Right 2px L-bracket
            Renderer::FillRect({b.Right - armLen, b.Bottom - 2, b.Right, b.Bottom}, color);
            Renderer::FillRect({b.Right - 2, b.Bottom - armLen, b.Right, b.Bottom}, color);
            // Top-Right chamfer registration pip
            if (b.Right - 15 > b.Left + armLen)
            {
                Renderer::FillRect({b.Right - 15, b.Top, b.Right - 8, b.Top + 2}, color);
            }
        }
    } // namespace Detail

    void DrawChamferPlate(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx, bool topHighlight)
    {
        const u32 avgLum = ((u32)topColor.R + (u32)topColor.G + (u32)topColor.B) / 3u;
        const Color spec = topHighlight ? (avgLum < 128u ? Color(255, 255, 255, 28) : Color(255, 255, 255, 195)) : Color(0, 0, 0, 0);
        Detail::DrawChamferPlateInternal(rect, topColor, bottomColor, borderColor, cutPx, spec);
    }

    void DrawClosedChamferTag(Rect32 rect, f32 cutPx, u8 corner, Color fillCol, Color strokeCol)
    {
        const f32 w = (f32)(rect.Right - rect.Left);
        const f32 h = (f32)(rect.Bottom - rect.Top);
        if (w <= 2.0f || h <= 2.0f) return;

        f32 cut = cutPx < 0.0f ? 0.0f : cutPx;
        if (cut > w * 0.45f) cut = w * 0.45f;
        if (cut > h * 0.48f) cut = h * 0.48f;
        cut = roundf(cut);

        const f32 x0 = (f32)rect.Left + 0.5f;
        const f32 y0 = (f32)rect.Top + 0.5f;
        const f32 x1 = (f32)rect.Right - 0.5f;
        const f32 y1 = (f32)rect.Bottom - 0.5f;

        Renderer::PathBuilder pb(UI::GetArena(), 8);
        if (corner == 1) // Bottom-Left 45-deg bevel
        {
            pb.MoveTo(x0, y0).LineTo(x1, y0).LineTo(x1, y1).LineTo(x0 + cut, y1).LineTo(x0, y1 - cut).Close();
        }
        else if (corner == 2) // Top-Left 45-deg bevel
        {
            pb.MoveTo(x0 + cut, y0).LineTo(x1, y0).LineTo(x1, y1).LineTo(x0, y1).LineTo(x0, y0 + cut).Close();
        }
        else if (corner == 3) // Bottom-Right 45-deg bevel
        {
            pb.MoveTo(x0, y0).LineTo(x1, y0).LineTo(x1, y1 - cut).LineTo(x1 - cut, y1).LineTo(x0, y1).Close();
        }
        else // 0 = Top-Right 45-deg bevel (default)
        {
            pb.MoveTo(x0, y0).LineTo(x1 - cut, y0).LineTo(x1, y0 + cut).LineTo(x1, y1).LineTo(x0, y1).Close();
        }

        if (fillCol.A > 0 && strokeCol.A > 0)
        {
            Renderer::DrawPath(pb.View(),
                               Renderer::PathStyle{}.Fill(fillCol).Stroke(strokeCol, 1.0f).Join(Renderer::PathStrokeJoin::Miter));
        }
        else if (fillCol.A > 0)
        {
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(fillCol));
        }
        else if (strokeCol.A > 0)
        {
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Stroke(strokeCol, 1.0f).Join(Renderer::PathStrokeJoin::Miter));
        }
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
            pb.MoveTo(offset, y1).LineTo(offset + 1.25f, y1).LineTo(offset + 1.25f + fh, y0).LineTo(offset + fh, y0).Close();
        }
        Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(stripeColor));
        Renderer::PopClipRect();
    }

    void DrawLCorner(Rect32 rect, Color color, i32 len, bool allFour)
    {
        if (rect.Right - rect.Left < len * 2 || rect.Bottom - rect.Top < len * 2) return;
        Renderer::FillRect({rect.Left, rect.Top, rect.Left + len, rect.Top + 1}, color);
        Renderer::FillRect({rect.Left, rect.Top, rect.Left + 1, rect.Top + len}, color);
        if (allFour)
        {
            Renderer::FillRect({rect.Right - len, rect.Top, rect.Right, rect.Top + 1}, color);
            Renderer::FillRect({rect.Right - 1, rect.Top, rect.Right, rect.Top + len}, color);
            Renderer::FillRect({rect.Left, rect.Bottom - 1, rect.Left + len, rect.Bottom}, color);
            Renderer::FillRect({rect.Left, rect.Bottom - len, rect.Left + 1, rect.Bottom}, color);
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

    void DrawCalibration4Band(Rect32 r)
    {
        const i32 w = r.Right - r.Left;
        const i32 h = r.Bottom - r.Top;
        if (w < 8 || h < 4) return;
        const i32 c1 = r.Left + w / 4;
        const i32 c2 = r.Left + (w * 2) / 4;
        const i32 c3 = r.Left + (w * 3) / 4;
        Renderer::FillRect({r.Left, r.Top, c1, r.Bottom}, Tokens::Yellow);
        Renderer::FillRect({c1, r.Top, c2, r.Bottom}, Tokens::Cyan);
        Renderer::FillRect({c2, r.Top, c3, r.Bottom}, Tokens::TriMagenta);
        Renderer::FillRect({c3, r.Top, r.Right, r.Bottom}, Tokens::CalWhite);
        Renderer::DrawRect(r, Tokens::NearBlack, 1);
    }

    void DrawReseauCross(Point32 center, i32 armHalfLen)
    {
        const i32 arm = armHalfLen < 2 ? 2 : armHalfLen;
        const Color col = CadCrossColor();
        Renderer::FillRect({center.X - arm, center.Y, center.X + arm + 1, center.Y + 1}, col);
        Renderer::FillRect({center.X, center.Y - arm, center.X + 1, center.Y + arm + 1}, col);
    }

    void DrawDiamondFiducial(f32 cx, f32 cy, f32 r, Color fill, Color stroke)
    {
        if (r <= 0.5f) return;
        Renderer::PathBuilder pb(UI::GetArena(), 6);
        pb.MoveTo(cx, cy - r).LineTo(cx + r, cy).LineTo(cx, cy + r).LineTo(cx - r, cy).Close();
        if (fill.A > 0 && stroke.A > 0)
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(fill).Stroke(stroke, 1.0f));
        else if (fill.A > 0)
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(fill));
        else if (stroke.A > 0)
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Stroke(stroke, 1.0f));
    }

    void DrawHatchedWireframeEmpty(Rect32 box, const SChar* chipText)
    {
        const i32 w = box.Right - box.Left;
        const i32 h = box.Bottom - box.Top;
        if (w < 24 || h < 20) return;

        const bool dark = IsDark();
        Renderer::FillRect(box, SunkenBg());
        DrawDiagonalHatch(box, dark ? Color(160, 168, 164, 34) : Color(40, 44, 42, 28), 4.5f);

        // Corner-to-corner X wireframe diagonals
        Renderer::PushClipRect(box);
        {
            Renderer::PathBuilder xPb(UI::GetArena(), 6);
            xPb.MoveTo((f32)box.Left, (f32)box.Top).LineTo((f32)box.Right, (f32)box.Bottom);
            xPb.MoveTo((f32)box.Right, (f32)box.Top).LineTo((f32)box.Left, (f32)box.Bottom);
            const Color diagCol = dark ? Color(145, 152, 148, 60) : Color(70, 76, 74, 54);
            Renderer::DrawPath(xPb.View(), Renderer::PathStyle{}.Stroke(diagCol, 1.0f));
        }
        Renderer::PopClipRect();

        Renderer::DrawRect(box, CadLineColor(), 1);
        if (w > 20 && h > 20)
        {
            DrawLCorner({box.Left + 2, box.Top + 2, box.Right - 2, box.Bottom - 2}, dark ? Color(0x5A625E) : Color(0x6E7471), 7, true);
        }

        if (chipText && chipText[0] != u'\0')
        {
            const SString sChip = SString_FromCStr(UI::GetArena(), chipText);
            const Font::Family chipFont = FontForText(chipText, true);
            const Renderer::FontSpec spec = {chipFont, 10, Renderer::FontStyle_Bold, Renderer::FontWeight::Default,
                                             (u8)(Renderer::FontFeature_TabularNums | Renderer::FontFeature_SlashedZero)};
            const Size16 tsz = Renderer::MeasureString(sChip, spec);
            const i32 chipW = ((i32)tsz.Width + 18 < w - 12) ? ((i32)tsz.Width + 18) : (w - 12);
            const i32 chipH = 22 < (h - 6) ? 22 : (h - 6);
            if (chipW > 20 && chipH >= 14)
            {
                const i32 cx = (box.Left + box.Right) / 2;
                const i32 cy = (box.Top + box.Bottom) / 2;
                const Rect32 chipR = {cx - chipW / 2, cy - chipH / 2, cx + chipW / 2, cy + chipH / 2};
                Renderer::FillRect(chipR, Tokens::ObsidianBezel);
                Renderer::DrawRect(chipR, Color(0x343A37), 1);
                Renderer::DrawString(sChip, {chipR.Left + 6, chipR.Top, chipR.Right - 6, chipR.Bottom}, Color(0xD4DAD6), spec,
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
            }
        }
    }

    void RenderDarkChamferPanel(UI::Element* el)
    {
        const bool dark = IsDark();
        const Color top = dark ? Tokens::DarkPanel : Tokens::LightPanel;
        const Color bot = dark ? Color(0x151716) : Tokens::LightWell;
        const Color spec = dark ? Color(255, 255, 255, 14) : Color(255, 255, 255, 185);
        Detail::DrawChamferPlateInternal(el->Geometry.BorderRect, top, bot, CadLineColor(), 0.0f, spec);
    }

    void RenderStatPlateBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        const Color baseTop = dark ? Tokens::DarkStatTop : Tokens::LightField;
        const Color baseBot = dark ? Tokens::DarkStatBot : Tokens::LightWell;
        const Color hoverTop = dark ? Color(0x232726) : Color(0xF8F9F9);
        const Color hoverBot = dark ? Color(0x1A1D1C) : Color(0xECEEEE);

        Color top = Color::Lerp(baseTop, hoverTop, hot);
        Color bot = Color::Lerp(baseBot, hoverBot, hot);
        if (act > 0.01f) top = Color::Lerp(top, baseBot, act * 0.45f);

        const Color ring = Color::Lerp(RingColor(), StrongRingColor(), hot * 0.85f);
        const u8 specAlpha = dark ? (u8)(15.0f + hot * 12.0f) : (u8)(175.0f + hot * 35.0f);
        Detail::DrawChamferPlateInternal(r, top, bot, ring, 8.0f, Color(255, 255, 255, specAlpha));
    }

    void RenderMineralCardBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Detail::Clamp01(Motion::SampleHover(el));
        const f32 act = Detail::Clamp01(el->State.SampleActiveT());

        Color top = Color::Lerp(Tokens::PlateHigh, Color(0xEFF0EC), hot * 0.65f);
        Color bot = Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.55f);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, Tokens::PlateMid, act * 0.6f);
            bot = Color::Lerp(bot, Color(0xBCBDB8), act * 0.5f);
        }

        const Color ring = Color::Lerp(Tokens::PlateBorder, Color(0x757670), hot * 0.8f);
        const u8 specAlpha = (u8)(185.0f + hot * 40.0f - act * 35.0f);
        Detail::DrawChamferPlateInternal(r, top, bot, ring, 8.0f, Color(255, 255, 255, specAlpha));

        const i32 insetY = (i32)roundf(6.0f - hot * 3.0f);
        if (r.Bottom - r.Top > insetY * 2 + 6)
        {
            Renderer::FillRect({r.Left + 1, r.Top + insetY, r.Left + 4, r.Bottom - insetY}, Tokens::Yellow);
        }
    }

    void RenderConfirmBandBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const i32 w = r.Right - r.Left;
        const i32 h = r.Bottom - r.Top;
        if (w <= 16 || h <= 16) return;

        Renderer::FillRect(r, Color(0x151716));
        DrawDiagonalHatch(r, Color(255, 250, 0, 10), 5.0f);
        Renderer::DrawRect(r, Color(0x2D3230), 1);

        // Signature 5px 3-band hardware tri-strip on left edge (#FF1AAC / #00FFA2 / #FFFA00)
        DrawTriStrip({r.Left + 1, r.Top + 1, r.Left + 6, r.Bottom - 1});

        // Top reinforced 64x2 Signal Yellow latch
        if (r.Left + 76 < r.Right)
        {
            Renderer::FillRect({r.Left + 6, r.Top, r.Left + 70, r.Top + 2}, Tokens::Yellow);
        }
    }
} // namespace Obsidian
