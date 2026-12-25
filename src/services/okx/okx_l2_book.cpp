#include "services/okx/okx_l2_book.h"
#include <cmath>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        inline f64 PriceEps(f64 px)
        {
            const f64 scaled = fabs(px) * 1e-12;
            return scaled > 1e-12 ? scaled : 1e-12;
        }
    } // namespace

    void ResetL2BookTable(L2BookTable* tbl)
    {
        if (tbl) memset(tbl, 0, sizeof(*tbl));
    }

    void ResetBboOverlay(BboOverlay* bbo)
    {
        if (bbo) memset(bbo, 0, sizeof(*bbo));
    }

    void UpsertL2BookSide(L2PriceLevel* levels, u32 maxLevels, u32* ioCount, bool ascending, f64 px, f64 rawSz)
    {
        if (!levels || !ioCount || maxLevels == 0 || !std::isfinite(px) || px <= 0.0 || !std::isfinite(rawSz)) return;

        const u32 count = *ioCount;
        const f64 eps = PriceEps(px);

        for (u32 i = 0; i < count; i++)
        {
            if (fabs(levels[i].Price - px) <= eps)
            {
                if (rawSz <= 0.0)
                {
                    if (i + 1 < count) memmove(&levels[i], &levels[i + 1], (size_t)(count - i - 1) * sizeof(L2PriceLevel));
                    *ioCount = count - 1;
                }
                else
                {
                    levels[i].Price = px;
                    levels[i].RawSize = rawSz;
                }
                return;
            }

            if (ascending ? (px < levels[i].Price) : (px > levels[i].Price))
            {
                if (rawSz <= 0.0) return;
                const u32 newCount = count < maxLevels ? (count + 1) : maxLevels;
                const u32 moveCount = newCount - 1 - i;
                if (moveCount > 0) memmove(&levels[i + 1], &levels[i], (size_t)moveCount * sizeof(L2PriceLevel));
                levels[i] = {px, rawSz};
                *ioCount = newCount;
                return;
            }
        }

        if (rawSz > 0.0 && count < maxLevels)
        {
            levels[count] = {px, rawSz};
            *ioCount = count + 1;
        }
    }

    void PruneCrossedL2Levels(L2PriceLevel* levels, u32* ioCount, f64 boundaryPx, bool isAskSide)
    {
        if (!levels || !ioCount || *ioCount == 0) return;
        const f64 eps = PriceEps(boundaryPx);
        u32 drop = 0;
        while (drop < *ioCount)
        {
            const bool crossed = isAskSide ? (levels[drop].Price <= boundaryPx + eps) : (levels[drop].Price >= boundaryPx - eps);
            if (!crossed) break;
            drop++;
        }
        if (drop > 0)
        {
            const u32 rem = *ioCount - drop;
            if (rem > 0) memmove(&levels[0], &levels[drop], (size_t)rem * sizeof(L2PriceLevel));
            *ioCount = rem;
        }
    }

    bool ApplyAuthoritativeBooksDelta(L2BookTable* tbl, BboOverlay* bbo, const SChar* instId, bool isUpdate, bool hasSeq, i64 seqId,
                                      bool hasPrevSeq, i64 prevSeqId, u64 tsMs, const L2PriceLevel* askDelta, u32 askDeltaCount,
                                      const L2PriceLevel* bidDelta, u32 bidDeltaCount, bool* outNeedResync)
    {
        if (outNeedResync) *outNeedResync = false;
        if (!tbl || !instId || !instId[0]) return false;

        if (!isUpdate)
        {
            ResetL2BookTable(tbl);
            SStr_Copy(tbl->InstId, instId);
            tbl->HasSnapshot = true;
            if (hasSeq && seqId > 0) tbl->LastSeqId = seqId;
            if (tsMs > 0) tbl->UpdatedTsMs = tsMs;
            if (bbo && (SStr_CompareIgnoreCaseAscii(bbo->InstId, instId) != 0 || (tsMs > 0 && tsMs >= bbo->TsMs)))
            {
                ResetBboOverlay(bbo);
            }
        }
        else
        {
            if (!tbl->HasSnapshot || SStr_CompareIgnoreCaseAscii(tbl->InstId, instId) != 0)
            {
                if (outNeedResync) *outNeedResync = true;
                return false;
            }

            const bool duplicateReplay =
                hasSeq && tbl->LastSeqId > 0 && seqId > 0 && seqId <= tbl->LastSeqId && (!hasPrevSeq || prevSeqId < tbl->LastSeqId);
            if (duplicateReplay) return false;

            const bool seqGap = hasPrevSeq && prevSeqId > 0 && (tbl->LastSeqId <= 0 || prevSeqId != tbl->LastSeqId);
            if (seqGap)
            {
                ResetL2BookTable(tbl);
                if (outNeedResync) *outNeedResync = true;
                return false;
            }

            if (hasSeq && seqId > 0) tbl->LastSeqId = seqId;
            if (tsMs > 0 && tsMs >= tbl->UpdatedTsMs) tbl->UpdatedTsMs = tsMs;
            if (bbo && bbo->Valid && tsMs > 0 && tsMs >= bbo->TsMs) bbo->Valid = false;
        }

        const bool hadBothSides = (tbl->AskCount > 0 && tbl->BidCount > 0);
        bool touchedAsk = false;
        bool touchedBid = false;

        for (u32 i = 0; i < askDeltaCount && askDelta; i++)
        {
            if (askDelta[i].Price > 0.0 && askDelta[i].RawSize >= 0.0)
            {
                UpsertL2BookSide(tbl->Asks, MaxL2BookTableLevels, &tbl->AskCount, true, askDelta[i].Price, askDelta[i].RawSize);
                touchedAsk = true;
            }
        }
        for (u32 i = 0; i < bidDeltaCount && bidDelta; i++)
        {
            if (bidDelta[i].Price > 0.0 && bidDelta[i].RawSize >= 0.0)
            {
                UpsertL2BookSide(tbl->Bids, MaxL2BookTableLevels, &tbl->BidCount, false, bidDelta[i].Price, bidDelta[i].RawSize);
                touchedBid = true;
            }
        }

        if (isUpdate && tbl->AskCount > 0 && tbl->BidCount > 0 && tbl->Asks[0].Price <= tbl->Bids[0].Price)
        {
            if (touchedBid && !touchedAsk)
                PruneCrossedL2Levels(tbl->Asks, &tbl->AskCount, tbl->Bids[0].Price, true);
            else
                PruneCrossedL2Levels(tbl->Bids, &tbl->BidCount, tbl->Asks[0].Price, false);
        }

        if (isUpdate && hadBothSides && (tbl->AskCount == 0 || tbl->BidCount == 0))
        {
            ResetL2BookTable(tbl);
            if (outNeedResync) *outNeedResync = true;
            return false;
        }

        return tbl->AskCount > 0 || tbl->BidCount > 0;
    }

    bool ApplyBboTickOverlay(const L2BookTable* tbl, BboOverlay* bbo, const SChar* instId, u64 tsMs, bool hasAsk, f64 askPx, f64 askRawSz,
                             bool hasBid, f64 bidPx, f64 bidRawSz)
    {
        if (!bbo || !instId || !instId[0]) return false;

        const bool validAsk = hasAsk && std::isfinite(askPx) && askPx > 0.0 && std::isfinite(askRawSz) && askRawSz > 0.0;
        const bool validBid = hasBid && std::isfinite(bidPx) && bidPx > 0.0 && std::isfinite(bidRawSz) && bidRawSz > 0.0;
        if (!validAsk && !validBid) return false;

        if (tbl && tbl->HasSnapshot && SStr_CompareIgnoreCaseAscii(tbl->InstId, instId) == 0 && tbl->UpdatedTsMs > 0 && tsMs > 0 &&
            tsMs < tbl->UpdatedTsMs)
        {
            return false;
        }

        if (SStr_CompareIgnoreCaseAscii(bbo->InstId, instId) != 0)
        {
            ResetBboOverlay(bbo);
            SStr_Copy(bbo->InstId, instId);
        }
        else if (bbo->Valid && tsMs > 0 && bbo->TsMs > 0 && tsMs < bbo->TsMs)
        {
            return false;
        }

        if (validAsk)
        {
            bbo->BestAskPx = askPx;
            bbo->BestAskRawSz = askRawSz;
            bbo->HasAsk = true;
        }
        if (validBid)
        {
            bbo->BestBidPx = bidPx;
            bbo->BestBidRawSz = bidRawSz;
            bbo->HasBid = true;
        }
        if (tsMs > 0) bbo->TsMs = tsMs;
        bbo->Valid = bbo->HasAsk || bbo->HasBid;
        return bbo->Valid;
    }

    bool SynthesizeMergedL2Book(const L2BookTable& tbl, const BboOverlay& bbo, MergedL2Snapshot* out)
    {
        if (!out) return false;
        memset(out, 0, sizeof(*out));

        if (!tbl.HasSnapshot)
        {
            if (!bbo.Valid || !bbo.InstId[0] || (!bbo.HasAsk && !bbo.HasBid)) return false;
            SStr_Copy(out->InstId, bbo.InstId);
            out->TsMs = bbo.TsMs;
            if (bbo.HasAsk && bbo.BestAskPx > 0.0 && bbo.BestAskRawSz > 0.0)
            {
                out->AskPx[0] = bbo.BestAskPx;
                out->AskRawSz[0] = bbo.BestAskRawSz;
                out->AskCount = 1;
            }
            if (bbo.HasBid && bbo.BestBidPx > 0.0 && bbo.BestBidRawSz > 0.0)
            {
                out->BidPx[0] = bbo.BestBidPx;
                out->BidRawSz[0] = bbo.BestBidRawSz;
                out->BidCount = 1;
            }
            out->BestAskPx = out->AskCount > 0 ? out->AskPx[0] : 0.0;
            out->BestBidPx = out->BidCount > 0 ? out->BidPx[0] : 0.0;
            out->FromBboTick = true;
            return out->AskCount > 0 || out->BidCount > 0;
        }

        const bool useBbo =
            bbo.Valid && SStr_CompareIgnoreCaseAscii(bbo.InstId, tbl.InstId) == 0 && (tbl.UpdatedTsMs == 0 || bbo.TsMs >= tbl.UpdatedTsMs);

        SStr_Copy(out->InstId, tbl.InstId);
        out->TsMs = (useBbo && bbo.TsMs >= tbl.UpdatedTsMs) ? bbo.TsMs : tbl.UpdatedTsMs;
        out->FromBboTick = useBbo;

        f64 askFloor = -1.0;
        if (useBbo && bbo.HasAsk && bbo.BestAskPx > 0.0 && bbo.BestAskRawSz > 0.0)
        {
            out->AskPx[out->AskCount] = bbo.BestAskPx;
            out->AskRawSz[out->AskCount] = bbo.BestAskRawSz;
            out->AskCount++;
            askFloor = bbo.BestAskPx;
        }
        if (useBbo && bbo.HasBid && bbo.BestBidPx > askFloor) askFloor = bbo.BestBidPx;

        for (u32 i = 0; i < tbl.AskCount && out->AskCount < MaxBookLevels; i++)
        {
            const L2PriceLevel& lvl = tbl.Asks[i];
            if (lvl.Price <= 0.0 || lvl.RawSize <= 0.0) continue;
            if (askFloor > 0.0 && lvl.Price <= askFloor + PriceEps(askFloor)) continue;
            out->AskPx[out->AskCount] = lvl.Price;
            out->AskRawSz[out->AskCount] = lvl.RawSize;
            out->AskCount++;
        }

        f64 bidCeil = -1.0;
        if (useBbo && bbo.HasBid && bbo.BestBidPx > 0.0 && bbo.BestBidRawSz > 0.0)
        {
            out->BidPx[out->BidCount] = bbo.BestBidPx;
            out->BidRawSz[out->BidCount] = bbo.BestBidRawSz;
            out->BidCount++;
            bidCeil = bbo.BestBidPx;
        }
        if (useBbo && bbo.HasAsk && bbo.BestAskPx > 0.0 && (bidCeil < 0.0 || bbo.BestAskPx < bidCeil)) bidCeil = bbo.BestAskPx;

        for (u32 i = 0; i < tbl.BidCount && out->BidCount < MaxBookLevels; i++)
        {
            const L2PriceLevel& lvl = tbl.Bids[i];
            if (lvl.Price <= 0.0 || lvl.RawSize <= 0.0) continue;
            if (bidCeil > 0.0 && lvl.Price >= bidCeil - PriceEps(bidCeil)) continue;
            out->BidPx[out->BidCount] = lvl.Price;
            out->BidRawSz[out->BidCount] = lvl.RawSize;
            out->BidCount++;
        }

        out->BestAskPx = out->AskCount > 0 ? out->AskPx[0] : 0.0;
        out->BestBidPx = out->BidCount > 0 ? out->BidPx[0] : 0.0;
        return out->AskCount > 0 || out->BidCount > 0;
    }
} // namespace Trade::Bridge::Detail
