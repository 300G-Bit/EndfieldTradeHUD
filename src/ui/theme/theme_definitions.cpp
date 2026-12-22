#include "loopui/loopui.h"
#include "ui/theme/endfield_theme.h"

namespace Endfield
{
    namespace
    {
        bool g_fontsRegistered = false;
        bool g_hasHarmony = false;
        bool g_hasNotoSc = false;
        bool g_chineseTypographyActive = true;

        Font::Family g_uiFont = Font::SystemUI;
        Font::Family g_displayFont = Font::SystemUI;
        Font::Family g_cjkFont = Font::SystemUI;
        Font::Family g_monoFont = Font::Monospace;

        bool LoadAndRegisterFontFile(SArena* permanentArena, const SChar* path)
        {
            if (!FileSystem::Exists(path)) return false;
            u8* data = nullptr;
            u64 size = 0;
            if (!FileSystem::ReadEntireFile(path, permanentArena, &data, &size, 32ull * 1024ull * 1024ull) || !data || size == 0)
                return false;
            return Renderer::RegisterFontData(data, (u32)size);
        }

        bool LoadFontWithFallback(SArena* permanentArena, const SChar* exeDir, const SChar* relAssetPath)
        {
            if (!relAssetPath || relAssetPath[0] == u'\0') return false;
            if (exeDir && exeDir[0] != u'\0')
            {
                SChar fullPath[FileSystem::MaxPathLength] = {};
                if (FileSystem::JoinPath(exeDir, relAssetPath, fullPath, FileSystem::MaxPathLength) &&
                    LoadAndRegisterFontFile(permanentArena, fullPath))
                {
                    return true;
                }
            }
            return LoadAndRegisterFontFile(permanentArena, relAssetPath);
        }
    } // namespace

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

    Color AccentText()
    {
        return IsDark() ? Tokens::Yellow : Tokens::AmberInkLight;
    }

    Color AccentBorder()
    {
        return IsDark() ? Tokens::Yellow : Tokens::AmberBorderLight;
    }

    Color PositiveInk()
    {
        return IsDark() ? Tokens::Green : Tokens::GreenInkLight;
    }

    Color PositiveText()
    {
        return IsDark() ? Tokens::Green : Tokens::PositiveTextLight;
    }

    Color PositiveBorder()
    {
        return IsDark() ? Tokens::Green : Tokens::GreenInkLight;
    }

    Color NegativeInk()
    {
        return IsDark() ? Tokens::Red : Tokens::RedInkLight;
    }

    Color NegativeText()
    {
        return IsDark() ? Tokens::NegativeTextDark : Tokens::NegativeTextLight;
    }

    Color NegativeBorder()
    {
        return IsDark() ? Tokens::Red : Tokens::RedInkLight;
    }

    Color CyanInk()
    {
        return IsDark() ? Tokens::Cyan : Tokens::CyanInkLight;
    }

    Color CyanText()
    {
        return IsDark() ? Tokens::Cyan : Tokens::TealInkLight;
    }

    Color InfoText()
    {
        return IsDark() ? Tokens::Cyan : Tokens::TealInkLight;
    }

    Color CyanBorder()
    {
        return IsDark() ? Tokens::Cyan : Tokens::CyanInkLight;
    }

    Color WarningInk()
    {
        return IsDark() ? Tokens::Orange : Tokens::OrangeInkLight;
    }

    Color WarningText()
    {
        return IsDark() ? Tokens::Orange : Tokens::WarningTextLight;
    }

    Color MintText()
    {
        return IsDark() ? Tokens::TriMint : Tokens::MintInkLight;
    }

    Color ModalScrim()
    {
        return IsDark() ? Color(0, 0, 0, 155) : Color(16, 18, 22, 115);
    }

    Color ChartBg()
    {
        return IsDark() ? Color(0x131416) : Color(0xEDEDEA);
    }

    Color ChartBadgeBg()
    {
        return IsDark() ? Tokens::CounterBg : Color(0xF6F6F2);
    }

