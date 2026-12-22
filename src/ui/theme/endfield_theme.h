#pragma once
#include "loopui/loopui.h"

namespace Endfield
{
    // =========================================================================
    // Authoritative EndfieldHUD Tokens × taste-skill Stepped Surface Discipline
    // =========================================================================
    namespace Tokens
    {
        // Authored Signal Yellow Stops (standardAccent = 0xFAD41F)
        inline constexpr Color Yellow = Color(0xFFFA00);
        inline constexpr Color YellowHigh = Color(0xFFFC6B);
        inline constexpr Color YellowLow = Color(0xE9CF12);
        inline constexpr Color YellowDeep = Color(0xF1DD10);
        inline constexpr Color LightPlateInk = Color(0x7D6E07); // >= 4.7:1 contrast on light/mineral surfaces
        inline constexpr Color AmberInkLight = Color(0x7A6200); // >= 4.6:1 on LightBg, >= 5.3:1 on LightPanel
        inline constexpr Color AmberBorderLight = Color(0x8E7700);

        // Fixed Semantic Statuses & Calibrated Light-Mode Legible Inks
        inline constexpr Color Green = Color(0x8CE03C);
        inline constexpr Color GreenInkLight = Color(0x2F7D0F);
        inline constexpr Color PositiveTextLight = Color(0x1F6E12); // >= 5.0:1 on LightBg, >= 5.8:1 on LightPanel
        inline constexpr Color Red = Color(0xE5383B);
        inline constexpr Color RedTextDark = Color(0xFF8A8C);
        inline constexpr Color NegativeTextDark = Color(0xFF5C60); // >= 5.2:1 on DarkControl/DarkPanel
        inline constexpr Color RedInkLight = Color(0xC42327);
        inline constexpr Color NegativeTextLight = Color(0xB81D22); // >= 5.1:1 on LightBg, >= 5.9:1 on LightPanel
        inline constexpr Color Cyan = Color(0x22A6F2);
        inline constexpr Color CyanInkLight = Color(0x0972B2);
        inline constexpr Color TealInkLight = Color(0x006E8A); // >= 4.6:1 on LightBg, >= 5.3:1 on LightPanel
        inline constexpr Color MintInkLight = Color(0x00754E); // >= 4.7:1 on LightBg, >= 5.5:1 on LightPanel
        inline constexpr Color Orange = Color(0xF97501);
        inline constexpr Color OrangeInkLight = Color(0xBF5100);
        inline constexpr Color WarningTextLight = Color(0xA64500); // >= 4.9:1 on LightBg, >= 5.7:1 on LightPanel

        // Signature 3-Band Hardware Strip (Fixed, never follows theme/accent)
        inline constexpr Color TriMagenta = Color(0xFF1AAC);
        inline constexpr Color TriMint = Color(0x00FFA2);
        inline constexpr Color TriYellow = Color(0xFFFA00);

        // Mineral Row / Action Card Plates (Theme-invariant warm mineral aluminum)
        inline constexpr Color PlateHigh = Color(0xE6E7E2);
        inline constexpr Color PlateMid = Color(0xD5D6D1);
        inline constexpr Color PlateLow = Color(0xC7C8C3);
        inline constexpr Color PlateBorder = Color(0x9A9B95);
        inline constexpr Color PlateInk = Color(0x121212);
        inline constexpr Color PlateSub = Color(0x5E605B);
        inline constexpr Color NearBlack = Color(0x111111);
        inline constexpr Color CounterBg = Color(0x141517);
        inline constexpr Color MicroTagBg = Color(0x151618);
        inline constexpr Color MicroTagText = Color(0xECECE8);

        // Dark Terminal Surfaces (Stepped elevation: Bg < Well < Panel < Control)
        inline constexpr Color DarkBg = Color(0x0F1012);
        inline constexpr Color DarkAppBar = Color(0x131417);
        inline constexpr Color DarkWell = Color(0x131416);
        inline constexpr Color DarkField = Color(0x16171A);
        inline constexpr Color DarkTabBar = Color(0x18191C);
        inline constexpr Color DarkPanel = Color(0x191A1D);
        inline constexpr Color DarkControl = Color(0x202226);
        inline constexpr Color DarkStatTop = Color(0x222428);
        inline constexpr Color DarkStatBot = Color(0x191A1E);
        inline constexpr Color DarkRing = Color(0x2E3036);    // ~11% crisp hairline, zero muddiness
        inline constexpr Color DarkRingFld = Color(0x3A3D44); // ~16% active/field ring
        inline constexpr Color DarkSep = Color(0x26282D);
        inline constexpr Color DarkGrid = Color(0x212328);
        inline constexpr Color DarkSteel = Color(0x8E9196); // >= 5.1:1 contrast on DarkPanel
        inline constexpr Color DarkMuted = Color(0x75787D);
        inline constexpr Color DarkSecondary = Color(0xB0B2B6);
        inline constexpr Color DarkTitle = Color(0xF5F5F2);
        inline constexpr Color DarkText = Color(0xEAEAE6);

