#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        struct TradeTapeAnimState
        {
            u32 BoundInstIdx = 0xFFFFFFFFu;
            u64 TradeRowId[MaxRecentTrades] = {};
            u8 TradeRowSide[MaxRecentTrades] = {};
            f32 TopTradePulseT = 0.0f;
            u64 LastTopTradeTsMs = 0;
            u64 DecodeStartUs = 0;
        };

        TradeTapeAnimState g_tapeAnim = {};

        u32 ComputeTradesRowCapacity(i32 effH, bool compact)
        {
            const i32 chromeH = compact ? 64 : 72;
            const i32 pitchH = compact ? 17 : 19;
            const i32 fit = (effH - chromeH) / pitchH;
            return (u32)ClampI32(fit, 3, (i32)MaxRecentTrades);
        }

        void FormatTradeTimeHms(SChar* out, u32 cap, u64 tsMs)
        {
            if (tsMs == 0)
            {
                SStr_Copy(out, cap, S("--:--:--"));
                return;
            }
            const i64 totalSec = (i64)((tsMs + (u64)Trade::kDisplayUtcOffsetMs) / 1000ull);
            const i64 modSec = totalSec % 86400LL;
            const u64 secOfDay = (u64)(modSec >= 0 ? modSec : modSec + 86400LL);
            const u32 hh = (u32)(secOfDay / 3600ull);
            const u32 mm = (u32)((secOfDay % 3600ull) / 60ull);
            const u32 ss = (u32)(secOfDay % 60ull);
            SStr_Format(out, cap, S("%02u:%02u:%02u"), hh, mm, ss);
        }

        void RenderRecessedTermWellFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            if (r.Right - r.Left > 20 && r.Bottom - r.Top > 20)
            {
                Obsidian::DrawLCorner({r.Left + 2, r.Top + 2, r.Right - 2, r.Bottom - 2}, Color(0x5A625E), 7, true);
            }
        }

        void RenderTradeRowBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            if (box.Right - box.Left <= 4 || box.Bottom - box.Top <= 2) return;

            bool isBuy = true;
            bool isTopRow = false;
            for (u32 i = 0; i < MaxRecentTrades; i++)
            {
                if (g_tapeAnim.TradeRowId[i] == el->ID.Value)
                {
                    isBuy = (g_tapeAnim.TradeRowSide[i] == (u8)OrderSide::Buy);
                    isTopRow = (i == 0);
                    break;
                }
            }

            if (isTopRow && g_tapeAnim.TopTradePulseT > 0.01f)
            {
                const Color pulseCol = isBuy ? Obsidian::Tokens::Green : Obsidian::Tokens::Red;
                Renderer::FillRect(box, pulseCol.WithOpacity(0.14f * g_tapeAnim.TopTradePulseT));
            }

            const f32 hotT = Obsidian::Motion::SampleHover(el);
            if (hotT > 0.005f)
            {
                Renderer::FillRect(box, Color(255, 255, 255, (u8)(18.0f * hotT)));
            }

            const Color sideCol = isBuy ? Obsidian::Tokens::Green : Obsidian::Tokens::Red;
            Renderer::FillRect({box.Left, box.Top + 2, box.Left + 2, box.Bottom - 2}, sideCol.WithOpacity(0.68f + 0.32f * hotT));
        }
    } // namespace

    void ResetOrderBookTapeAnim(u32 instIdx)
    {
        if (g_tapeAnim.BoundInstIdx != instIdx)
        {
            g_tapeAnim.BoundInstIdx = instIdx;
            g_tapeAnim.LastTopTradeTsMs = 0;
            g_tapeAnim.DecodeStartUs = 0;
            g_tapeAnim.TopTradePulseT = 0.0f;
        }
    }

    u8 ClassifyOwnOrdersAtBookRow(const EngineState* eng, const InstrumentSpec& spec, bool isAskRow, f64 rowPrice, f64 prevCloserPrice)
    {
        if (!eng || eng->Mode != TradingMode::Sim || rowPrice <= 0.0) return 0u;
        const PaperLedger& ledger = ActiveLedger(eng);
        const f64 tick = (std::isfinite(spec.TickSize) && spec.TickSize > 0.0) ? spec.TickSize : 0.01;
        const f64 halfTick = MaxF(1e-12, tick * 0.5);
        u8 mask = 0u;

        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            const PaperOrder& o = ledger.OpenOrders[i];
            if (o.Status != OrderStatus::Open || SStr_CompareIgnoreCaseAscii(o.InstId, spec.InstId) != 0) continue;
            const bool wantAsk = (o.Side == OrderSide::Sell);
            if (wantAsk != isAskRow) continue;

            const f64 ordPx = o.IsTriggerOrder ? o.TriggerPrice : (o.OrdType == OrderType::Limit ? o.Price : 0.0);
            if (ordPx <= 0.0) continue;
            bool match = (fabs(ordPx - rowPrice) <= halfTick);
            if (!match && prevCloserPrice > 0.0)
            {
                if (isAskRow)
                    match = (ordPx > prevCloserPrice + halfTick && ordPx <= rowPrice + halfTick);
                else
                    match = (ordPx < prevCloserPrice - halfTick && ordPx >= rowPrice - halfTick);
            }
            if (match) mask |= o.IsTriggerOrder ? 2u : 1u;
        }
        return mask;
    }

    f64 BuildOrderBookTradesView(const EngineState* eng, const InstrumentSpec& spec, u32 instIdx, i32 effH, bool compact,
                                 bool awaitingLiveBook, bool useChinese)
    {
        f64 clickedPrice = 0.0;
        const Font::Family labelFont = useChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
        const bool reduced = IsMotionReduced();

        if (awaitingLiveBook)
        {
            g_tapeAnim.TopTradePulseT = 0.0f;
        }
        else
        {
            ResetOrderBookTapeAnim(instIdx);
        }

        const i32 rawTrCount = awaitingLiveBook ? 0 : MinI32((i32)eng->RecentTradeCounts[instIdx], (i32)MaxRecentTrades);
        const u32 availTrades = rawTrCount > 0 ? (u32)rawTrCount : 0u;
        const u64 nowUs = UI::GetFrameTimeUs();

        if (availTrades > 0)
        {
            const u64 topTs = eng->RecentTrades[instIdx][0].TimestampMs;
            if (g_tapeAnim.LastTopTradeTsMs != 0 && topTs != g_tapeAnim.LastTopTradeTsMs && !UI::IsAutomated() && !reduced)
            {
                g_tapeAnim.DecodeStartUs = nowUs;
            }
            g_tapeAnim.LastTopTradeTsMs = topTs;
        }

        const bool pulsingTop = (!UI::IsAutomated() && !reduced && g_tapeAnim.DecodeStartUs > 0 && nowUs >= g_tapeAnim.DecodeStartUs &&
                                 (nowUs - g_tapeAnim.DecodeStartUs) < 120000ull);
        g_tapeAnim.TopTradePulseT = pulsingTop ? ClampF32(1.0f - (f32)(nowUs - g_tapeAnim.DecodeStartUs) / 120000.0f, 0.0f, 1.0f) : 0.0f;
        if (pulsingTop) UI::RequestNextFrame(UI::FrameReason::Animation);

        UI::BeginContainer(S("term_well"), UI::ElementOptions{}
                                               .Width(UI::SizeFill())
                                               .FlexGrow(1)
                                               .MinHeight(UI::SizePixels(0))
                                               .Padding(UI::Padding(5, 6))
                                               .Column()
                                               .Gap(2)
                                               .BackgroundColor(Obsidian::Tokens::TapeWellDark)
                                               .Border(UI::Border(1))
                                               .BorderColor(Color(0x262A28))
                                               .RenderForeground(RenderRecessedTermWellFg));
        {
            UI::BeginContainer(S("tr_hdr"), UI::ElementOptions{}
                                                .Width(UI::SizeFill())
                                                .Padding(UI::Padding(0, 4, 3, 4))
                                                .Row()
                                                .Gap(4)
                                                .Border(UI::Border(0, 0, 1, 0))
                                                .BorderColor(Color(0x1F2422)));
            {
                UI::Text(S("h_px"), FrameText(useChinese ? S("ASR-TAPE // 价格") : S("ASR-TAPE // PRICE")),
                         UI::TextOptions{}
                             .FlexGrow(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(useChinese ? 11 : 10)
                             .FontFamily(labelFont)
                             .FontColor(Color(0x848C88))
                             .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("h_sz"), FrameText(useChinese ? S("数量") : S("SIZE")),
                         UI::TextOptions{}
                             .Width(UI::SizePixels(62))
                             .FontSize(useChinese ? 11 : 10)
                             .FontFamily(labelFont)
                             .FontColor(Color(0x848C88))
                             .TextAlign(Renderer::TextAlign::MiddleRight)
                             .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("h_tm"), FrameText(useChinese ? S("时间") : S("TIME")),
                         UI::TextOptions{}
                             .Width(UI::SizePixels(54))
                             .FontSize(useChinese ? 11 : 10)
                             .FontFamily(labelFont)
                             .FontColor(Color(0x848C88))
                             .TextAlign(Renderer::TextAlign::MiddleRight)
                             .TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();

            const u32 maxRows = ComputeTradesRowCapacity(effH, compact);
            const u32 showTrades = availTrades < maxRows ? availTrades : maxRows;
            const u16 trRowH = compact ? 15 : 17;

            if (showTrades == 0)
            {
                UI::BeginContainer(S("tr_empty"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Padding(UI::Padding(10, 4))
                                                      .Row()
                                                      .JustifyContent(UI::JustifyContent::Center));
                {
                    UI::Text(S("msg"), FrameText(useChinese ? S("暂无逐笔成交数据") : S("NO RECENT TRADES")),
                             UI::TextOptions{}
                                 .FontSize(useChinese ? 11 : 10)
                                 .FontFamily(labelFont)
                                 .FontColor(Color(0x848C88))
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();
            }
            else
            {
                for (u32 i = 0; i < showTrades; i++)
                {
                    const MarketTradeItem& tr = eng->RecentTrades[instIdx][i];
                    SChar rowId[24], pxTxt[32], szTxt[28], tmTxt[16];
                    SStr_Format(rowId, S("trade_row_%u"), i);
                    FormatPrice(pxTxt, 32, tr.Price, spec.TickSize);
                    FormatQty(szTxt, 28, tr.Size);
                    FormatTradeTimeHms(tmTxt, 16, tr.TimestampMs);

                    const Color pxCol = (tr.Side == OrderSide::Buy) ? Obsidian::Tokens::Green : Obsidian::Tokens::RedTextDark;
                    const Color szCol = (i == 0 && pulsingTop)
                                            ? Color::Lerp(Color(0xECEFEA), Obsidian::Tokens::Yellow, g_tapeAnim.TopTradePulseT)
                                            : Color(0xECEFEA);

                    UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                                          .Width(UI::SizeFill())
                                                                                          .Height(UI::SizePixels(trRowH))
                                                                                          .Row()
                                                                                          .AlignItems(UI::AlignItems::Center)
                                                                                          .Padding(UI::Padding(0, 5))
                                                                                          .Gap(4)
                                                                                          .Hoverable()
                                                                                          .Clickable()
                                                                                          .SuppressInteractionOverlays()
                                                                                          .RenderBackground(RenderTradeRowBg));
                    {
                        UI::Text(S("px"), FrameText(pxTxt),
                                 UI::TextOptions{}
                                     .FlexGrow(1)
                                     .MinWidth(UI::SizePixels(0))
                                     .FontSize(compact ? 10 : 11)
                                     .FontWeight(Renderer::FontWeight::Medium)
                                     .FontFamily(Obsidian::MonoFontFamily())
                                     .FontColor(pxCol)
                                     .TabularNums(true)
                                     .TextWrap(UI::TextWrap::NoWrap)
                                     .TextOverflow(Renderer::TextOverflow::Ellipsis));
                        UI::Text(S("sz"), FrameText(szTxt),
                                 UI::TextOptions{}
                                     .Width(UI::SizePixels(62))
                                     .FontSize(10)
                                     .FontFamily(Obsidian::MonoFontFamily())
                                     .FontColor(szCol)
                                     .TextAlign(Renderer::TextAlign::MiddleRight)
                                     .TabularNums(true)
                                     .TextWrap(UI::TextWrap::NoWrap)
                                     .TextOverflow(Renderer::TextOverflow::Ellipsis));
                        UI::Text(S("tm"), FrameText(tmTxt),
                                 UI::TextOptions{}
                                     .Width(UI::SizePixels(54))
                                     .FontSize(10)
                                     .FontFamily(Obsidian::MonoFontFamily())
                                     .FontColor(Color(0x747C78))
                                     .TextAlign(Renderer::TextAlign::MiddleRight)
                                     .TabularNums(true)
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    const UI::ElementResult rowRes = UI::EndContainer();

                    g_tapeAnim.TradeRowId[i] = rowEl.ID.Value;
                    g_tapeAnim.TradeRowSide[i] = (u8)tr.Side;
                    if (rowRes.Activated() && tr.Price > 0.0) clickedPrice = tr.Price;
                }
            }
        }
        UI::EndContainer();
        return clickedPrice;
    }
} // namespace Trade::Charts::Internal
