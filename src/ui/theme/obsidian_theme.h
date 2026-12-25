#pragma once
#include "loopui/loopui.h"

namespace Obsidian
{
    // =========================================================================
    // Modular Industrial v3 Tokens (Obsidian Industrial Dark CAD System)
    // =========================================================================
    namespace Tokens
    {
        // Authored Signal Yellow Stops & High-Contrast Anodized Plate Inks
        inline constexpr Color Yellow = Color(0xFFFA00);
        inline constexpr Color YellowHigh = Color(0xFFFC6B);
        inline constexpr Color YellowLow = Color(0xE9CF12);
        inline constexpr Color YellowDeep = Color(0xDFC40E);
        inline constexpr Color DoneGold = Color(0xBFB73B);
        inline constexpr Color PlateAccentInk = Color(0x756700); // >= 4.8:1 contrast on #E4E5E0 active plate

        // Authored Obsidian Semantic Colors & Plate Inks
        inline constexpr Color Green = Color(0x8CE03C);
        inline constexpr Color PeakBullDark = Color(0xB6FF6E);
        inline constexpr Color PlatePositiveInk = Color(0x236B0D);

        inline constexpr Color Red = Color(0xE5383B);
        inline constexpr Color PeakBearDark = Color(0xFF7A7D);
        inline constexpr Color RedTextDark = Color(0xFF8A8C);
        inline constexpr Color NegativeTextDark = Color(0xFF5C60);
        inline constexpr Color PlateNegativeInk = Color(0xB81D22);

        inline constexpr Color Cyan = Color(0x15CEDE);
        inline constexpr Color PlateCyanInk = Color(0x075E68);

        inline constexpr Color Orange = Color(0xF97501);

        // Signature 3-Band & 4-Band Hardware Calibration Strips (Theme-Invariant)
        inline constexpr Color TriMagenta = Color(0xFF1AAC);
        inline constexpr Color TriMint = Color(0x00FFA2);
        inline constexpr Color TriYellow = Color(0xFFFA00);
        inline constexpr Color CalWhite = Color(0xF0F2F0);

        // Anodized Mineral Active Selection Row Plates (#E4E5E0->#D3D4CF)
        inline constexpr Color PlateHigh = Color(0xE4E5E0);
        inline constexpr Color PlateMid = Color(0xDBDCD7);
        inline constexpr Color PlateLow = Color(0xD3D4CF);
        inline constexpr Color PlateBorder = Color(0xF3F4F0);
        inline constexpr Color PlateInk = Color(0x121212);
        inline constexpr Color PlateSub = Color(0x5A5C57);

        // Invariant Obsidian Bezel & Recessed Oscilloscope / Tape Wells
        inline constexpr Color NearBlack = Color(0x101210);
        inline constexpr Color ObsidianBezel = Color(0x181A19);
        inline constexpr Color ChartWellDark = Color(0x0B0D0C);
        inline constexpr Color TapeWellDark = Color(0x0D0F0E);
        inline constexpr Color GhostTrackDark = Color(0x131715);
        inline constexpr Color CounterBg = Color(0x0B0D0C);
        inline constexpr Color MicroTagBg = Color(0x161817);
        inline constexpr Color MicroTagText = Color(0xF0F2F0);

        // OBSIDIAN (Dark) Terminal Surfaces
        inline constexpr Color DarkBg = Color(0x101210);
        inline constexpr Color DarkAppBar = Color(0x141615);
        inline constexpr Color DarkWell = Color(0x141615);
        inline constexpr Color DarkField = Color(0x0C0E0D);
        inline constexpr Color DarkTabBar = Color(0x141615);
        inline constexpr Color DarkPanel = Color(0x171918);
        inline constexpr Color DarkControl = Color(0x202322);
        inline constexpr Color DarkStatTop = Color(0x1C1F1E);
        inline constexpr Color DarkStatBot = Color(0x151716);
        inline constexpr Color DarkRing = Color(0x2B2F2E);
        inline constexpr Color DarkRingFld = Color(0x3E4441);
        inline constexpr Color DarkSep = Color(0x212423);
        inline constexpr Color DarkGrid = Color(0x1E2321);
        inline constexpr Color DarkSteel = Color(0x969D99);
        inline constexpr Color DarkMuted = Color(0x6E7470);
        inline constexpr Color DarkSecondary = Color(0xBFC4C1);
        inline constexpr Color DarkTitle = Color(0xF0F2F0);
        inline constexpr Color DarkText = Color(0xECEFEA);
        inline constexpr Color CadLineDark = Color(155, 160, 158, 61);
        inline constexpr Color CadCrossDark = Color(210, 216, 212, 143);
    } // namespace Tokens

    // Semantic color getters (Obsidian Dark CAD palette)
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
    Color SunkenBg();
    Color TapeWellBg();
    Color GhostTrackColor();
    Color ElevatedBg();
    Color RingColor();
    Color SubtleRingColor();
    Color StrongRingColor();
    Color CadLineColor();
    Color CadCrossColor();
    Color GridColor();
    Color SteelText();
    Color SecondaryText();
    Color TitleText();
    Color BodyText();
    Color SpecularHairline();

    // Active Anodized Mineral Plate Foreground Getters (#121212 ink on #E4E5E0 plate)
    Color ActivePlateText();
    Color ActivePlateSubText();
    Color ActivePlatePositiveText();
    Color ActivePlateNegativeText();
    Color ActivePlateAccentText();
    Color ActivePlateCyanText();

    // Theme definition for UI::Theme::Dark (Radii = {0,0}, Hover & Pressed strictly keep A < 255)
    const UI::Theme::Definition& DarkThemeDefinition();

