#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <charconv>
#include <cmath>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        bool CopyTrimmedAsciiToken(const Json::Value* v, u32 maxChars, char* outBuf, u32* outLen)
        {
            if (!v || !Json::IsString(v) || !v->StringValue.Chars || v->StringValue.Length == 0) return false;
            const SChar* chars = v->StringValue.Chars;
            u32 s = 0, e = v->StringValue.Length;
            while (s < e && SChar_IsSpaceAscii(chars[s]))
                s++;
            while (e > s && SChar_IsSpaceAscii(chars[e - 1]))
                e--;
            if (e <= s || (e - s) >= maxChars) return false;

            u32 n = 0;
            for (u32 i = s; i < e; i++)
            {
                if (chars[i] < 32 || chars[i] >= 127) return false;
                outBuf[n++] = (char)chars[i];
            }
            outBuf[n] = '\0';
            *outLen = n;
            return true;
        }

        bool ApplyJsonRowsToL2Side(const Json::Value* sideArr, L2PriceLevel* outLevels, u32 maxLevels, u32* outCount)
        {
            if (outCount) *outCount = 0;
            if (!Json::IsArray(sideArr) || !outLevels || !outCount || maxLevels == 0) return false;
            u32 n = 0;
            for (u32 i = 0; i < sideArr->ArrayValue.Count && n < maxLevels; i++)
            {
                const Json::Value* row = &sideArr->ArrayValue.Items[i];
                if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                f64 px = 0.0;
                f64 rawSz = 0.0;
                if (!TryParseJsonNumberFlexible(&row->ArrayValue.Items[0], &px) ||
                    !TryParseJsonNumberFlexible(&row->ArrayValue.Items[1], &rawSz))
                    continue;
                if (px <= 0.0 || rawSz < 0.0) continue;
                outLevels[n++] = {px, rawSz};
            }
            *outCount = n;
            return n > 0;
        }

        bool PeekFirstSideLevel(const Json::Value* sideArr, f64* outPx, f64* outRawSz)
        {
            if (!Json::IsArray(sideArr) || sideArr->ArrayValue.Count == 0) return false;
            const Json::Value* row = &sideArr->ArrayValue.Items[0];
            if (!Json::IsArray(row) || row->ArrayValue.Count < 2) return false;
            f64 px = 0.0, sz = 0.0;
            if (!TryParseJsonNumberFlexible(&row->ArrayValue.Items[0], &px) || !TryParseJsonNumberFlexible(&row->ArrayValue.Items[1], &sz))
                return false;
            if (px <= 0.0 || sz <= 0.0) return false;
            *outPx = px;
            *outRawSz = sz;
            return true;
        }

        bool TryParseJsonI64Flexible(const Json::Value* v, i64* outVal)
        {
            if (!v || !outVal) return false;
            if (Json::IsNumber(v))
            {
                const f64 num = v->NumberValue;
                if (!Json::IsFinite(&num) || num < -9223372036854774784.0 || num > 9223372036854774784.0) return false;
                *outVal = (i64)num;
                return true;
            }
            char buf[32] = {};
            u32 n = 0;
            if (!CopyTrimmedAsciiToken(v, 28, buf, &n)) return false;
            const char* startPtr = (buf[0] == '+') ? (buf + 1) : buf;
            const char* endPtr = buf + n;
            if (startPtr >= endPtr) return false;

            i64 parsed = 0;
            const auto res = std::from_chars(startPtr, endPtr, parsed, 10);
            if (res.ec != std::errc{} || res.ptr != endPtr) return false;
            *outVal = parsed;
            return true;
        }

        bool IsOkxEnvelopeCodeOk(const Json::Value* root)
        {
            if (!root) return false;
            if (Json::IsArray(root)) return true;
            if (!Json::IsObject(root)) return false;
            const Json::Value* codeVal = Json::Get(root, S("code"));
            if (!codeVal) return true;
            if (Json::IsString(codeVal))
                return codeVal->StringValue.Chars != nullptr && SStr_Compare(codeVal->StringValue.Chars, S("0")) == 0;
            if (Json::IsNumber(codeVal)) return ParseJsonU64Flexible(codeVal, 1) == 0;
            return false;
        }

        bool InitWsSingleObjEvent(const Json::Value* data, const SChar* argInstId, WsEventKind kind, const Json::Value** outItem,
                                  WsEvent* outEv)
        {
            const Json::Value* item = &data->ArrayValue.Items[0];
            if (!Json::IsObject(item)) return false;
            const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
            if (!instId || !instId[0]) return false;
            *outEv = {};
            outEv->Kind = kind;
            SStr_Copy(outEv->InstId, instId);
            outEv->TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
            *outItem = item;
            return true;
        }
    } // namespace

    bool TryParseJsonNumberFlexible(const Json::Value* v, f64* outValue)
    {
        if (!v || !outValue) return false;
        if (Json::IsNumber(v))
        {
            if (!Json::IsFinite(&v->NumberValue)) return false;
            *outValue = v->NumberValue;
            return true;
        }
        char buf[64] = {};
        u32 n = 0;
        if (!CopyTrimmedAsciiToken(v, 60, buf, &n)) return false;
        const char* startPtr = (buf[0] == '+') ? (buf + 1) : buf;
        const char* endPtr = buf + n;
        if (startPtr >= endPtr) return false;

        f64 parsed = 0.0;
        const auto res = std::from_chars(startPtr, endPtr, parsed);
        if (res.ec == std::errc{} && res.ptr == endPtr && Json::IsFinite(&parsed))
        {
            *outValue = parsed;
            return true;
        }
        return false;
    }

    f64 ParseJsonNumberFlexible(const Json::Value* v, f64 fallback)
    {
        f64 val = 0.0;
        return TryParseJsonNumberFlexible(v, &val) ? val : fallback;
    }

    u64 ParseJsonU64Flexible(const Json::Value* v, u64 fallback)
    {
        if (!v) return fallback;
        if (Json::IsNumber(v))
        {
            const f64 num = v->NumberValue;
            return (Json::IsFinite(&num) && num >= 0.0 && num < 18446744073709551616.0) ? (u64)num : fallback;
        }
        char buf[32] = {};
        u32 n = 0;
        if (!CopyTrimmedAsciiToken(v, 28, buf, &n) || buf[0] == '-') return fallback;
        const char* startPtr = (buf[0] == '+') ? (buf + 1) : buf;
        const char* endPtr = buf + n;
        if (startPtr >= endPtr) return fallback;

        u64 parsed = 0;
        const auto res = std::from_chars(startPtr, endPtr, parsed, 10);
        if (res.ec != std::errc{} || res.ptr == startPtr) return fallback;
        if (res.ptr != endPtr)
        {
            if (*res.ptr != '.') return fallback;
            for (const char* p = res.ptr + 1; p < endPtr; p++)
                if (*p < '0' || *p > '9') return fallback;
        }
        return parsed;
    }

    u64 BarIntervalDurationMs(u32 barIndex)
    {
        return BarDurationMs((i32)barIndex);
    }

    bool StartsWithAscii(const SChar* str, const char* prefix)
    {
        if (!str || !prefix) return false;
        for (u32 i = 0; prefix[i] != '\0'; i++)
            if (str[i] == u'\0' || str[i] != (SChar)(unsigned char)prefix[i]) return false;
        return true;
    }

    bool EndsWithIgnoreCaseAscii(const SChar* str, const SChar* suffix)
    {
        if (!str || !suffix) return false;
        const u32 strLen = SStr_Length(str), sufLen = SStr_Length(suffix);
        return strLen >= sufLen && SStr_CompareIgnoreCaseAscii(str + (strLen - sufLen), suffix) == 0;
    }

    void ExtractBaseBeforeDash(const SChar* instId, SChar* outBase, u32 outCap)
    {
        if (!outBase || outCap == 0) return;
        outBase[0] = u'\0';
        if (!instId) return;
        u32 pos = 0;
        while (instId[pos] != u'\0' && instId[pos] != u'-' && pos + 1 < outCap)
        {
            outBase[pos] = instId[pos];
            pos++;
        }
        outBase[pos] = u'\0';
    }

    const Json::Value* UnwrapOkxData(const Json::Value* root)
    {
        if (!root || !IsOkxEnvelopeCodeOk(root)) return nullptr;
        if (Json::IsArray(root)) return root;
        if (Json::IsObject(root))
        {
            if (const Json::Value* d = Json::Get(root, S("data"))) return d;
        }
        return root;
    }

    void ParseUtf8HttpBody(Http::Response* resp, Json::Value* outRoot, bool* outOk)
    {
        *outOk = false;
        if (!resp || !resp->Succeeded() || !resp->Body || resp->BodyLengthBytes == 0 || resp->BodyLengthBytes > (4ull << 20)) return;
        const u32 len8 = (u32)resp->BodyLengthBytes;
        SChar* u16 = SArena_PushArrayRaw<SChar>(resp->Arena, len8 + 2);
        const u32 len16 = SStr_FromUtf8((const char*)resp->Body, len8, u16, len8 + 1);
        u16[len16] = u'\0';
        bool parsed = false;
        *outRoot = Json::Parse(resp->Arena, u16, len16, &parsed);
        *outOk = parsed && IsOkxEnvelopeCodeOk(outRoot);
    }

    void AppendAscii(char* dst, u32 cap, u32* ioLen, const char* src)
    {
        if (!src || *ioLen + 1 >= cap) return;
        u32 pos = *ioLen;
        for (u32 i = 0; src[i] != '\0' && pos + 1 < cap; i++)
            dst[pos++] = src[i];
        dst[pos] = '\0';
        *ioLen = pos;
    }

    void CopySCharToSafeAscii(const SChar* src, char* dst, u32 cap)
    {
        if (!dst || cap == 0) return;
        dst[0] = '\0';
        if (!src) return;
        u32 pos = 0;
        for (u32 i = 0; src[i] != u'\0' && pos + 1 < cap; i++)
        {
            const SChar ch = src[i];
            if (ch >= 32 && ch < 127 && ch != u'"' && ch != u'\\') dst[pos++] = (char)ch;
        }
        dst[pos] = '\0';
    }

    void ParseJsonBookSideSorted(const Json::Value* sideArr, bool ascending, f64* outPx, f64* outRawSz, u32 maxLevels, u32* outCount)
    {
        if (!outPx || !outRawSz || !outCount || maxLevels == 0) return;
        *outCount = 0;
        const u32 cap = maxLevels < MaxL2BookTableLevels ? maxLevels : MaxL2BookTableLevels;
        L2PriceLevel sorted[MaxL2BookTableLevels] = {};
        u32 count = 0;
        if (!Json::IsArray(sideArr)) return;
        for (u32 i = 0; i < sideArr->ArrayValue.Count; i++)
        {
            const Json::Value* row = &sideArr->ArrayValue.Items[i];
            if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
            f64 px = 0.0, rawSz = 0.0;
            if (!TryParseJsonNumberFlexible(&row->ArrayValue.Items[0], &px) ||
                !TryParseJsonNumberFlexible(&row->ArrayValue.Items[1], &rawSz))
                continue;
            if (px <= 0.0 || rawSz < 0.0) continue;
            UpsertL2BookSide(sorted, cap, &count, ascending, px, rawSz);
        }
        for (u32 i = 0; i < count; i++)
        {
            outPx[i] = sorted[i].Price;
            outRawSz[i] = sorted[i].RawSize;
        }
        *outCount = count;
    }

    bool ParseOkxTradeObject(const Json::Value* item, const SChar* fallbackInstId, ParsedRawTrade* outTrade)
    {
        if (!outTrade || !Json::IsObject(item)) return false;
        const SChar* instId = Json::AsString(Json::Get(item, S("instId")), fallbackInstId);
        const SChar* sideStr = Json::AsString(Json::Get(item, S("side")));
        if (!instId || !instId[0] || !sideStr) return false;

        OrderSide side = OrderSide::Buy;
        if (SStr_CompareIgnoreCaseAscii(sideStr, S("buy")) == 0)
            side = OrderSide::Buy;
        else if (SStr_CompareIgnoreCaseAscii(sideStr, S("sell")) == 0)
            side = OrderSide::Sell;
        else
            return false;

        const f64 px = ParseJsonNumberFlexible(Json::Get(item, S("px")), 0.0);
        const f64 rawSz = ParseJsonNumberFlexible(Json::Get(item, S("sz")), 0.0);
        if (px <= 0.0 || rawSz <= 0.0) return false;

        *outTrade = {};
        SStr_Copy(outTrade->InstId, instId);
        outTrade->Price = px;
        outTrade->RawSize = rawSz;
        outTrade->TimestampMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
        outTrade->TradeId = ParseJsonU64Flexible(Json::Get(item, S("tradeId")), 0);
        outTrade->Side = side;
        return true;
    }

    bool ParseOkxCandleRow(const Json::Value* row, bool isSwap, f64 ctVal, CandleBar* outBar, bool* outUsedBaseVol)
    {
        if (outUsedBaseVol) *outUsedBaseVol = false;
        if (!outBar || !Json::IsArray(row) || row->ArrayValue.Count < 6) return false;

        CandleBar b = {};
        b.TimestampMs = ParseJsonU64Flexible(&row->ArrayValue.Items[0], 0);
        b.Open = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
        b.High = ParseJsonNumberFlexible(&row->ArrayValue.Items[2], 0.0);
        b.Low = ParseJsonNumberFlexible(&row->ArrayValue.Items[3], 0.0);
        b.Close = ParseJsonNumberFlexible(&row->ArrayValue.Items[4], 0.0);

        // SPOT: row[5] (vol) = base currency; SWAP: row[6] (volCcy) = base currency, row[5] (vol) = contracts
        bool usedBaseVol = !isSwap;
        if (isSwap)
        {
            f64 volCcy = 0.0;
            if (row->ArrayValue.Count >= 7 && TryParseJsonNumberFlexible(&row->ArrayValue.Items[6], &volCcy) && volCcy >= 0.0)
            {
                b.Volume = volCcy;
                usedBaseVol = true;
            }
            else
            {
                const f64 volContracts = ParseJsonNumberFlexible(&row->ArrayValue.Items[5], 0.0);
                b.Volume = ctVal > 0.0 ? (volContracts * ctVal) : volContracts;
                usedBaseVol = (ctVal > 0.0);
            }
        }
        else
        {
            b.Volume = ParseJsonNumberFlexible(&row->ArrayValue.Items[5], 0.0);
        }

        if (b.TimestampMs == 0 || b.Close <= 0.0) return false;
        *outBar = b;
        if (outUsedBaseVol) *outUsedBaseVol = usedBaseVol;
        return true;
    }

    void ResetWsL2Book(WsBridgeState* ws)
    {
        if (!ws) return;
        SLockAcquire(&ws->L2BookLock);
        ResetL2BookTable(&ws->L2Book);
        ResetBboOverlay(&ws->Bbo);
        memset(&ws->StagedBook, 0, sizeof(ws->StagedBook));
        SLockRelease(&ws->L2BookLock);
        SAtomicStore(&ws->StagedBookDirty, 0u);
        SAtomicStore(&ws->HasAuthoritativeWsBook, 0u);
    }

    void ParseAndStageWsMessage(WsBridgeState* ws, SArena* scratchArena, const char* utf8, u32 utf8Len)
    {
        if (!ws || !utf8 || utf8Len == 0 || (utf8Len == 4 && memcmp(utf8, "pong", 4) == 0) || utf8[0] != '{') return;

        SArenaTemp temp = SArena_BeginTemp(scratchArena);
        SChar* u16 = SArena_PushArrayRaw<SChar>(scratchArena, utf8Len + 2);
        const u32 len16 = SStr_FromUtf8(utf8, utf8Len, u16, utf8Len + 1);
        u16[len16] = u'\0';

        bool ok = false;
        const Json::Value root = Json::Parse(scratchArena, u16, len16, &ok);
        const Json::Value* arg = (ok && Json::IsObject(&root) && !Json::Get(&root, S("event"))) ? Json::Get(&root, S("arg")) : nullptr;
        const Json::Value* data = arg ? Json::Get(&root, S("data")) : nullptr;
        const SChar* channel = Json::IsObject(arg) ? Json::AsString(Json::Get(arg, S("channel"))) : nullptr;
        const SChar* argInstId = Json::IsObject(arg) ? Json::AsString(Json::Get(arg, S("instId"))) : nullptr;

        if (!channel || !channel[0] || !Json::IsArray(data) || data->ArrayValue.Count == 0)
        {
            SArena_EndTemp(temp);
            return;
        }

        WsEvent* ev = SArena_Push<WsEvent>(scratchArena);

        if (SStr_Compare(channel, S("tickers")) == 0)
        {
            for (u32 i = 0; i < data->ArrayValue.Count; i++)
            {
                const Json::Value* item = &data->ArrayValue.Items[i];
                if (!Json::IsObject(item)) continue;
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
                if (!instId || !instId[0]) continue;
                const SChar* instType = Json::AsString(Json::Get(item, S("instType")));

                memset(ev, 0, sizeof(*ev));
                ev->Kind = WsEventKind::Ticker;
                ev->IsSwap = (SStr_CompareIgnoreCaseAscii(instType, S("SWAP")) == 0) || EndsWithIgnoreCaseAscii(instId, S("-SWAP"));
                SStr_Copy(ev->InstId, instId);
                ev->TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                ev->Ticker.Last = ParseJsonNumberFlexible(Json::Get(item, S("last")), 0.0);
                ev->Ticker.Open24h = ParseJsonNumberFlexible(Json::Get(item, S("open24h")), 0.0);
                ev->Ticker.High24h = ParseJsonNumberFlexible(Json::Get(item, S("high24h")), 0.0);
                ev->Ticker.Low24h = ParseJsonNumberFlexible(Json::Get(item, S("low24h")), 0.0);
                ev->Ticker.Vol24hRaw = ParseJsonNumberFlexible(Json::Get(item, S("vol24h")), 0.0);
                ev->Ticker.VolCcy24hRaw = ParseJsonNumberFlexible(Json::Get(item, S("volCcy24h")), 0.0);
                ev->Ticker.AskPx = ParseJsonNumberFlexible(Json::Get(item, S("askPx")), 0.0);
                ev->Ticker.AskRawSz = ParseJsonNumberFlexible(Json::Get(item, S("askSz")), 0.0);
                ev->Ticker.BidPx = ParseJsonNumberFlexible(Json::Get(item, S("bidPx")), 0.0);
                ev->Ticker.BidRawSz = ParseJsonNumberFlexible(Json::Get(item, S("bidSz")), 0.0);
                EnqueueWsEvent(ws, *ev);
            }
        }
        else if (SStr_Compare(channel, S("bbo-tbt")) == 0)
        {
            const Json::Value* bObj = &data->ArrayValue.Items[0];
            const SChar* instId = Json::IsObject(bObj) ? Json::AsString(Json::Get(bObj, S("instId")), argInstId) : nullptr;
            if (Json::IsObject(bObj) && instId && instId[0])
            {
                const u64 tsMs = ParseJsonU64Flexible(Json::Get(bObj, S("ts")), 0);
                f64 askPx = 0.0, askSz = 0.0, bidPx = 0.0, bidSz = 0.0;
                const bool hasAsk = PeekFirstSideLevel(Json::Get(bObj, S("asks")), &askPx, &askSz);
                const bool hasBid = PeekFirstSideLevel(Json::Get(bObj, S("bids")), &bidPx, &bidSz);
                bool staged = false;
                bool matchedPrimaryBook = false;

                SLockAcquire(&ws->L2BookLock);
                matchedPrimaryBook = ws->L2Book.HasSnapshot && SStr_CompareIgnoreCaseAscii(ws->L2Book.InstId, instId) == 0;
                if (matchedPrimaryBook &&
                    ApplyBboTickOverlay(&ws->L2Book, &ws->Bbo, instId, tsMs, hasAsk, askPx, askSz, hasBid, bidPx, bidSz))
                {
                    staged = SynthesizeMergedL2Book(ws->L2Book, ws->Bbo, &ws->StagedBook);
                }
                SLockRelease(&ws->L2BookLock);

                if (staged)
                {
                    SAtomicStore(&ws->StagedBookDirty, 1u);
                    NotifyWsUiThread(ws);
                }
                else if (!matchedPrimaryBook && (hasAsk || hasBid))
                {
                    memset(ev, 0, sizeof(*ev));
                    ev->Kind = WsEventKind::BboQuote;
                    SStr_Copy(ev->InstId, instId);
                    ev->TsMs = tsMs;
                    ev->Bbo.AskPx = hasAsk ? askPx : 0.0;
                    ev->Bbo.AskRawSz = hasAsk ? askSz : 0.0;
                    ev->Bbo.BidPx = hasBid ? bidPx : 0.0;
                    ev->Bbo.BidRawSz = hasBid ? bidSz : 0.0;
                    EnqueueWsEvent(ws, *ev);
                }
            }
        }
        else if (SStr_Compare(channel, S("books")) == 0 || SStr_Compare(channel, S("books5")) == 0)
        {
            const Json::Value* bObj = &data->ArrayValue.Items[0];
            const SChar* instId = Json::IsObject(bObj) ? Json::AsString(Json::Get(bObj, S("instId")), argInstId) : nullptr;
            if (Json::IsObject(bObj) && instId && instId[0])
            {
                const bool isBooks5 = (SStr_Compare(channel, S("books5")) == 0);
                const SChar* action = Json::AsString(Json::Get(&root, S("action")));
                if (!action || !action[0]) action = Json::AsString(Json::Get(bObj, S("action")));
                const bool isUpdate = !isBooks5 && action && (SStr_CompareIgnoreCaseAscii(action, S("update")) == 0);

                i64 seqId = 0;
                i64 prevSeqId = -1;
                const bool hasSeq = !isBooks5 && TryParseJsonI64Flexible(Json::Get(bObj, S("seqId")), &seqId);
                const bool hasPrevSeq = !isBooks5 && TryParseJsonI64Flexible(Json::Get(bObj, S("prevSeqId")), &prevSeqId);
                const u64 tsMs = ParseJsonU64Flexible(Json::Get(bObj, S("ts")), 0);

                L2PriceLevel* askDelta = SArena_PushArrayRaw<L2PriceLevel>(scratchArena, MaxL2BookTableLevels);
                L2PriceLevel* bidDelta = SArena_PushArrayRaw<L2PriceLevel>(scratchArena, MaxL2BookTableLevels);
                u32 askDeltaCount = 0, bidDeltaCount = 0;
                ApplyJsonRowsToL2Side(Json::Get(bObj, S("asks")), askDelta, MaxL2BookTableLevels, &askDeltaCount);
                ApplyJsonRowsToL2Side(Json::Get(bObj, S("bids")), bidDelta, MaxL2BookTableLevels, &bidDeltaCount);

                bool staged = false;
                bool requestResync = false;
                bool hasAuth = false;

                SLockAcquire(&ws->L2BookLock);
                if (ApplyAuthoritativeBooksDelta(&ws->L2Book, &ws->Bbo, instId, isUpdate, hasSeq, seqId, hasPrevSeq, prevSeqId, tsMs,
                                                 askDelta, askDeltaCount, bidDelta, bidDeltaCount, &requestResync))
                {
                    staged = SynthesizeMergedL2Book(ws->L2Book, ws->Bbo, &ws->StagedBook);
                    hasAuth = ws->L2Book.HasSnapshot && (ws->L2Book.AskCount > 0 || ws->L2Book.BidCount > 0);
                }
                SLockRelease(&ws->L2BookLock);

                SAtomicStore(&ws->HasAuthoritativeWsBook, hasAuth ? 1u : 0u);
                if (requestResync)
                {
                    SAtomicStore(&ws->BookResyncRequested, 1u);
                    SAtomicStore(&ws->BookRestRefreshNeeded, 1u);
                    SEventSignal(&ws->ControlWakeEvent);
                    NotifyWsUiThread(ws);
                }
                if (staged)
                {
                    SAtomicStore(&ws->StagedBookDirty, 1u);
                    NotifyWsUiThread(ws);
                }
            }
        }
        else if (SStr_Compare(channel, S("trades")) == 0 || SStr_Compare(channel, S("trades-all")) == 0)
        {
            const u32 n = data->ArrayValue.Count;
            const u64 firstTs = ParseJsonU64Flexible(Json::Get(&data->ArrayValue.Items[0], S("ts")), 0);
            const u64 lastTs = n > 1 ? ParseJsonU64Flexible(Json::Get(&data->ArrayValue.Items[n - 1], S("ts")), 0) : firstTs;
            const u64 firstId = ParseJsonU64Flexible(Json::Get(&data->ArrayValue.Items[0], S("tradeId")), 0);
            const u64 lastId = n > 1 ? ParseJsonU64Flexible(Json::Get(&data->ArrayValue.Items[n - 1], S("tradeId")), 0) : firstId;
            const bool newestFirst = (n > 1) && ((firstId > 0 && lastId > 0) ? (firstId > lastId) : (firstTs > lastTs));

            for (u32 step = 0; step < n; step++)
            {
                const u32 idx = newestFirst ? (n - 1 - step) : step;
                ParsedRawTrade tr = {};
                if (ParseOkxTradeObject(&data->ArrayValue.Items[idx], argInstId, &tr))
                {
                    memset(ev, 0, sizeof(*ev));
                    ev->Kind = WsEventKind::Trade;
                    SStr_Copy(ev->InstId, tr.InstId);
                    ev->TsMs = tr.TimestampMs;
                    ev->Trade.Price = tr.Price;
                    ev->Trade.RawSize = tr.RawSize;
                    ev->Trade.TradeId = tr.TradeId;
                    ev->Trade.Side = tr.Side;
                    EnqueueWsEvent(ws, *ev);
                }
            }
        }
        else if (SStr_Compare(channel, S("mark-price")) == 0 || SStr_Compare(channel, S("index-tickers")) == 0)
        {
            const bool isMark = (SStr_Compare(channel, S("mark-price")) == 0);
            const Json::Value* item = nullptr;
            if (InitWsSingleObjEvent(data, argInstId, isMark ? WsEventKind::MarkPrice : WsEventKind::IndexPrice, &item, ev))
            {
                ev->Aux.Val1 = ParseJsonNumberFlexible(Json::Get(item, isMark ? S("markPx") : S("idxPx")), 0.0);
                if (ev->Aux.Val1 > 0.0) EnqueueWsEvent(ws, *ev);
            }
        }
        else if (SStr_Compare(channel, S("funding-rate")) == 0)
        {
            const Json::Value* item = nullptr;
            if (InitWsSingleObjEvent(data, argInstId, WsEventKind::FundingRate, &item, ev) &&
                TryParseJsonNumberFlexible(Json::Get(item, S("fundingRate")), &ev->Aux.Val1))
            {
                ev->HasAux2 = TryParseJsonNumberFlexible(Json::Get(item, S("nextFundingRate")), &ev->Aux.Val2);
                const u64 fTime = ParseJsonU64Flexible(Json::Get(item, S("fundingTime")), 0);
                const u64 nextTime = ParseJsonU64Flexible(Json::Get(item, S("nextFundingTime")), 0);
                ev->Aux.TimeMs = (fTime > 0 && (ev->TsMs == 0 || fTime > ev->TsMs)) ? fTime : (nextTime > 0 ? nextTime : fTime);
                EnqueueWsEvent(ws, *ev);
            }
        }
        else if (SStr_Compare(channel, S("open-interest")) == 0)
        {
            const Json::Value* item = nullptr;
            if (InitWsSingleObjEvent(data, argInstId, WsEventKind::OpenInterest, &item, ev))
            {
                ev->Aux.Val1 = ParseJsonNumberFlexible(Json::Get(item, S("oiCcy")), 0.0);
                ev->Aux.Val2 = ParseJsonNumberFlexible(Json::Get(item, S("oiUsd")), 0.0);
                ev->Aux.Val3 = ParseJsonNumberFlexible(Json::Get(item, S("oi")), 0.0);
                EnqueueWsEvent(ws, *ev);
            }
        }
        else if (StartsWithAscii(channel, "candle") && SStr_Length(channel) > 6 && argInstId && argInstId[0])
        {
            const bool isSwap = EndsWithIgnoreCaseAscii(argInstId, S("-SWAP"));
            for (u32 i = 0; i < data->ArrayValue.Count; i++)
            {
                memset(ev, 0, sizeof(*ev));
                ev->Kind = WsEventKind::Candle;
                ev->IsSwap = isSwap;
                SStr_Copy(ev->InstId, argInstId);
                SStr_Copy(ev->BarName, channel + 6);
                bool usedBaseVol = false;
                if (ParseOkxCandleRow(&data->ArrayValue.Items[i], isSwap, 0.0, &ev->Candle, &usedBaseVol))
                {
                    ev->HasAux2 = usedBaseVol;
                    EnqueueWsEvent(ws, *ev);
                }
            }
        }

        SArena_EndTemp(temp);
    }
} // namespace Trade::Bridge::Detail
