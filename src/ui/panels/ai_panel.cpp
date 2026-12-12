#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/ai/ai_copilot.h"
#include "ui/theme/endfield_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;
    } // namespace

    // =========================================================================
    // 5B. Right Rail: AI Tactical Copilot + Right Rail Composition
    // =========================================================================
    void BuildAiCopilotSection(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const Trade::AiCopilotState& ai = state->Engine.AiState;
        const SChar* protoTag = I18n::AiProtocolTag(lang, state->Engine.AiCfg.Protocol);

        UI::BeginContainer(S("ai_panel"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .FlexGrow(1)
                                              .MinHeight(UI::SizePixels(0))
                                              .Column()
                                              .Gap(6)
                                              .Padding(UI::Padding(10))
                                              .PixelSnapping(false)
                                              .RenderBackground(Endfield::RenderDarkChamferPanel));
        {
            Endfield::BuildSectionHeader(S("hdr_ai"), I18n::AiLead(lang), I18n::AiTitle(lang), ai.LastSourceLabel, protoTag);

            // Custom prompt + Analyze button
            UI::BeginContainer(S("ai_input_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(5));
            {
                UI::TextInput::Build(S("ai_prompt"), state->AiPromptInput,
                                     UI::TextInput::Options{}.Small().FlexGrow(1).Placeholder(I18n::AiPromptPlaceholder(lang)));

                if (UI::Button(S("btn_ai_analyze"), FrameText(I18n::AiAnalyzeBtn(lang, ai.Busy)),
                               UI::ButtonOptions{}.Small().Primary().KeyboardFocusable(false).Disabled(ai.Busy))
                        .Activated())
                {
                    const SString pStr = UI::TextInput::Text(state->AiPromptInput);
                    Trade::Ai::RequestAnalysis(&state->Engine, pStr.Data ? pStr.Data->Base : S(""));
                }
            }
            UI::EndContainer();

            // Scrollable Briefing + Endfield Mineral Strategy Cards
            UI::BeginContainer(S("ai_scroll"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .FlexGrow(1)
                                                   .MinHeight(UI::SizePixels(0))
                                                   .Column()
                                                   .Gap(6)
                                                   .Overflow(UI::Overflow::Auto));
            {
                // Regime & summary box
                UI::BeginContainer(S("ai_brief"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Padding(UI::Padding(5, 8, 5, 10))
                                                      .Column()
                                                      .Gap(3)
                                                      .BackgroundColor(Endfield::WellBg())
                                                      .Border(UI::Border(1, 1, 1, 3))
                                                      .BorderColor(Endfield::Tokens::Cyan));
                {
                    UI::Text(S("reg"), FrameText(ai.MarketRegime),
                             UI::TextOptions{}
                                 .FontSize(10)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(ai.MarketRegime, true))
                                 .FontColor(Endfield::CyanInk()));
                    UI::Text(S("sum"), FrameText(ai.Summary),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(10)
                                 .FontFamily(Endfield::FontForText(ai.Summary, false))
                                 .FontColor(Endfield::BodyText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                UI::EndContainer();

                // Endfield Mineral Action Cards (#E6E7E2 -> #C7C8C3 with #121212 ink)
                for (u32 i = 0; i < ai.SignalCount; i++)
                {
                    const Trade::AiSignalCard& sigCard = ai.Signals[i];
                    if (!sigCard.Valid) continue;

                    SChar cardId[24], fillId[24], execId[24];
                    SStr_Format(cardId, S("ai_card_%u"), i);
                    SStr_Format(fillId, S("ai_fill_%u"), i);
                    SStr_Format(execId, S("ai_exec_%u"), i);

                    UI::BeginContainer(UI::CopyFrameText(cardId), UI::ElementOptions{}
                                                                      .Width(UI::SizeFill())
                                                                      .Padding(UI::Padding(8, 10, 8, 12))
                                                                      .Column()
                                                                      .Gap(4)
                                                                      .Hoverable()
                                                                      .PixelSnapping(false)
                                                                      .RenderBackground(Endfield::RenderMineralCardBg));
                    {
                        // Micro-tag header row
                        UI::BeginContainer(S("top"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .Row()
                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .Gap(6));
                        {
                            UI::Text(S("ttl"), FrameText(sigCard.Title),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(12)
                                         .Bold()
                                         .FontFamily(Endfield::FontForText(sigCard.Title, false))
                                         .FontColor(Endfield::Tokens::PlateInk)
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

                            SChar confBadge[32];
                            I18n::FormatAiConfidence(confBadge, 32, lang, sigCard.ConfidencePct);
                            UI::BeginContainer(S("tag"), UI::ElementOptions{}
                                                             .FlexShrink(0)
                                                             .Padding(UI::Padding(2, 6))
                                                             .BackgroundColor(Endfield::Tokens::MicroTagBg));
                            {
                                UI::Text(S("t"), FrameText(confBadge),
                                         UI::TextOptions{}
                                             .FontSize(9)
                                             .Bold()
                                             .FontFamily(Endfield::FontForText(confBadge, true))
                                             .FontColor(Endfield::Tokens::Yellow));
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();

                        // Parameters line
                        SChar eStr[24], qStr[24], tpStr[24], slStr[24], metaLine[192];
                        Trade::FormatPrice(eStr, 24, sigCard.EntryPrice);
                        Trade::FormatQty(qStr, 24, sigCard.Quantity);
                        Trade::FormatPrice(tpStr, 24, sigCard.TpPrice);
                        Trade::FormatPrice(slStr, 24, sigCard.SlPrice);
                        I18n::FormatAiSignalParams(metaLine, 192, lang, sigCard.Side, sigCard.OrdType, qStr, eStr, sigCard.Leverage, tpStr,
                                                   slStr);

                        UI::Text(S("params"), FrameText(metaLine),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(10)
                                     .Bold()
                                     .FontFamily(Endfield::FontForText(metaLine, true))
                                     .FontColor(sigCard.Side == Trade::OrderSide::Buy ? Endfield::Tokens::GreenInkLight
                                                                                      : Endfield::Tokens::RedInkLight)
                                     .TextWrap(UI::TextWrap::Wrap));

                        UI::Text(S("rat"), FrameText(sigCard.Rationale),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(11)
                                     .FontFamily(Endfield::FontForText(sigCard.Rationale, false))
                                     .FontColor(Endfield::Tokens::PlateInk)
                                     .TextWrap(UI::TextWrap::Wrap));

                        UI::Text(S("rsk"), FrameText(sigCard.RiskNote),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(10)
                                     .FontFamily(Endfield::FontForText(sigCard.RiskNote, false))
                                     .FontColor(Endfield::Tokens::PlateSub)
                                     .TextWrap(UI::TextWrap::Wrap));

                        // Action strip
                        UI::BeginContainer(S("acts"),
                                           UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6).Margin(UI::Margin(2, 0, 0, 0)));
                        {
                            if (UI::Button(UI::CopyFrameText(fillId), FrameText(I18n::AiFillTicketBtn(lang)),
                                           UI::ButtonOptions{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false))
                                    .Activated())
                            {
                                LoadAiSignalIntoTicket(state, sigCard);
                            }
                            if (UI::Button(UI::CopyFrameText(execId), FrameText(I18n::AiSimExecuteBtn(lang)),
                                           UI::ButtonOptions{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false))
                                    .Activated())
                            {
                                LoadAiSignalIntoTicket(state, sigCard);
                                const i32 idx = Trade::FindInstrumentIndex(&state->Engine, sigCard.InstId);
                                if (idx >= 0)
                                {
                                    Trade::StageOrSubmitOrder(&state->Engine, (u32)idx, sigCard.Side, sigCard.OrdType, sigCard.EntryPrice,
                                                              sigCard.Quantity, sigCard.Leverage, sigCard.TpPrice, sigCard.SlPrice, false,
                                                              Trade::OrderSource::AiCopilot, state->UseConfirmBand, NowSeconds());
                                }
                            }
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }

    void BuildRightRail(AppState* state)
    {
        UI::BeginContainer(S("right_rail"), UI::ElementOptions{}.Width(UI::SizePixels(334)).Height(UI::SizeFill()).Column().Gap(8));
        {
            BuildOrderTicketSection(state);
            BuildAiCopilotSection(state);
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