    // Font Registration & Typography Helpers (TabularNums | SlashedZero)
    inline constexpr Renderer::FontWeight EmphasisWeight(u16 sizePx) noexcept
    {
        return sizePx >= 14 ? Renderer::FontWeight::SemiBold : Renderer::FontWeight::Medium;
    }

    void RegisterFonts(SArena* permanentArena, const SChar* exeDir = nullptr);
    void SetLanguageTypography(bool useChinese);
    void SetTypographyConfig(bool useChinese, bool useBundledFonts);
    bool IsBundledFontsActive();
    bool HasCjk(const SChar* text);
    const SChar* UiFontFamilyName();
    Font::Family UiFontFamily();
    Font::Family DisplayFontFamily();
    Font::Family CjkFontFamily();
    Font::Family MonoFontFamily();
    Font::Family FontForText(const SChar* text, bool preferMono = false);
    Renderer::FontSpec MonoTabularSpec(u16 size, u8 style = Renderer::FontStyle_None);

    // Zero-allocation Argus-grade Fluent motion engine (translation-only + opacity so ClearType stays crisp)
    namespace Motion
    {
        enum class Curve : u8
        {
            EaseOut = 0,
            EaseEnter = 1,
            EaseMove = 2,
            Linear = 3
        };

        bool IsInstant() noexcept;
        f32 EaseOut(f32 t) noexcept;
        f32 EaseEnter(f32 t) noexcept;
        f32 EaseMove(f32 t) noexcept;
        f32 SampleState(u64 key, f32 target, f32 durationMs = 167.0f, Curve curve = Curve::EaseOut);
        f32 SampleHover(const UI::Element* el, f32 durationMs = 140.0f);
        f32 SampleEntrance(u64 key, u64 token, f32 durationMs = 165.0f, bool startAtOneIfUnseen = true);
        void ApplySlideEntrance(UI::Element& el, f32 progress, f32 offsetYPx = 5.0f, f32 offsetXPx = 0.0f, f32 minOpacity = 0.42f);
        bool TrackFlip1D(u64 groupKey, u64 activeItemId, f32 itemPos, f32* outGlideOffset, f32 durationMs = 195.0f);
    } // namespace Motion

    namespace Detail
    {
        void RecordPillVisual(u64 elementId, f32 activeT, bool active, bool overlayAccent, bool darkBezel);
        bool QueryPillVisual(u64 elementId, f32* outActiveT, bool* outActive, bool* outOverlayAccent, bool* outDarkBezel);
    } // namespace Detail

    // Deterministic 220ms EP.15 scrambleRecombine (locks '/ - : . ' delimiters; instant under UI::IsAutomated or ReducedMotion)
    bool FormatScrambleDecode(SChar* out, u32 cap, const SChar* target, u64 switchStartUs, u64 nowUs, bool* outAnimating = nullptr);

    // Procedural Obsidian CAD Geometry & Hardware Motifs
    void DrawChamferPlate(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx = 10.0f, bool topHighlight = false);
    void DrawClosedChamferTag(Rect32 rect, f32 cutPx, u8 corner, Color fillCol, Color strokeCol);
    void DrawDiagonalHatch(Rect32 rect, Color stripeColor, f32 spacingPx = 4.5f);
    void DrawLCorner(Rect32 rect, Color color, i32 len = 8, bool allFour = false);
    void DrawTriStrip(Rect32 rect);
    void DrawCalibration4Band(Rect32 r);
    void DrawReseauCross(Point32 center, i32 armHalfLen = 5);
    void DrawDiamondFiducial(f32 cx, f32 cy, f32 r, Color fill, Color stroke);
    void DrawHatchedWireframeEmpty(Rect32 box, const SChar* chipText);

    // Element background/foreground render callbacks
    void RenderDarkChamferPanel(UI::Element* el);
    void RenderStatPlateBg(UI::Element* el);
    void RenderMineralCardBg(UI::Element* el);
    void RenderPrimaryYellowBtnBg(UI::Element* el);
    void RenderNotchedPrimaryCtaBg(UI::Element* el);
    void RenderHudFieldFrameBg(UI::Element* el);
    void RenderConfirmBandBg(UI::Element* el);

    void RenderToolbarPillBg(UI::Element* el);
    void RenderToolbarPillAnimatedBg(UI::Element* el);
    void RenderBezelPillAnimatedBg(UI::Element* el);
    void RenderActiveModeBtnBg(UI::Element* el);
    void RenderActiveOverlayBtnBg(UI::Element* el);
    void RenderWatchlistRowBg(UI::Element* el);
    void RenderWatchlistActiveRowBg(UI::Element* el);
    void RenderAnodizedMineralRowBg(UI::Element* el);

    // Reusable Modular Industrial v3 Structural Widgets
    void BuildMicroBezel(const SChar* id, const SChar* codeTitle, const SChar* counterTag = nullptr, Color pipCol = Tokens::Yellow,
                         bool showTickLadder = true);
    void BuildSteppedUnitGroove(const SChar* id, const SChar* unitCode);
    void BuildHatchedWireframeEmpty(const SChar* id, const SChar* chipText, u16 heightPx = 76);
    void BuildSectionHeader(const SChar* id, const SChar* breadcrumb, const SChar* title, const SChar* subtitle, const SChar* counterText);
    void BuildStatPlate(const SChar* id, const SChar* label, const SChar* valueText, Color valueColor, const SChar* subText, Color subColor,
                        bool highlightCorner = false);
} // namespace Obsidian