    Color ChartBadgeText()
    {
        return IsDark() ? Tokens::MicroTagText : Tokens::LightTitle;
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
            d.FontFamily = Font::SystemUI;
            d.MonoFontFamily = Font::FamilyOf(S("Consolas"));
            d.Radii = {0, 0};
            d.FollowsAccent = false;

            using CT = UI::Theme::ColorToken;
            d.Colors[(u8)CT::Background] = Tokens::DarkBg;
            d.Colors[(u8)CT::SurfaceSunken] = Tokens::DarkWell;
            d.Colors[(u8)CT::Surface] = Tokens::DarkPanel;
            d.Colors[(u8)CT::SurfaceSubtle] = Tokens::DarkWell;
            d.Colors[(u8)CT::SurfaceControl] = Tokens::DarkControl;
            d.Colors[(u8)CT::SurfaceRaised] = Tokens::DarkControl;
            d.Colors[(u8)CT::Text] = Tokens::DarkText;
            d.Colors[(u8)CT::TextSecondary] = Tokens::DarkSecondary;
            d.Colors[(u8)CT::TextMuted] = Tokens::DarkSteel;
            d.Colors[(u8)CT::BorderSubtle] = Tokens::DarkSep;
            d.Colors[(u8)CT::Border] = Tokens::DarkRing;
            d.Colors[(u8)CT::BorderHover] = Tokens::DarkRingFld;
            d.Colors[(u8)CT::BorderFocus] = Tokens::Yellow;
            d.Colors[(u8)CT::BorderStrong] = Color(0x4A4E57);
            d.Colors[(u8)CT::BorderHighlight] = Color(0, 0, 0, 0);
            d.Colors[(u8)CT::Accent] = Tokens::Yellow;
            d.Colors[(u8)CT::AccentSubtle] = Color(0xFF, 0xFA, 0x00, 30);
            d.Colors[(u8)CT::AccentForeground] = Tokens::NearBlack;
            d.Colors[(u8)CT::Success] = Tokens::Green;
            d.Colors[(u8)CT::SuccessSubtle] = Color(0x8C, 0xE0, 0x3C, 30);
            d.Colors[(u8)CT::Warning] = Tokens::Orange;
            d.Colors[(u8)CT::WarningSubtle] = Color(0xF9, 0x75, 0x01, 30);
            d.Colors[(u8)CT::Danger] = Tokens::Red;
            d.Colors[(u8)CT::DangerSubtle] = Color(0xE5, 0x38, 0x3B, 34);
            d.Colors[(u8)CT::Info] = Tokens::Cyan;
            d.Colors[(u8)CT::InfoSubtle] = Color(0x22, 0xA6, 0xF2, 30);
            // Must stay translucent (< 255 alpha) per LoopUI #58 theme validation contract
            d.Colors[(u8)CT::Hover] = Color(255, 255, 255, 15);
            d.Colors[(u8)CT::Pressed] = Color(255, 255, 255, 26);
            d.Colors[(u8)CT::Selection] = Color(0xFF, 0xFA, 0x00, 40);
            d.Colors[(u8)CT::FocusRing] = Tokens::Yellow;
            d.Colors[(u8)CT::Scrim] = Color(6, 7, 9, 184);
            d.Colors[(u8)CT::ControlTrack] = Color(0x282B32);
            d.Colors[(u8)CT::ControlThumb] = Color(0x9EA2AB);

            using El = UI::Theme::Elevation;
            d.Shadows[(u8)El::None] = {};
            d.Shadows[(u8)El::Control] = {};
            d.Shadows[(u8)El::Raised] = {
                .Ambient = {Color(0, 0, 0, 72), 12.0f, 0.0f, 4.0f, 0.0f},
            };
            d.Shadows[(u8)El::Floating] = {
                .Ambient = {Color(0, 0, 0, 118), 24.0f, 0.0f, 10.0f, 0.0f},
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
            d.FontFamily = Font::SystemUI;
            d.MonoFontFamily = Font::FamilyOf(S("Consolas"));
            d.Radii = {0, 0};
            d.FollowsAccent = false;

            using CT = UI::Theme::ColorToken;
            d.Colors[(u8)CT::Background] = Tokens::LightBg;
            d.Colors[(u8)CT::SurfaceSunken] = Tokens::LightWell;
            d.Colors[(u8)CT::Surface] = Tokens::LightPanel;
            d.Colors[(u8)CT::SurfaceSubtle] = Tokens::LightWell;
            d.Colors[(u8)CT::SurfaceControl] = Tokens::LightField;
            d.Colors[(u8)CT::SurfaceRaised] = Tokens::LightControl;
            d.Colors[(u8)CT::Text] = Tokens::LightText;
            d.Colors[(u8)CT::TextSecondary] = Tokens::LightSecondary;
            d.Colors[(u8)CT::TextMuted] = Tokens::LightSteel;
            d.Colors[(u8)CT::BorderSubtle] = Tokens::LightSep;
            d.Colors[(u8)CT::Border] = Tokens::LightRing;
            d.Colors[(u8)CT::BorderHover] = Tokens::LightRingFld;
            d.Colors[(u8)CT::BorderFocus] = Tokens::NearBlack;
            d.Colors[(u8)CT::BorderStrong] = Color(0x888982);
            d.Colors[(u8)CT::BorderHighlight] = Color(0, 0, 0, 0);
            d.Colors[(u8)CT::Accent] = Tokens::YellowLow;
            d.Colors[(u8)CT::AccentSubtle] = Color(0xE9, 0xCF, 0x12, 42);
            d.Colors[(u8)CT::AccentForeground] = Tokens::NearBlack;
            d.Colors[(u8)CT::Success] = Tokens::GreenInkLight;
            d.Colors[(u8)CT::SuccessSubtle] = Color(0x2F, 0x7D, 0x0F, 24);
            d.Colors[(u8)CT::Warning] = Tokens::OrangeInkLight;
            d.Colors[(u8)CT::WarningSubtle] = Color(0xBF, 0x51, 0x00, 24);
            d.Colors[(u8)CT::Danger] = Tokens::RedInkLight;
            d.Colors[(u8)CT::DangerSubtle] = Color(0xC4, 0x23, 0x27, 24);
            d.Colors[(u8)CT::Info] = Tokens::CyanInkLight;
            d.Colors[(u8)CT::InfoSubtle] = Color(0x09, 0x72, 0xB2, 24);
            // Must stay translucent (< 255 alpha) per LoopUI #58 theme validation contract
            d.Colors[(u8)CT::Hover] = Color(18, 18, 18, 13);
            d.Colors[(u8)CT::Pressed] = Color(18, 18, 18, 24);
            d.Colors[(u8)CT::Selection] = Color(0xE9, 0xCF, 0x12, 50);
            d.Colors[(u8)CT::FocusRing] = Tokens::NearBlack;
            d.Colors[(u8)CT::Scrim] = Color(15, 15, 14, 146);
            d.Colors[(u8)CT::ControlTrack] = Color(0xCFD0C9);
            d.Colors[(u8)CT::ControlThumb] = Color(0x787A73);

            using El = UI::Theme::Elevation;
            d.Shadows[(u8)El::None] = {};
            d.Shadows[(u8)El::Control] = {};
            d.Shadows[(u8)El::Raised] = {
                .Ambient = {Color(18, 18, 16, 18), 8.0f, 0.0f, 2.0f, 0.0f},
            };
            d.Shadows[(u8)El::Floating] = {
                .Ambient = {Color(18, 18, 16, 28), 14.0f, 0.0f, 5.0f, 0.0f},
            };
            return d;
        }();
        return def;
    }

