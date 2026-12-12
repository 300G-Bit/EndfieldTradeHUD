#include "loopui/loopui.h"
#include "endfield_theme.h"
#include <cmath>

namespace Endfield
{
    namespace
    {
        bool g_fontsRegistered = false;
        bool g_hasHarmony = false;
        bool g_hasNotoSc = false;
        bool g_chineseTypographyActive = true;

        SChar g_uiFont[MAX_FONT_FAMILY_NAME] = LOOPUI_S("Segoe UI");
        SChar g_displayFont[MAX_FONT_FAMILY_NAME] = LOOPUI_S("Segoe UI");
        SChar g_cjkFont[MAX_FONT_FAMILY_NAME] = LOOPUI_S("Microsoft YaHei UI");
        SChar g_monoFont[MAX_FONT_FAMILY_NAME] = LOOPUI_S("Consolas");

        f32 Clamp01(f32 v)
        {
            return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        }

        bool LoadAndRegisterFontFile(SArena* permanentArena, const SChar* path)
        {
            if (!FileSystem::Exists(path)) return false;
            u8* data = nullptr;
            u64 size = 0;
            if (!FileSystem::ReadEntireFile(path, permanentArena, &data, &size, 32ull * 1024ull * 1024ull) || !data || size == 0)
                return false;
            return Renderer::RegisterFontData(data, (u32)size);
        }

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
                Renderer::FillGradient(rect, { topColor, bottomColor, 90.0f });
                if (specularColor.A > 0 && rect.Right - rect.Left > 2)
                {
                    Renderer::FillRect({ rect.Left + 1, rect.Top + 1, rect.Right - 1, rect.Top + 2 }, specularColor);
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
                capPb.MoveTo(x0, y0)
                     .LineTo(x1 - n, y0)
                     .LineTo(x1, y0 + n)
                     .LineTo(x1, yOverlap)
                     .LineTo(x0, yOverlap)
                     .Close();
                Renderer::DrawPath(capPb.View(), Renderer::PathStyle{}.Fill(Color::Lerp(topColor, colorAtCut, 0.45f)));

                Renderer::FillGradient({ rect.Left, rect.Top + nc, rect.Right, rect.Bottom }, { colorAtCut, bottomColor, 90.0f });
            }
            else if (topColor.A > 0 || bottomColor.A > 0)
            {
                Renderer::PathBuilder fillPb(UI::GetArena(), 8);
                fillPb.MoveTo(x0, y0)
                      .LineTo(x1 - n, y0)
                      .LineTo(x1, y0 + n)
                      .LineTo(x1, y1)
                      .LineTo(x0, y1)
                      .Close();
                Renderer::DrawPath(fillPb.View(), Renderer::PathStyle{}.Fill(solidColor ? topColor : Color::Lerp(topColor, bottomColor, 0.48f)));
            }

            // 1px inner top specular hairline (taste-skill physical card edge catchlight)
            if (specularColor.A > 0 && (rect.Right - nc - 1) > (rect.Left + 1))
            {
                Renderer::FillRect({ rect.Left + 1, rect.Top + 1, rect.Right - nc - 1, rect.Top + 2 }, specularColor);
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

        struct HeaderRulePayload
        {
            u64 RuleElementId;
            SChar Counter[32];
        };

        HeaderRulePayload g_rulePayloads[16] = {};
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
            Renderer::FillRect({ r.Left, midY, r.Right, midY + 1 }, lineCol);

            // 56x3 Signal Yellow lead bar (EndfieldHUD HUDModuleHeader)
            const i32 leadW = w < 96 ? (w / 3) : 56;
            const Color leadCol = dark ? Tokens::Yellow : Tokens::YellowLow;
            Renderer::FillRect({ r.Left, midY - 1, r.Left + leadW, midY + 2 }, leadCol);

            // Match deterministic rule payload by retained ElementID value
            const SChar* counter = S("");
            for (u32 k = 0; k < 16; ++k)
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
                const SChar* counterFont = FontForText(counter, true);
                const SString sCounter = SString_FromCStr(UI::GetArena(), counter);
                const Renderer::FontSpec counterSpec = { counterFont, 10, Renderer::FontStyle_Bold };
                const Size16 sz = Renderer::MeasureString(sCounter, counterSpec);
                const i32 plateW = (i32)sz.Width + 14;
                const Rect32 plateRect = { r.Right - plateW, r.Top, r.Right, r.Bottom };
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
                    Renderer::FillRect({ x, midY - 3, x + 1, midY + 4 }, tickCol);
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
            const f32 hot = Clamp01(el->State.SampleHotT());
            const i32 len = 9 + (i32)roundf(hot * 2.0f);
            DrawLCorner(r, AccentInk(), len, false);

            // Subtle 2px focal spine bar on the primary equity KPI plate
            const i32 insetY = (i32)roundf(10.0f - hot * 3.0f);
            if (r.Bottom - r.Top > insetY * 2 + 6)
            {
                Renderer::FillRect({ r.Left, r.Top + insetY, r.Left + 2, r.Bottom - insetY }, AccentInk());
            }
        }

