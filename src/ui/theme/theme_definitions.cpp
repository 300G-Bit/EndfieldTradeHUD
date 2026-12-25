#include "loopui/loopui.h"
#include "ui/theme/obsidian_theme.h"

namespace Obsidian
{
    namespace
    {
        bool g_fontsRegistered = false;
        bool g_bundledFontsLoaded = false;
        bool g_hasHarmony = false;
        bool g_hasNotoSc = false;
        bool g_chineseTypographyActive = true;
        bool g_useBundledFonts = false;
        bool g_lightChartPaperWell = false;
        SArena* g_permArena = nullptr;
        SChar g_exeDir[FileSystem::MaxPathLength] = {};

        Font::Family g_nativeUiFont = Font::SystemUI;
        Font::Family g_nativeDisplayFont = Font::SystemUI;
        Font::Family g_nativeCjkFont = Font::SystemUI;
        Font::Family g_nativeMonoFont = Font::Monospace;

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

        bool LoadFontWithFallback(SArena* permanentArena, const SChar* exeDir, const SChar* resourceName, const SChar* relAssetPath)
        {
            if (resourceName && resourceName[0] != u'\0')
            {
                Resources::OpenResult res = Resources::Open(resourceName);
                if (res.Succeeded() && res.Resource.Data && res.Resource.Size > 0 && res.Resource.Size <= 0xFFFFFFFFull)
                {
                    const bool ok = Renderer::RegisterFontData(res.Resource.Data, (u32)res.Resource.Size);
                    Resources::Close(&res.Resource);
                    if (ok) return true;
                }
                else if (res.Succeeded())
                {
                    Resources::Close(&res.Resource);
                }
            }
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

    void SetLightChartPaperWell(bool enabled)
    {
        g_lightChartPaperWell = enabled;
    }

    bool IsLightChartPaperWell()
    {
        return g_lightChartPaperWell;
    }

    bool IsChartWellDark()
    {
        return IsDark() || !g_lightChartPaperWell;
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
        return IsDark() ? Color(6, 8, 7, 168) : Color(16, 18, 16, 122);
    }

    Color ChartBg()
    {
        return IsChartWellDark() ? Tokens::ChartWellDark : Tokens::ChartWellPaper;
    }

    Color ChartBadgeBg()
    {
        return IsChartWellDark() ? Tokens::ObsidianBezel : Color(0xECEEEA);
    }

    Color ChartBadgeText()
    {
        return IsChartWellDark() ? Tokens::MicroTagText : Tokens::LightTitle;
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

    Color SunkenBg()
    {
        return IsDark() ? Tokens::DarkField : Color(0xD3D5D5);
    }

    Color TapeWellBg()
    {
        return Tokens::TapeWellDark;
    }

    Color GhostTrackColor(bool darkWell)
    {
        return darkWell ? Tokens::GhostTrackDark : Tokens::GhostTrackLight;
    }

    Color ElevatedBg()
    {
        return IsDark() ? Tokens::DarkControl : Tokens::LightField;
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

    Color CadLineColor()
    {
        return IsDark() ? Tokens::CadLineDark : Tokens::CadLineLight;
    }

    Color CadCrossColor()
    {
        return IsDark() ? Tokens::CadCrossDark : Tokens::CadCrossLight;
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
        return IsDark() ? Color(255, 255, 255, 16) : Color(255, 255, 255, 190);
    }

    Color ActivePlateText()
    {
        return IsDark() ? Tokens::PlateInk : Tokens::BraunPlateInk;
    }

    Color ActivePlateSubText()
    {
        return IsDark() ? Tokens::PlateSub : Tokens::BraunPlateSub;
    }

    Color ActivePlatePositiveText()
    {
        return IsDark() ? Tokens::PositiveTextLight : Tokens::Green;
    }

    Color ActivePlateNegativeText()
    {
        return IsDark() ? Tokens::NegativeTextLight : Tokens::PeakBearDark;
    }

    Color ActivePlateAccentText()
    {
        return IsDark() ? Tokens::LightPlateInk : Tokens::Yellow;
    }

    Color ActivePlateCyanText()
    {
        return IsDark() ? Tokens::CyanInkLight : Tokens::Cyan;
    }

    const UI::Theme::Definition& DarkThemeDefinition()
    {
        static const UI::Theme::Definition def = []()
        {
            UI::Theme::Definition d = {};
            SStr_Copy(d.Name, S("Obsidian Draft CAD"));
            d.Appearance = UI::Theme::Appearance::Dark;
            d.FontSize = 13;
            d.FontFamily = Font::FamilyOf(S("Segoe UI Variable Text, Segoe UI, Microsoft YaHei UI"));
            d.MonoFontFamily = Font::FamilyOf(S("Cascadia Mono, Cascadia Code, Consolas, Microsoft YaHei UI"));
            d.Radii = {0, 0};
            d.FollowsAccent = false;

            using CT = UI::Theme::ColorToken;
            d.Colors[(u8)CT::Background] = Tokens::DarkBg;
            d.Colors[(u8)CT::SurfaceSunken] = Tokens::DarkField;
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
            d.Colors[(u8)CT::BorderStrong] = Color(0x474E4A);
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
            d.Colors[(u8)CT::InfoSubtle] = Color(0x15, 0xCE, 0xDE, 30);
            // Must stay translucent (< 255 alpha) per LoopUI theme validation contract
            d.Colors[(u8)CT::Hover] = Color(255, 255, 255, 15);
            d.Colors[(u8)CT::Pressed] = Color(255, 255, 255, 26);
            d.Colors[(u8)CT::Selection] = Color(0xFF, 0xFA, 0x00, 40);
            d.Colors[(u8)CT::FocusRing] = Tokens::Yellow;
            d.Colors[(u8)CT::Scrim] = Color(8, 10, 9, 186);
            d.Colors[(u8)CT::ControlTrack] = Color(0x252927);
            d.Colors[(u8)CT::ControlThumb] = Color(0x9EA6A1);

            using El = UI::Theme::Elevation;
            d.Shadows[(u8)El::None] = {};
            d.Shadows[(u8)El::Control] = {};
            d.Shadows[(u8)El::Raised] = {
                .Ambient = {Color(0, 0, 0, 128), 0.0f, 5.0f, 5.0f, 0.0f},
            };
            d.Shadows[(u8)El::Floating] = {
                .Ambient = {Color(0, 0, 0, 152), 0.0f, 8.0f, 8.0f, 0.0f},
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
            SStr_Copy(d.Name, S("Obsidian Mineral Blueprint"));
            d.Appearance = UI::Theme::Appearance::Light;
            d.FontSize = 13;
            d.FontFamily = Font::FamilyOf(S("Segoe UI Variable Text, Segoe UI, Microsoft YaHei UI"));
            d.MonoFontFamily = Font::FamilyOf(S("Cascadia Mono, Cascadia Code, Consolas, Microsoft YaHei UI"));
            d.Radii = {0, 0};
            d.FollowsAccent = false;

            using CT = UI::Theme::ColorToken;
            d.Colors[(u8)CT::Background] = Tokens::LightBg;
            d.Colors[(u8)CT::SurfaceSunken] = Color(0xD3D5D5);
            d.Colors[(u8)CT::Surface] = Tokens::LightPanel;
            d.Colors[(u8)CT::SurfaceSubtle] = Tokens::LightWell;
            d.Colors[(u8)CT::SurfaceControl] = Tokens::LightControl;
            d.Colors[(u8)CT::SurfaceRaised] = Tokens::LightField;
            d.Colors[(u8)CT::Text] = Tokens::LightText;
            d.Colors[(u8)CT::TextSecondary] = Tokens::LightSecondary;
            d.Colors[(u8)CT::TextMuted] = Tokens::LightSteel;
            d.Colors[(u8)CT::BorderSubtle] = Tokens::LightSep;
            d.Colors[(u8)CT::Border] = Tokens::LightRing;
            d.Colors[(u8)CT::BorderHover] = Tokens::LightRingFld;
            d.Colors[(u8)CT::BorderFocus] = Tokens::NearBlack;
            d.Colors[(u8)CT::BorderStrong] = Color(0x7C8180);
            d.Colors[(u8)CT::BorderHighlight] = Color(0, 0, 0, 0);
            d.Colors[(u8)CT::Accent] = Tokens::ObsidianBezel;
            d.Colors[(u8)CT::AccentSubtle] = Color(0xE9, 0xCF, 0x12, 42);
            d.Colors[(u8)CT::AccentForeground] = Tokens::Yellow;
            d.Colors[(u8)CT::Success] = Tokens::GreenInkLight;
            d.Colors[(u8)CT::SuccessSubtle] = Color(0x2D, 0x7D, 0x14, 24);
            d.Colors[(u8)CT::Warning] = Tokens::OrangeInkLight;
            d.Colors[(u8)CT::WarningSubtle] = Color(0xC4, 0x52, 0x00, 24);
            d.Colors[(u8)CT::Danger] = Tokens::RedInkLight;
            d.Colors[(u8)CT::DangerSubtle] = Color(0xC8, 0x28, 0x2C, 24);
            d.Colors[(u8)CT::Info] = Tokens::CyanInkLight;
            d.Colors[(u8)CT::InfoSubtle] = Color(0x07, 0x5E, 0x68, 24);
            // Must stay translucent (< 255 alpha) per LoopUI theme validation contract
            d.Colors[(u8)CT::Hover] = Color(16, 18, 16, 14);
            d.Colors[(u8)CT::Pressed] = Color(16, 18, 16, 25);
            d.Colors[(u8)CT::Selection] = Color(0x18, 0x1A, 0x19, 36);
            d.Colors[(u8)CT::FocusRing] = Tokens::NearBlack;
            d.Colors[(u8)CT::Scrim] = Color(16, 18, 16, 142);
            d.Colors[(u8)CT::ControlTrack] = Color(0xC8CBCB);
            d.Colors[(u8)CT::ControlThumb] = Color(0x5E6361);

            using El = UI::Theme::Elevation;
            d.Shadows[(u8)El::None] = {};
            d.Shadows[(u8)El::Control] = {};
            d.Shadows[(u8)El::Raised] = {
                .Ambient = {Color(16, 18, 16, 54), 0.0f, 4.0f, 4.0f, 0.0f},
            };
            d.Shadows[(u8)El::Floating] = {
                .Ambient = {Color(16, 18, 16, 78), 0.0f, 7.0f, 7.0f, 0.0f},
            };
            return d;
        }();
        return def;
    }

    namespace
    {
        void EnsureBundledFontsLoaded()
        {
            if (g_bundledFontsLoaded || !g_permArena) return;
            g_bundledFontsLoaded = true;

            LoadFontWithFallback(g_permArena, g_exeDir, S("HarmonyOS_Sans_Light.ttf"), S("assets/fonts/HarmonyOS_Sans_Light.ttf"));
            const bool hReg =
                LoadFontWithFallback(g_permArena, g_exeDir, S("HarmonyOS_Sans_Regular.ttf"), S("assets/fonts/HarmonyOS_Sans_Regular.ttf"));
            LoadFontWithFallback(g_permArena, g_exeDir, S("HarmonyOS_Sans_Medium.ttf"), S("assets/fonts/HarmonyOS_Sans_Medium.ttf"));
            LoadFontWithFallback(g_permArena, g_exeDir, S("HarmonyOS_Sans_Bold.ttf"), S("assets/fonts/HarmonyOS_Sans_Bold.ttf"));
            const bool nReg = LoadFontWithFallback(g_permArena, g_exeDir, S("NotoSansSC.ttf"), S("assets/fonts/NotoSansSC.ttf"));

            g_hasHarmony = hReg;
            g_hasNotoSc = nReg;
        }

        void ApplyActiveFontChains()
        {
            if (g_useBundledFonts)
            {
                EnsureBundledFontsLoaded();
                if (g_hasHarmony && g_hasNotoSc)
                {
                    g_uiFont = Font::FamilyOf(S("HarmonyOS Sans, Noto Sans SC, Segoe UI, Microsoft YaHei UI"));
                    g_displayFont = g_uiFont;
                    g_cjkFont = Font::FamilyOf(S("Noto Sans SC, Microsoft YaHei UI"));
                    g_monoFont = Font::FamilyOf(S("Cascadia Mono, Cascadia Code, Consolas, Noto Sans SC, Microsoft YaHei UI"));
                }
                else if (g_hasNotoSc)
                {
                    g_uiFont = Font::FamilyOf(S("Noto Sans SC, Segoe UI, Microsoft YaHei UI"));
                    g_displayFont = g_uiFont;
                    g_cjkFont = Font::FamilyOf(S("Noto Sans SC, Microsoft YaHei UI"));
                    g_monoFont = Font::FamilyOf(S("Cascadia Mono, Cascadia Code, Consolas, Noto Sans SC, Microsoft YaHei UI"));
                }
                else if (g_hasHarmony)
                {
                    g_uiFont = Font::FamilyOf(S("HarmonyOS Sans, Segoe UI, Microsoft YaHei UI"));
                    g_displayFont = g_uiFont;
                    g_cjkFont = g_nativeCjkFont;
                    g_monoFont = g_nativeMonoFont;
                }
                else
                {
                    g_uiFont = g_nativeUiFont;
                    g_displayFont = g_nativeDisplayFont;
                    g_cjkFont = g_nativeCjkFont;
                    g_monoFont = g_nativeMonoFont;
                }
            }
            else
            {
                g_uiFont = g_nativeUiFont;
                g_displayFont = g_nativeDisplayFont;
                g_cjkFont = g_nativeCjkFont;
                g_monoFont = g_nativeMonoFont;
            }
            UI::Settings::SetTypography(g_uiFont, 13);
        }
    } // namespace

    void RegisterFonts(SArena* permanentArena, const SChar* exeDir)
    {
        if (g_fontsRegistered) return;
        g_fontsRegistered = true;
        g_permArena = permanentArena;
        if (exeDir && exeDir[0] != u'\0')
            SStr_Copy(g_exeDir, FileSystem::MaxPathLength, exeDir);
        else
            g_exeDir[0] = u'\0';

        // Argus-grade Windows native ClearType grid-fitted multi-font fallback chains (zero 16.9MB startup stall)
        g_nativeUiFont = Font::FamilyOf(S("Segoe UI Variable Text, Segoe UI, Microsoft YaHei UI"));
        g_nativeDisplayFont = Font::FamilyOf(S("Segoe UI Variable Display, Segoe UI Variable Text, Segoe UI, Microsoft YaHei UI"));
        g_nativeCjkFont = Font::FamilyOf(S("Microsoft YaHei UI, Segoe UI"));
        g_nativeMonoFont = Font::FamilyOf(S("Cascadia Mono, Cascadia Code, Consolas, Microsoft YaHei UI"));

        g_chineseTypographyActive = true;
        g_useBundledFonts = false;
        ApplyActiveFontChains();

        UI::Settings::SetRoundedCornersEnabled(false);
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Solid);
    }

    void SetLanguageTypography(bool useChinese)
    {
        SetTypographyConfig(useChinese, g_useBundledFonts);
    }

    void SetTypographyConfig(bool useChinese, bool useBundledFonts)
    {
        if (!g_fontsRegistered) return;
        if (g_chineseTypographyActive == useChinese && g_useBundledFonts == useBundledFonts) return;
        g_chineseTypographyActive = useChinese;
        g_useBundledFonts = useBundledFonts;
        ApplyActiveFontChains();
    }

    bool IsBundledFontsActive()
    {
        return g_useBundledFonts;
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
        (void)text;
        return preferMono ? g_monoFont : g_uiFont;
    }

    Renderer::FontSpec MonoTabularSpec(u16 size, u8 style)
    {
        const bool wantBold = (style & Renderer::FontStyle_Bold) != 0u;
        const u8 cleanStyle = (u8)(style & (u8)~Renderer::FontStyle_Bold);
        return {g_monoFont, size, cleanStyle, wantBold ? EmphasisWeight(size) : Renderer::FontWeight::Default,
                (u8)(Renderer::FontFeature_TabularNums | Renderer::FontFeature_SlashedZero)};
    }

    bool FormatScrambleDecode(SChar* out, u32 cap, const SChar* target, u64 switchStartUs, u64 nowUs, bool* outAnimating)
    {
        (void)switchStartUs;
        (void)nowUs;
        if (!out || cap == 0) return false;
        if (outAnimating) *outAnimating = false;
        if (!target)
        {
            out[0] = u'\0';
            return false;
        }
        SStr_Copy(out, cap, target);
        return false;
    }
} // namespace Obsidian