    void RegisterFonts(SArena* permanentArena, const SChar* exeDir)
    {
        if (g_fontsRegistered) return;
        g_fontsRegistered = true;

        // Probe exe-relative <exeDir>/assets/fonts first, then CWD-relative assets/fonts, else OS built-in fonts
        LoadFontWithFallback(permanentArena, exeDir, S("assets/fonts/HarmonyOS_Sans_Light.ttf"));
        const bool hReg = LoadFontWithFallback(permanentArena, exeDir, S("assets/fonts/HarmonyOS_Sans_Regular.ttf"));
        LoadFontWithFallback(permanentArena, exeDir, S("assets/fonts/HarmonyOS_Sans_Medium.ttf"));
        LoadFontWithFallback(permanentArena, exeDir, S("assets/fonts/HarmonyOS_Sans_Bold.ttf"));
        const bool nReg = LoadFontWithFallback(permanentArena, exeDir, S("assets/fonts/NotoSansSC.ttf"));

        g_hasHarmony = hReg;
        g_hasNotoSc = nReg;

        g_displayFont = Font::FamilyOf(hReg ? S("HarmonyOS Sans") : S("Segoe UI"));
        g_cjkFont = Font::FamilyOf(nReg ? S("Noto Sans SC") : S("Microsoft YaHei UI"));
        g_monoFont = Font::FamilyOf(S("Consolas"));

        // Default boot language is Simplified Chinese (ZhCN): Noto Sans SC provides authored SC glyphs + tabular digits + generous CJK line boxes
        g_chineseTypographyActive = true;
        if (nReg)
        {
            g_uiFont = g_cjkFont;
            UI::Settings::SetTypography(g_uiFont, 13);
        }
        else if (hReg)
        {
            g_uiFont = g_displayFont;
            UI::Settings::SetTypography(g_uiFont, 13);
        }
        else
        {
            g_uiFont = g_cjkFont;
        }

        UI::Settings::SetRoundedCornersEnabled(false);
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Solid);
    }

    void SetLanguageTypography(bool useChinese)
    {
        if (!g_fontsRegistered) return;
        if (g_chineseTypographyActive == useChinese) return;
        g_chineseTypographyActive = useChinese;

        if (useChinese)
        {
            g_uiFont = g_hasNotoSc ? g_cjkFont : (g_hasHarmony ? g_displayFont : g_cjkFont);
            UI::Settings::SetTypography(g_uiFont, 13);
        }
        else
        {
            g_uiFont = g_hasHarmony ? g_displayFont : (g_hasNotoSc ? g_cjkFont : g_displayFont);
            UI::Settings::SetTypography(g_uiFont, 13);
        }
    }

    bool HasCjk(const SChar* text)
    {
        if (!text) return false;
        for (const SChar* p = text; *p != u'\0'; ++p)
        {
            const u16 ch = (u16)*p;
            if ((ch >= 0x2E80u && ch <= 0x9FFFu) || (ch >= 0xF900u && ch <= 0xFAFFu) || (ch >= 0xFE30u && ch <= 0xFFEFu))
            {
                return true;
            }
        }
        return false;
    }

    const SChar* UiFontFamilyName()
    {
        return Font::GetName(g_uiFont);
    }

    Font::Family UiFontFamily()
    {
        return g_uiFont;
    }

    Font::Family DisplayFontFamily()
    {
        return g_displayFont;
    }

    Font::Family CjkFontFamily()
    {
        return g_cjkFont;
    }

    Font::Family MonoFontFamily()
    {
        return g_monoFont;
    }

    Font::Family FontForText(const SChar* text, bool preferMono)
    {
        if (HasCjk(text)) return g_cjkFont;
        return preferMono ? g_monoFont : g_displayFont;
    }
} // namespace Endfield