        void RenderStatPlateNormalFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 hot = Clamp01(el->State.SampleHotT());
            const Color restCol = IsDark() ? Color(0x6C6F75) : Color(0x767772);
            const Color cornerCol = Color::Lerp(restCol, AccentInk(), hot * 0.65f);
            const i32 len = 8 + (i32)roundf(hot * 2.0f);
            DrawLCorner(r, cornerCol, len, false);
        }
    }

    bool IsDark()
    {
        return UI::Settings::IsEffectiveThemeDark();
    }

    Color AccentFill()
    {
        return Tokens::Yellow;
    }

    Color AccentInk()
    {
        return IsDark() ? Tokens::Yellow : Tokens::LightPlateInk;
    }

    Color PositiveInk()
    {
        return IsDark() ? Tokens::Green : Tokens::GreenInkLight;
    }

    Color NegativeInk()
    {
        return IsDark() ? Tokens::Red : Tokens::RedInkLight;
    }

    Color CyanInk()
    {
        return IsDark() ? Tokens::Cyan : Tokens::CyanInkLight;
    }

    Color WarningInk()
    {
        return IsDark() ? Tokens::Orange : Tokens::OrangeInkLight;
    }

    Color AppBarBg()
    {
        return IsDark() ? Tokens::DarkAppBar : Tokens::LightAppBar;
    }

    Color PanelBg()
    {
        return IsDark() ? Tokens::DarkPanel : Tokens::LightPanel;
    }

    Color WellBg()
    {
        return IsDark() ? Tokens::DarkWell : Tokens::LightWell;
    }

    Color ElevatedBg()
    {
        return IsDark() ? Tokens::DarkControl : Color(0xFFFFFF);
    }

    Color RingColor()
    {
        return IsDark() ? Tokens::DarkRing : Tokens::LightRing;
    }

    Color SubtleRingColor()
    {
        return IsDark() ? Tokens::DarkSep : Tokens::LightSep;
    }

    Color StrongRingColor()
    {
        return IsDark() ? Tokens::DarkRingFld : Tokens::LightRingFld;
    }

    Color GridColor()
    {
        return IsDark() ? Tokens::DarkGrid : Tokens::LightGrid;
    }

    Color SteelText()
    {
        return IsDark() ? Tokens::DarkSteel : Tokens::LightSteel;
    }

    Color SecondaryText()
    {
        return IsDark() ? Tokens::DarkSecondary : Tokens::LightSecondary;
    }

    Color TitleText()
    {
        return IsDark() ? Tokens::DarkTitle : Tokens::LightTitle;
    }

    Color BodyText()
    {
        return IsDark() ? Tokens::DarkText : Tokens::LightText;
    }

    Color SpecularHairline()
    {
        return IsDark() ? Color(255, 255, 255, 18) : Color(255, 255, 255, 210);
    }

    const UI::Theme::Definition& DarkThemeDefinition()
    {
        static const UI::Theme::Definition def = []()
        {
            UI::Theme::Definition d = {};
            SStr_Copy(d.Name, S("Endfield Ink Terminal"));
            d.Appearance = UI::Theme::Appearance::Dark;
            d.FontSize = 13;
            SStr_Copy(d.FontFamily, S("system-ui"));
            SStr_Copy(d.MonoFontFamily, S("Consolas"));
            d.Radii = { 0, 0, 0 };
            d.FollowsAccent = false;

            using CT = UI::Theme::ColorToken;
            d.Colors[(u8)CT::Background]       = Tokens::DarkBg;
            d.Colors[(u8)CT::SurfaceSunken]    = Tokens::DarkWell;
            d.Colors[(u8)CT::Surface]          = Tokens::DarkPanel;
            d.Colors[(u8)CT::SurfaceSubtle]    = Tokens::DarkWell;
            d.Colors[(u8)CT::SurfaceControl]   = Tokens::DarkControl;
            d.Colors[(u8)CT::SurfaceRaised]    = Tokens::DarkControl;
            d.Colors[(u8)CT::Text]             = Tokens::DarkText;
            d.Colors[(u8)CT::TextSecondary]    = Tokens::DarkSecondary;
            d.Colors[(u8)CT::TextMuted]        = Tokens::DarkSteel;
            d.Colors[(u8)CT::BorderSubtle]     = Tokens::DarkSep;
            d.Colors[(u8)CT::Border]           = Tokens::DarkRing;
            d.Colors[(u8)CT::BorderHover]      = Tokens::DarkRingFld;
            d.Colors[(u8)CT::BorderFocus]      = Tokens::Yellow;
            d.Colors[(u8)CT::BorderStrong]     = Color(0x4A4E57);
            d.Colors[(u8)CT::BorderHighlight]  = Color(0, 0, 0, 0);
            d.Colors[(u8)CT::Accent]           = Tokens::Yellow;
            d.Colors[(u8)CT::AccentSubtle]     = Color(0xFF, 0xFA, 0x00, 30);
            d.Colors[(u8)CT::AccentForeground] = Tokens::NearBlack;
            d.Colors[(u8)CT::Success]          = Tokens::Green;
            d.Colors[(u8)CT::SuccessSubtle]    = Color(0x8C, 0xE0, 0x3C, 30);
            d.Colors[(u8)CT::Warning]          = Tokens::Orange;
            d.Colors[(u8)CT::WarningSubtle]    = Color(0xF9, 0x75, 0x01, 30);
            d.Colors[(u8)CT::Danger]           = Tokens::Red;
            d.Colors[(u8)CT::DangerSubtle]     = Color(0xE5, 0x38, 0x3B, 34);
            d.Colors[(u8)CT::Info]             = Tokens::Cyan;
            d.Colors[(u8)CT::InfoSubtle]       = Color(0x22, 0xA6, 0xF2, 30);
            // Must stay translucent (< 255 alpha) per LoopUI #58 theme validation contract
            d.Colors[(u8)CT::Hover]            = Color(255, 255, 255, 15);
            d.Colors[(u8)CT::Pressed]          = Color(255, 255, 255, 26);
            d.Colors[(u8)CT::Selection]        = Color(0xFF, 0xFA, 0x00, 40);
            d.Colors[(u8)CT::FocusRing]        = Tokens::Yellow;
            d.Colors[(u8)CT::Scrim]            = Color(6, 7, 9, 184);
            d.Colors[(u8)CT::ControlTrack]     = Color(0x23252A);
            d.Colors[(u8)CT::ControlThumb]     = Tokens::Yellow;

            using El = UI::Theme::Elevation;
            d.Shadows[(u8)El::None]     = {};
            d.Shadows[(u8)El::Control]  = {};
            d.Shadows[(u8)El::Raised]   = {
                .Ambient = { Color(0, 0, 0, 72), 12.0f, 0.0f, 4.0f, 0.0f },
            };
            d.Shadows[(u8)El::Floating] = {
                .Ambient = { Color(0, 0, 0, 118), 24.0f, 0.0f, 10.0f, 0.0f },
            };
            return d;
        }();
        return def;
    }

    const UI::Theme::Definition& LightThemeDefinition()
    {
        static const UI::Theme::Definition def = []()
        {
            UI::Theme::Definition d = {};
            SStr_Copy(d.Name, S("Endfield Mineral Paper"));
            d.Appearance = UI::Theme::Appearance::Light;
            d.FontSize = 13;
            SStr_Copy(d.FontFamily, S("system-ui"));
            SStr_Copy(d.MonoFontFamily, S("Consolas"));
            d.Radii = { 0, 0, 0 };
            d.FollowsAccent = false;

            using CT = UI::Theme::ColorToken;
            d.Colors[(u8)CT::Background]       = Tokens::LightBg;
            d.Colors[(u8)CT::SurfaceSunken]    = Tokens::LightWell;
            d.Colors[(u8)CT::Surface]          = Tokens::LightPanel;
            d.Colors[(u8)CT::SurfaceSubtle]    = Tokens::LightWell;
            d.Colors[(u8)CT::SurfaceControl]   = Tokens::LightField;
            d.Colors[(u8)CT::SurfaceRaised]    = Tokens::LightControl;
            d.Colors[(u8)CT::Text]             = Tokens::LightText;
            d.Colors[(u8)CT::TextSecondary]    = Tokens::LightSecondary;
            d.Colors[(u8)CT::TextMuted]        = Tokens::LightSteel;
            d.Colors[(u8)CT::BorderSubtle]     = Tokens::LightSep;
            d.Colors[(u8)CT::Border]           = Tokens::LightRing;
            d.Colors[(u8)CT::BorderHover]      = Tokens::LightRingFld;
            d.Colors[(u8)CT::BorderFocus]      = Tokens::NearBlack;
            d.Colors[(u8)CT::BorderStrong]     = Color(0x888982);
            d.Colors[(u8)CT::BorderHighlight]  = Color(0, 0, 0, 0);
            d.Colors[(u8)CT::Accent]           = Tokens::YellowLow;
            d.Colors[(u8)CT::AccentSubtle]     = Color(0xE9, 0xCF, 0x12, 42);
            d.Colors[(u8)CT::AccentForeground] = Tokens::NearBlack;
            d.Colors[(u8)CT::Success]          = Tokens::GreenInkLight;
            d.Colors[(u8)CT::SuccessSubtle]    = Color(0x2F, 0x7D, 0x0F, 24);
            d.Colors[(u8)CT::Warning]          = Tokens::OrangeInkLight;
            d.Colors[(u8)CT::WarningSubtle]    = Color(0xBF, 0x51, 0x00, 24);
            d.Colors[(u8)CT::Danger]           = Tokens::RedInkLight;
            d.Colors[(u8)CT::DangerSubtle]     = Color(0xC4, 0x23, 0x27, 24);
            d.Colors[(u8)CT::Info]             = Tokens::CyanInkLight;
            d.Colors[(u8)CT::InfoSubtle]       = Color(0x09, 0x72, 0xB2, 24);
            // Must stay translucent (< 255 alpha) per LoopUI #58 theme validation contract
            d.Colors[(u8)CT::Hover]            = Color(18, 18, 18, 13);
            d.Colors[(u8)CT::Pressed]          = Color(18, 18, 18, 24);
            d.Colors[(u8)CT::Selection]        = Color(0xE9, 0xCF, 0x12, 50);
            d.Colors[(u8)CT::FocusRing]        = Tokens::NearBlack;
            d.Colors[(u8)CT::Scrim]            = Color(15, 15, 14, 146);
            d.Colors[(u8)CT::ControlTrack]     = Color(0xD3D4CE);
            d.Colors[(u8)CT::ControlThumb]     = Tokens::NearBlack;

            using El = UI::Theme::Elevation;
            d.Shadows[(u8)El::None]     = {};
            d.Shadows[(u8)El::Control]  = {};
            d.Shadows[(u8)El::Raised]   = {
                .Ambient = { Color(18, 18, 16, 26), 10.0f, 0.0f, 3.0f, 0.0f },
            };
            d.Shadows[(u8)El::Floating] = {
                .Ambient = { Color(18, 18, 16, 48), 22.0f, 0.0f, 8.0f, 0.0f },
            };
            return d;
        }();
        return def;
    }

    void RegisterFonts(SArena* permanentArena)
    {
        if (g_fontsRegistered) return;
        g_fontsRegistered = true;

        // EndfieldHUD authoritative font bundle on local workstation
        LoadAndRegisterFontFile(permanentArena, S("D:/github/EndfieldHUD/Resources/Fonts/HarmonyOS_Sans_Light.ttf"));
        const bool hReg = LoadAndRegisterFontFile(permanentArena, S("D:/github/EndfieldHUD/Resources/Fonts/HarmonyOS_Sans_Regular.ttf"));
        LoadAndRegisterFontFile(permanentArena, S("D:/github/EndfieldHUD/Resources/Fonts/HarmonyOS_Sans_Medium.ttf"));
        LoadAndRegisterFontFile(permanentArena, S("D:/github/EndfieldHUD/Resources/Fonts/HarmonyOS_Sans_Bold.ttf"));
        const bool nReg = LoadAndRegisterFontFile(permanentArena, S("D:/github/EndfieldHUD/Resources/Fonts/NotoSansSC.ttf"));

        g_hasHarmony = hReg;
        g_hasNotoSc = nReg;

        if (hReg)
        {
            SStr_Copy(g_displayFont, S("HarmonyOS Sans"));
        }
        if (nReg)
        {
            SStr_Copy(g_cjkFont, S("Noto Sans SC"));
        }

        // Default boot language is Simplified Chinese (ZhCN): Noto Sans SC provides authored SC glyphs + tabular digits + generous CJK line boxes
        g_chineseTypographyActive = true;
        if (nReg)
        {
            SStr_Copy(g_uiFont, S("Noto Sans SC"));
            UI::Settings::SetTypography(S("Noto Sans SC"), 13);
        }
        else if (hReg)
        {
            SStr_Copy(g_uiFont, S("HarmonyOS Sans"));
            UI::Settings::SetTypography(S("HarmonyOS Sans"), 13);
        }

        UI::Settings::SetRoundedCornersEnabled(false);
        UI::Settings::SetFrostedLayersEnabled(false);
    }

    void SetLanguageTypography(bool useChinese)
    {
        if (!g_fontsRegistered) return;
        if (g_chineseTypographyActive == useChinese) return;
        g_chineseTypographyActive = useChinese;

        if (useChinese)
        {
            const SChar* target = g_hasNotoSc ? S("Noto Sans SC") : (g_hasHarmony ? S("HarmonyOS Sans") : S("Microsoft YaHei UI"));
            SStr_Copy(g_uiFont, target);
            UI::Settings::SetTypography(target, 13);
        }
        else
        {
            const SChar* target = g_hasHarmony ? S("HarmonyOS Sans") : (g_hasNotoSc ? S("Noto Sans SC") : S("Segoe UI"));
            SStr_Copy(g_uiFont, target);
            UI::Settings::SetTypography(target, 13);
        }
    }

    bool HasCjk(const SChar* text)
    {
        if (!text) return false;
        for (const SChar* p = text; *p != u'\0'; ++p)
        {
            const u16 ch = (u16)*p;
            if ((ch >= 0x2E80u && ch <= 0x9FFFu)
                || (ch >= 0xF900u && ch <= 0xFAFFu)
                || (ch >= 0xFE30u && ch <= 0xFFEFu))
            {
                return true;
            }
        }
        return false;
    }

    const SChar* UiFontFamily()
    {
        return g_uiFont;
    }

    const SChar* DisplayFontFamily()
    {
        return g_displayFont;
    }

    const SChar* CjkFontFamily()
    {
        return g_cjkFont;
    }

    const SChar* MonoFontFamily()
    {
        return g_monoFont;
    }

    const SChar* FontForText(const SChar* text, bool preferMono)
    {
        if (HasCjk(text)) return g_cjkFont;
        return preferMono ? g_monoFont : g_displayFont;
    }

    void DrawChamferPlate(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx, bool topHighlight)
    {
        const u32 avgLum = ((u32)topColor.R + (u32)topColor.G + (u32)topColor.B) / 3u;
        const Color spec = topHighlight
            ? Color(255, 255, 255, 196)
            : (avgLum < 128u ? Color(255, 255, 255, 18) : Color(255, 255, 255, 185));
        DrawChamferPlateInternal(rect, topColor, bottomColor, borderColor, cutPx, spec);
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
            pb.MoveTo(offset, y1)
              .LineTo(offset + 1.35f, y1)
              .LineTo(offset + 1.35f + fh, y0)
              .LineTo(offset + fh, y0)
              .Close();
        }
        Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(stripeColor));
        Renderer::PopClipRect();
    }

    void DrawLCorner(Rect32 rect, Color color, i32 len, bool allFour)
    {
        if (rect.Right - rect.Left < len * 2 || rect.Bottom - rect.Top < len * 2) return;
        // Top-Left L-corner (EndfieldHUD StatPlate signature)
        Renderer::FillRect({ rect.Left, rect.Top, rect.Left + len, rect.Top + 1 }, color);
        Renderer::FillRect({ rect.Left, rect.Top, rect.Left + 1, rect.Top + len }, color);
        if (allFour)
        {
            // Top-Right
            Renderer::FillRect({ rect.Right - len, rect.Top, rect.Right, rect.Top + 1 }, color);
            Renderer::FillRect({ rect.Right - 1, rect.Top, rect.Right, rect.Top + len }, color);
            // Bottom-Left
            Renderer::FillRect({ rect.Left, rect.Bottom - 1, rect.Left + len, rect.Bottom }, color);
            Renderer::FillRect({ rect.Left, rect.Bottom - len, rect.Left + 1, rect.Bottom }, color);
            // Bottom-Right
            Renderer::FillRect({ rect.Right - len, rect.Bottom - 1, rect.Right, rect.Bottom }, color);
            Renderer::FillRect({ rect.Right - 1, rect.Bottom - len, rect.Right, rect.Bottom }, color);
        }
    }

    void DrawTriStrip(Rect32 rect)
    {
        const i32 h = rect.Bottom - rect.Top;
        if (h < 3 || rect.Right <= rect.Left) return;
        const i32 b1 = rect.Top + h / 3;
        const i32 b2 = rect.Top + (h * 2) / 3;
        Renderer::FillRect({ rect.Left, rect.Top, rect.Right, b1 }, Tokens::TriMagenta);
        Renderer::FillRect({ rect.Left, b1, rect.Right, b2 }, Tokens::TriMint);
        Renderer::FillRect({ rect.Left, b2, rect.Right, rect.Bottom }, Tokens::TriYellow);
    }

    void RenderDarkChamferPanel(UI::Element* el)
    {
        const bool dark = IsDark();
        const Color top = dark ? Color(0x1C1E22) : Color(0xF8F8F4);
        const Color bot = dark ? Color(0x16171B) : Color(0xEFEFE9);
        const Color spec = dark ? Color(255, 255, 255, 17) : Color(255, 255, 255, 220);
        DrawChamferPlateInternal(el->Geometry.BorderRect, top, bot, RingColor(), 11.0f, spec);
    }

    void RenderStatPlateBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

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
        DrawChamferPlateInternal(r, top, bot, ring, 10.0f, Color(255, 255, 255, specAlpha));
    }

    void RenderMineralCardBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

        Color top = Color::Lerp(Tokens::PlateHigh, Color(0xF3F4EF), hot * 0.65f);
        Color bot = Color::Lerp(Tokens::PlateLow, Tokens::PlateMid, hot * 0.55f);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, Tokens::PlateMid, act * 0.6f);
            bot = Color::Lerp(bot, Color(0xBCBDB8), act * 0.5f);
        }

        const Color ring = Color::Lerp(Tokens::PlateBorder, Color(0x757670), hot * 0.8f);
        const u8 specAlpha = (u8)(195.0f + hot * 45.0f - act * 40.0f);
        DrawChamferPlateInternal(r, top, bot, ring, 10.0f, Color(255, 255, 255, specAlpha));

        // 3px Left tactical spine: smoothly expands (inset 7 -> 4) and darkens (#2D2E2B -> #111111) with top yellow pip on hover
        const i32 insetY = (i32)roundf(7.0f - hot * 3.0f);
        if (r.Bottom - r.Top > insetY * 2 + 6)
        {
            const Color spine = Color::Lerp(Color(0x2D2E2B), Tokens::NearBlack, hot);
            Renderer::FillRect({ r.Left, r.Top + insetY, r.Left + 3, r.Bottom - insetY }, spine);
            if (hot > 0.05f)
            {
                const u8 pipAlpha = (u8)roundf(hot * 255.0f);
                Renderer::FillRect({ r.Left, r.Top + insetY, r.Left + 3, r.Top + insetY + 3 },
                    Color(Tokens::YellowLow.R, Tokens::YellowLow.G, Tokens::YellowLow.B, pipAlpha));
            }
        }
    }

    void RenderPrimaryYellowBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

        Color top = Color::Lerp(Tokens::YellowHigh, Color(0xFFFF96), hot * 0.45f);
        Color bot = Color::Lerp(Tokens::YellowLow, Tokens::Yellow, hot * 0.40f);
        u8 specAlpha = (u8)(196.0f + hot * 44.0f);

        if (act > 0.02f)
        {
            top = Color::Lerp(top, Tokens::YellowLow, act * 0.85f);
            bot = Color::Lerp(bot, Color(0xC6AE0D), act * 0.85f);
            specAlpha = (u8)((f32)specAlpha * (1.0f - act * 0.70f));
        }

        DrawChamferPlateInternal(r, top, bot, Tokens::NearBlack, 9.0f, Color(255, 255, 255, specAlpha));

        // Tactile press top inner damping line
        if (act > 0.15f && r.Right - r.Left > 14)
        {
            const u8 pressAlpha = (u8)roundf(act * 52.0f);
            Renderer::FillRect({ r.Left + 1, r.Top + 1, r.Right - 10, r.Top + 2 }, Color(17, 17, 17, pressAlpha));
        }

        // EndfieldHUD primary button signature: 4x4 #111111 registration pixel near bottom-left (+1px micro-step on hover)
        if (r.Right - r.Left > 20 && r.Bottom - r.Top > 16)
        {
            const i32 notchX = r.Left + 4 + (hot > 0.45f ? 1 : 0);
            Renderer::FillRect({ notchX, r.Bottom - 8, notchX + 4, r.Bottom - 4 }, Tokens::NearBlack);
        }
    }

    void RenderConfirmBandBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const i32 w = r.Right - r.Left;
        const i32 h = r.Bottom - r.Top;
        if (w <= 16 || h <= 16) return;

        Renderer::FillGradient(r, { Color(0x17, 0x18, 0x1C, 248), Color(0x11, 0x12, 0x15, 250), 90.0f });
        const i32 margin = w / 28;

        // Top & bottom 1px structural hairlines + reinforced 64x2 Signal Yellow lead
        Renderer::FillRect({ r.Left + margin, r.Top, r.Right - margin, r.Top + 1 }, Color(255, 250, 0, 165));
        if (r.Left + margin + 64 < r.Right - margin)
        {
            Renderer::FillRect({ r.Left + margin, r.Top, r.Left + margin + 64, r.Top + 2 }, Tokens::Yellow);
        }
        Renderer::FillRect({ r.Left + margin, r.Bottom - 1, r.Right - margin, r.Bottom }, Color(255, 255, 255, 64));

        // Double vertical Signal Yellow tactical bars
        if (h > 36)
        {
            Renderer::FillRect({ r.Left + 18, r.Top + 16, r.Left + 22, r.Bottom - 16 }, Tokens::Yellow);
            Renderer::FillRect({ r.Left + 26, r.Top + 16, r.Left + 28, r.Bottom - 16 }, Tokens::YellowLow);
        }

        // Subtle Endfield top-right hazard hatch accent
        if (w > 240 && h > 28)
        {
            DrawDiagonalHatch({ r.Right - margin - 52, r.Top + 6, r.Right - margin, r.Top + 13 }, Color(255, 250, 0, 34), 4.5f);
        }
    }

    void RenderToolbarPillBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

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

        DrawChamferPlateInternal(r, fill, fill, border, 5.0f, spec);
    }

    void RenderActiveModeBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

        Color top = dark
            ? Color::Lerp(Color(0x272A31), Color(0x2F333B), hot)
            : Color::Lerp(Color(0xFFFFFF), Color(0xFFFFFF), hot);
        Color bot = dark
            ? Color::Lerp(Color(0x1E2026), Color(0x24272E), hot)
            : Color::Lerp(Color(0xECECE5), Color(0xE4E4DC), hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, bot, act * 0.55f);
        }

        const Color border = dark ? Color(0x464A54) : Color(0x9E9D95);
        const Color spec = dark ? Color(255, 255, 255, 24) : Color(255, 255, 255, 235);
        DrawChamferPlateInternal(r, top, bot, border, 5.0f, spec);

        // Crisp 2px Signal Yellow bottom focal bar (preserves 80%+ greyscale restraint while reading active instantly)
        const i32 insetX = (i32)roundf(4.0f - hot * 2.0f);
        if (r.Right - r.Left > insetX * 2 + 4 && r.Bottom - r.Top > 6)
        {
            const Color barCol = dark ? Tokens::Yellow : Tokens::YellowLow;
            Renderer::FillRect({ r.Left + insetX, r.Bottom - 2, r.Right - insetX, r.Bottom }, barCol);
        }
    }

    void RenderActiveOverlayBtnBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

        Color top = dark
            ? Color::Lerp(Color(0x212830), Color(0x27303A), hot)
            : Color::Lerp(Color(0xF5FAFD), Color(0xFFFFFF), hot);
        Color bot = dark
            ? Color::Lerp(Color(0x181E24), Color(0x1E252D), hot)
            : Color::Lerp(Color(0xE6F0F6), Color(0xDCEAF3), hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, bot, act * 0.5f);
        }

        const Color border = dark ? Color(0x2D526B) : Color(0x83B2D0);
        const Color spec = dark ? Color(255, 255, 255, 20) : Color(255, 255, 255, 220);
        DrawChamferPlateInternal(r, top, bot, border, 5.0f, spec);

        const i32 insetX = (i32)roundf(4.0f - hot * 2.0f);
        if (r.Right - r.Left > insetX * 2 + 4 && r.Bottom - r.Top > 6)
        {
            Renderer::FillRect({ r.Left + insetX, r.Bottom - 2, r.Right - insetX, r.Bottom }, CyanInk());
        }
    }

    void RenderWatchlistRowBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Clamp01(el->State.SampleHotT());
        const f32 act = Clamp01(el->State.SampleActiveT());

        Color top = dark
            ? Color::Lerp(Tokens::DarkWell, Color(0x1E2025), hot)
            : Color::Lerp(Tokens::LightWell, Color(0xF9F9F5), hot);
        Color bot = dark
            ? Color::Lerp(Tokens::DarkWell, Color(0x191B1F), hot)
            : Color::Lerp(Tokens::LightWell, Color(0xF1F1EB), hot);
        if (act > 0.01f)
        {
            top = Color::Lerp(top, WellBg(), act * 0.6f);
        }

        const Color border = Color::Lerp(SubtleRingColor(), RingColor(), hot);
        const Color spec = hot > 0.05f
            ? (dark ? Color(255, 255, 255, (u8)roundf(hot * 16.0f)) : Color(255, 255, 255, (u8)roundf(hot * 190.0f)))
            : Color(0, 0, 0, 0);
        DrawChamferPlateInternal(r, top, bot, border, 6.0f, spec);

        if (hot > 0.04f && r.Bottom - r.Top > 12)
        {
            const u8 spineA = (u8)roundf(hot * 170.0f);
            const Color spineCol = dark ? Color(142, 145, 150, spineA) : Color(89, 90, 86, spineA);
            Renderer::FillRect({ r.Left, r.Top + 5, r.Left + 2, r.Bottom - 5 }, spineCol);
        }
    }

    void RenderWatchlistActiveRowBg(UI::Element* el)
    {
        const Rect32 r = el->Geometry.BorderRect;
        const bool dark = IsDark();
        const f32 hot = Clamp01(el->State.SampleHotT());

        // Crisp elevated neutral surface (zero muddy olive veil) + razor 3px Signal Yellow spine
        const Color top = dark
            ? Color::Lerp(Color(0x23252B), Color(0x292C33), hot * 0.6f)
            : Color::Lerp(Color(0xFFFFFF), Color(0xFFFFFF), hot * 0.6f);
        const Color bot = dark
            ? Color::Lerp(Color(0x1B1D22), Color(0x202228), hot * 0.6f)
            : Color::Lerp(Color(0xF0F0E9), Color(0xEAEAE2), hot * 0.6f);
        const Color border = dark ? Color(0x434750) : Color(0xA6A59D);
        const Color spec = dark ? Color(255, 255, 255, 22) : Color(255, 255, 255, 235);

        DrawChamferPlateInternal(r, top, bot, border, 6.0f, spec);

        if (r.Bottom - r.Top > 6)
        {
            const Color spine = dark ? Tokens::Yellow : Tokens::YellowLow;
            Renderer::FillRect({ r.Left, r.Top + 2, r.Left + 3, r.Bottom - 2 }, spine);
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
            UI::BeginContainer(S("title_row"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Row()
                .AlignItems(UI::AlignItems::Baseline)
                .Gap(8));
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

            const u32 slot = g_rulePayloadCursor++ & 15u;
            g_rulePayloads[slot].RuleElementId = ruleEl.ID.Value;
            SStr_Copy(g_rulePayloads[slot].Counter, counterText ? counterText : S(""));
        }
        UI::EndContainer();
    }

    void BuildStatPlate(const SChar* id, const SChar* label, const SChar* valueText, Color valueColor, const SChar* subText, Color subColor, bool highlightCorner)
    {
        // 66px row height aligns 1:1 with BuildEquitySparkline; Padding(5,12,5,13) yields 56px inner vertical budget
        // which cleanly accommodates Noto Sans SC CJK line boxes (15 + 24 + 15 = 54px) with zero clipping.
        UI::BeginContainer(id, UI::ElementOptions{}
            .FlexGrow(1)
            .MinWidth(UI::SizePixels(140))
            .Height(UI::SizePixels(66))
            .Column()
            .JustifyContent(UI::JustifyContent::SpaceBetween)
            .Padding(UI::Padding(5, 12, 5, 13))
            .Hoverable()
            .SuppressInteractionOverlays()
            .PixelSnapping(false)
            .RenderBackground(RenderStatPlateBg)
            .RenderForeground(highlightCorner ? RenderStatPlateAccentFg : RenderStatPlateNormalFg));
        {
            UI::Text(S("lbl"), SString_FromCStr(UI::GetArena(), label),
                UI::TextOptions{}
                    .Width(UI::SizeFill())
                    .FontSize(10)
                    .FontFamily(FontForText(label, true))
                    .FontColor(SteelText())
                    .TextWrap(UI::TextWrap::NoWrap)
                    .TextOverflow(Renderer::TextOverflow::Ellipsis));

            UI::Text(S("val"), SString_FromCStr(UI::GetArena(), valueText),
                UI::TextOptions{}
                    .Width(UI::SizeFill())
                    .FontSize(18)
                    .Bold()
                    .FontFamily(FontForText(valueText, false))
                    .FontColor(valueColor)
                    .TextWrap(UI::TextWrap::NoWrap)
                    .TextOverflow(Renderer::TextOverflow::Ellipsis));

            UI::Text(S("sub"), SString_FromCStr(UI::GetArena(), subText),
                UI::TextOptions{}
                    .Width(UI::SizeFill())
                    .FontSize(10)
                    .FontFamily(FontForText(subText, true))
                    .FontColor(subColor)
                    .TextWrap(UI::TextWrap::NoWrap)
                    .TextOverflow(Renderer::TextOverflow::Ellipsis));
        }
        UI::EndContainer();
    }
}