        // Light Mineral Paper Surfaces (Stepped elevation: Stone Bg < Well < Paper Panel < Field)
        inline constexpr Color LightBg = Color(0xE5E5DF);
        inline constexpr Color LightAppBar = Color(0xDCDCD5);
        inline constexpr Color LightWell = Color(0xEBEBE5);
        inline constexpr Color LightTabBar = Color(0xEFEFE9);
        inline constexpr Color LightControl = Color(0xE8E8E2);
        inline constexpr Color LightPanel = Color(0xF5F5F1);
        inline constexpr Color LightField = Color(0xF9F9F6);
        inline constexpr Color LightRing = Color(0xCBCAC2); // ~14% warm ink hairline
        inline constexpr Color LightRingFld = Color(0xB9B8B0);
        inline constexpr Color LightSep = Color(0xD7D6CF);
        inline constexpr Color LightGrid = Color(0xDCDCD5);
        inline constexpr Color LightSteel = Color(0x595A56); // >= 6.2:1 contrast on LightPanel
        inline constexpr Color LightMuted = Color(0x686964);
        inline constexpr Color LightSecondary = Color(0x454642);
        inline constexpr Color LightTitle = Color(0x121212);
        inline constexpr Color LightText = Color(0x1A1A19);
    } // namespace Tokens

    // Theme-aware color getters
    bool IsDark();
    Color AccentFill();
    Color AccentInk();
    Color AccentText();
    Color AccentBorder();
    Color PositiveInk();
    Color PositiveText();
    Color PositiveBorder();
    Color NegativeInk();
    Color NegativeText();
    Color NegativeBorder();
    Color CyanInk();
    Color CyanText();
    Color InfoText();
    Color CyanBorder();
    Color WarningInk();
    Color WarningText();
    Color MintText();
    Color ModalScrim();
    Color ChartBg();
    Color ChartBadgeBg();
    Color ChartBadgeText();
    Color AppBarBg();
    Color PanelBg();
    Color WellBg();
    Color ElevatedBg();
    Color RingColor();
    Color SubtleRingColor();
    Color StrongRingColor();
    Color GridColor();
    Color SteelText();
    Color SecondaryText();
    Color TitleText();
    Color BodyText();
    Color SpecularHairline();

    // Theme definitions for Host::Config::Themes (Hover & Pressed strictly keep A < 255)
    const UI::Theme::Definition& DarkThemeDefinition();
    const UI::Theme::Definition& LightThemeDefinition();

    // Registers HarmonyOS Sans & Noto Sans SC from <exeDir>/assets/fonts or CWD assets/fonts if available
    void RegisterFonts(SArena* permanentArena, const SChar* exeDir = nullptr);
    // Idempotently aligns default built-in control typography with active language (Noto Sans SC for ZhCN, HarmonyOS Sans for EnUS)
    void SetLanguageTypography(bool useChinese);
    bool HasCjk(const SChar* text);
    const SChar* UiFontFamilyName();
    Font::Family UiFontFamily();
    Font::Family DisplayFontFamily();
    Font::Family CjkFontFamily();
    Font::Family MonoFontFamily();
    // Picks Noto Sans SC whenever text contains CJK glyphs (preventing cramped line boxes / fallback drift), else Consolas or HarmonyOS Sans
    Font::Family FontForText(const SChar* text, bool preferMono = false);

    // Procedural Endfield Geometry & Motifs
    void DrawChamferPlate(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx = 11.0f, bool topHighlight = false);
    void DrawDiagonalHatch(Rect32 rect, Color stripeColor, f32 spacingPx = 4.5f);
    void DrawLCorner(Rect32 rect, Color color, i32 len = 8, bool allFour = false);
    void DrawTriStrip(Rect32 rect);

    // Element background/foreground render callbacks with smooth SampleHotT / SampleActiveT micro-motion
    void RenderDarkChamferPanel(UI::Element* el);
    void RenderStatPlateBg(UI::Element* el);
    void RenderMineralCardBg(UI::Element* el);
    void RenderPrimaryYellowBtnBg(UI::Element* el);
    void RenderConfirmBandBg(UI::Element* el);

    // Sleek toolbar, mode-switcher & watchlist callbacks for taste-skill visual restraint (<3% focal yellow)
    void RenderToolbarPillBg(UI::Element* el);
    void RenderActiveModeBtnBg(UI::Element* el);
    void RenderActiveOverlayBtnBg(UI::Element* el);
    void RenderWatchlistRowBg(UI::Element* el);
    void RenderWatchlistActiveRowBg(UI::Element* el);

    // Endfield Section Header: "// BREADCRUMB" + hatch tail + Title + 56x3 Yellow Lead + Tick Ladder + #141517 Counter
    void BuildSectionHeader(const SChar* id, const SChar* breadcrumb, const SChar* title, const SChar* subtitle, const SChar* counterText);

    // Endfield StatPlate Card (66px row-aligned, L-corner micro-motion, CJK-safe line boxes, 18px tabular value)
    void BuildStatPlate(const SChar* id, const SChar* label, const SChar* valueText, Color valueColor, const SChar* subText, Color subColor,
                        bool highlightCorner = false);
} // namespace Endfield
