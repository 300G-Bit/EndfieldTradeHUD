#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <charconv>
#include <cmath>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        bool IsUsdStablecoin(const SChar* ccy)
        {
            static const SChar* const kStables[] = {S("USDT"), S("USDC"), S("USDG"), S("DAI"), S("PYUSD"), S("FDUSD"), S("USD")};
            if (!ccy || !ccy[0]) return false;
            for (const SChar* st : kStables)
                if (SStr_CompareIgnoreCaseAscii(ccy, st) == 0) return true;
            return false;
        }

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

        void ParseWsBookSide(const Json::Value* sideArr, f64* outPx, f64* outSz, u32* outCount)
        {
            if (!Json::IsArray(sideArr)) return;
            for (u32 i = 0; i < sideArr->ArrayValue.Count && *outCount < 5; i++)
            {
                const Json::Value* row = &sideArr->ArrayValue.Items[i];
                if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
                if (px <= 0.0) continue;
                const u32 slot = (*outCount)++;
                outPx[slot] = px;
                outSz[slot] = sz;
            }
        }

        void UpsertRealBalance(OkxRealSnapshot* snap, const SChar* ccy, f64 total, f64 avail, f64 frozen, f64 usdVal,
                               bool isUnvaluedFunding, OkxAccountParseMeta* meta)
        {
            if (!ccy || !ccy[0] || total <= 1e-9) return;
            for (u32 i = 0; i < snap->BalanceCount; i++)
            {
                if (SStr_CompareIgnoreCaseAscii(snap->Balances[i].Ccy, ccy) == 0)
                {
                    snap->Balances[i].TotalBal += total;
                    snap->Balances[i].AvailBal += avail;
                    snap->Balances[i].FrozenBal += frozen;
                    snap->Balances[i].UsdValue += usdVal;
                    if (isUnvaluedFunding && meta && i < MaxRealBalances) meta->UnvaluedFundingQty[i] += total;
                    return;
                }
            }
            if (snap->BalanceCount < MaxRealBalances)
            {
                const u32 slotIdx = snap->BalanceCount++;
                RealAssetItem& item = snap->Balances[slotIdx];
                item = {};
                SStr_Copy(item.Ccy, ccy);
                item.TotalBal = total;
                item.AvailBal = avail;
                item.FrozenBal = frozen;
                item.UsdValue = usdVal;
                if (isUnvaluedFunding && meta) meta->UnvaluedFundingQty[slotIdx] += total;
            }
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

        void SumBalanceUsdIfNoValuation(OkxRealSnapshot* snap, bool gotValuation)
        {
            if (gotValuation || snap->TotalValuationUsdt > 0.0) return;
            for (u32 i = 0; i < snap->BalanceCount; i++)
                snap->TotalValuationUsdt += snap->Balances[i].UsdValue;
        }

        bool IsSectionAvailable(const Json::Value* secObj)
        {
            if (!secObj) return false;
            if (Json::IsArray(secObj)) return true;
            if (!Json::IsObject(secObj)) return false;
            if (const Json::Value* avail = Json::Get(secObj, S("available"))) return Json::AsBool(avail, false);
            return Json::Get(secObj, S("error")) == nullptr;
        }

        bool ParseValuationObject(const Json::Value* item, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
        {
            if (!Json::IsObject(item)) return false;
            bool gotAny = false;
            f64 totalBal = 0.0;
            if (TryParseJsonNumberFlexible(Json::Get(item, S("totalBal")), &totalBal) && totalBal >= 0.0)
            {
                snap->TotalValuationUsdt = totalBal;
                gotAny = true;
                if (meta) meta->GotValuationTotal = true;
            }
            if (const Json::Value* det = Json::Get(item, S("details")); Json::IsObject(det))
            {
                f64 funding = 0.0;
                if (TryParseJsonNumberFlexible(Json::Get(det, S("funding")), &funding) && funding >= 0.0)
                {
                    snap->FundingTotalUsdt = funding;
                    if (meta) meta->GotFundingValuation = true;
                }
                const f64 trading = ParseJsonNumberFlexible(Json::Get(det, S("trading")), 0.0);
                if (trading > 0.0 && snap->TradingEquityUsdt <= 0.0) snap->TradingEquityUsdt = trading;
            }
            return gotAny;
        }

        bool ParseTradingObject(const Json::Value* trItem, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
        {
            if (!Json::IsObject(trItem)) return false;
            bool gotTrading = false;
            f64 totalEq = 0.0;
            if (TryParseJsonNumberFlexible(Json::Get(trItem, S("totalEq")), &totalEq) && totalEq >= 0.0)
            {
                snap->TradingEquityUsdt = totalEq;
                gotTrading = true;
            }
            if (const Json::Value* details = Json::Get(trItem, S("details")); Json::IsArray(details))
            {
                gotTrading = true;
                for (u32 i = 0; i < details->ArrayValue.Count; i++)
                {
                    const Json::Value* d = &details->ArrayValue.Items[i];
                    if (!Json::IsObject(d)) continue;
                    const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                    const f64 eq = ParseJsonNumberFlexible(Json::Get(d, S("eq")), ParseJsonNumberFlexible(Json::Get(d, S("cashBal")), 0.0));
                    const f64 avail =
                        ParseJsonNumberFlexible(Json::Get(d, S("availBal")), ParseJsonNumberFlexible(Json::Get(d, S("availEq")), 0.0));
                    const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                    const f64 eqUsd = ParseJsonNumberFlexible(Json::Get(d, S("eqUsd")), IsUsdStablecoin(ccy) ? eq : 0.0);
                    UpsertRealBalance(snap, ccy, eq, avail, frozen, eqUsd, false, meta);
                }
            }
            if (gotTrading && meta) meta->GotTradingBalance = true;
            return gotTrading;
        }

        bool ParseFundingArray(const Json::Value* details, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
        {
            if (!Json::IsArray(details)) return false;
            if (meta) meta->GotFundingBalance = true;
            f64 stableFunding = 0.0;
            for (u32 i = 0; i < details->ArrayValue.Count; i++)
            {
                const Json::Value* d = &details->ArrayValue.Items[i];
                if (!Json::IsObject(d)) continue;
                const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                const f64 bal = ParseJsonNumberFlexible(Json::Get(d, S("bal")), 0.0);
                const f64 avail = ParseJsonNumberFlexible(Json::Get(d, S("availBal")), 0.0);
                const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                const bool isUsd = IsUsdStablecoin(ccy);
                if (isUsd) stableFunding += bal;
                UpsertRealBalance(snap, ccy, bal, avail, frozen, isUsd ? bal : 0.0, !isUsd, meta);
            }
            if (!(meta && meta->GotFundingValuation) && stableFunding > 0.0) snap->FundingTotalUsdt += stableFunding;
            return true;
        }

        f64 LookupCurrencyUsdtPrice(const EngineState* eng, const SChar* ccy)
        {
            if (!eng || !ccy || !ccy[0]) return 0.0;
            if (IsUsdStablecoin(ccy)) return 1.0;

            SChar ids[2][32] = {};
            SStr_Format(ids[0], S("%s-USDT"), ccy);
            SStr_Format(ids[1], S("%s-USDT-SWAP"), ccy);
            for (u32 k = 0; k < 2; k++)
            {
                const i32 instIdx = FindInstrumentIndex(eng, ids[k]);
                if (instIdx >= 0 && eng->Instruments[instIdx].LastPrice > 0.0) return eng->Instruments[instIdx].LastPrice;
                const i32 catIdx = FindCatalogIndex(eng, ids[k]);
                if (catIdx >= 0 && eng->Catalog[catIdx].LastPrice > 0.0) return eng->Catalog[catIdx].LastPrice;
            }
            return 0.0;
        }

        void ParseOkxFeeJsonCommon(const Json::Value* feeJson, bool preferUsdt, f64* ioMaker, f64* ioTaker)
        {
            if (!feeJson) return;
            const Json::Value* arr = UnwrapOkxData(feeJson);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0 || !Json::IsObject(&arr->ArrayValue.Items[0])) return;
            const Json::Value* f = &arr->ArrayValue.Items[0];

            f64 rawMaker = 0.0, rawTaker = 0.0;
            const bool hasMaker = (preferUsdt && TryParseJsonNumberFlexible(Json::Get(f, S("makerU")), &rawMaker)) ||
                                  TryParseJsonNumberFlexible(Json::Get(f, S("maker")), &rawMaker);
            const bool hasTaker = (preferUsdt && TryParseJsonNumberFlexible(Json::Get(f, S("takerU")), &rawTaker)) ||
                                  TryParseJsonNumberFlexible(Json::Get(f, S("taker")), &rawTaker);

            // OKX v5 returns negative values for fee charges, "0" for zero-fee promos, and positive values for VIP maker rebates.
            const bool okxSigned = hasTaker ? (rawTaker <= 0.0) : (rawMaker <= 0.0);
            if (hasMaker)
            {
                const f64 mk = okxSigned ? -rawMaker : rawMaker;
                if (mk >= -0.01 && mk < 0.05) *ioMaker = mk;
            }
            if (hasTaker)
            {
                const f64 tk = okxSigned ? -rawTaker : rawTaker;
                if (tk >= 0.0 && tk < 0.05) *ioTaker = tk;
            }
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
        static constexpr u64 kDurations[6] = {60000ull, 300000ull, 900000ull, 3600000ull, 14400000ull, 86400000ull};
        return barIndex < 6 ? kDurations[barIndex] : 900000ull;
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
        if (!root) return nullptr;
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
        *outRoot = Json::Parse(resp->Arena, u16, len16, outOk);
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

        if (SStr_Compare(channel, S("tickers")) == 0)
        {
            for (u32 i = 0; i < data->ArrayValue.Count; i++)
            {
                const Json::Value* item = &data->ArrayValue.Items[i];
                if (!Json::IsObject(item)) continue;
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
                if (!instId || !instId[0]) continue;
                const SChar* instType = Json::AsString(Json::Get(item, S("instType")));

                WsEvent ev = {};
                ev.Kind = WsEventKind::Ticker;
                ev.IsSwap = (SStr_CompareIgnoreCaseAscii(instType, S("SWAP")) == 0) || EndsWithIgnoreCaseAscii(instId, S("-SWAP"));
                SStr_Copy(ev.InstId, instId);
                ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                ev.Ticker.Last = ParseJsonNumberFlexible(Json::Get(item, S("last")), 0.0);
                ev.Ticker.Open24h = ParseJsonNumberFlexible(Json::Get(item, S("open24h")), 0.0);
                ev.Ticker.High24h = ParseJsonNumberFlexible(Json::Get(item, S("high24h")), 0.0);
                ev.Ticker.Low24h = ParseJsonNumberFlexible(Json::Get(item, S("low24h")), 0.0);
                ev.Ticker.Vol24hRaw = ParseJsonNumberFlexible(Json::Get(item, S("vol24h")), 0.0);
                ev.Ticker.VolCcy24hRaw = ParseJsonNumberFlexible(Json::Get(item, S("volCcy24h")), 0.0);
                EnqueueWsEvent(ws, ev);
            }
        }
        else if (SStr_Compare(channel, S("books5")) == 0)
        {
            const Json::Value* bObj = &data->ArrayValue.Items[0];
            if (Json::IsObject(bObj) && argInstId && argInstId[0])
            {
                WsEvent ev = {};
                ev.Kind = WsEventKind::Book5;
                SStr_Copy(ev.InstId, argInstId);
                ev.TsMs = ParseJsonU64Flexible(Json::Get(bObj, S("ts")), 0);
                ParseWsBookSide(Json::Get(bObj, S("asks")), ev.Book5.AskPx, ev.Book5.AskRawSz, &ev.Book5.AskCount);
                ParseWsBookSide(Json::Get(bObj, S("bids")), ev.Book5.BidPx, ev.Book5.BidRawSz, &ev.Book5.BidCount);
                if (ev.Book5.AskCount > 0 || ev.Book5.BidCount > 0) EnqueueWsEvent(ws, ev);
            }
        }
        else if (SStr_Compare(channel, S("mark-price")) == 0 || SStr_Compare(channel, S("index-tickers")) == 0)
        {
            const bool isMark = (SStr_Compare(channel, S("mark-price")) == 0);
            const Json::Value* item = nullptr;
            WsEvent ev = {};
            if (InitWsSingleObjEvent(data, argInstId, isMark ? WsEventKind::MarkPrice : WsEventKind::IndexPrice, &item, &ev))
            {
                ev.Aux.Val1 = ParseJsonNumberFlexible(Json::Get(item, isMark ? S("markPx") : S("idxPx")), 0.0);
                if (ev.Aux.Val1 > 0.0) EnqueueWsEvent(ws, ev);
            }
        }
        else if (SStr_Compare(channel, S("funding-rate")) == 0)
        {
            const Json::Value* item = nullptr;
            WsEvent ev = {};
            if (InitWsSingleObjEvent(data, argInstId, WsEventKind::FundingRate, &item, &ev) &&
                TryParseJsonNumberFlexible(Json::Get(item, S("fundingRate")), &ev.Aux.Val1))
            {
                ev.HasAux2 = TryParseJsonNumberFlexible(Json::Get(item, S("nextFundingRate")), &ev.Aux.Val2);
                const u64 fTime = ParseJsonU64Flexible(Json::Get(item, S("fundingTime")), 0);
                const u64 nextTime = ParseJsonU64Flexible(Json::Get(item, S("nextFundingTime")), 0);
                ev.Aux.TimeMs = (fTime > 0 && (ev.TsMs == 0 || fTime > ev.TsMs)) ? fTime : (nextTime > 0 ? nextTime : fTime);
                EnqueueWsEvent(ws, ev);
            }
        }
        else if (SStr_Compare(channel, S("open-interest")) == 0)
        {
            const Json::Value* item = nullptr;
            WsEvent ev = {};
            if (InitWsSingleObjEvent(data, argInstId, WsEventKind::OpenInterest, &item, &ev))
            {
                ev.Aux.Val1 = ParseJsonNumberFlexible(Json::Get(item, S("oiCcy")), 0.0);
                ev.Aux.Val2 = ParseJsonNumberFlexible(Json::Get(item, S("oiUsd")), 0.0);
                ev.Aux.Val3 = ParseJsonNumberFlexible(Json::Get(item, S("oi")), 0.0);
                EnqueueWsEvent(ws, ev);
            }
        }
        else if (StartsWithAscii(channel, "candle") && SStr_Length(channel) > 6 && argInstId && argInstId[0])
        {
            const bool isSwap = EndsWithIgnoreCaseAscii(argInstId, S("-SWAP"));
            for (u32 i = 0; i < data->ArrayValue.Count; i++)
            {
                WsEvent ev = {};
                ev.Kind = WsEventKind::Candle;
                ev.IsSwap = isSwap;
                SStr_Copy(ev.InstId, argInstId);
                SStr_Copy(ev.BarName, channel + 6);
                bool usedBaseVol = false;
                if (ParseOkxCandleRow(&data->ArrayValue.Items[i], isSwap, 0.0, &ev.Candle, &usedBaseVol))
                {
                    ev.HasAux2 = usedBaseVol;
                    EnqueueWsEvent(ws, ev);
                }
            }
        }

        SArena_EndTemp(temp);
    }

    void ParseOkxAuthStatusJson(const Json::Value* authVal, OkxRealSnapshot* snap)
    {
        if (!authVal || !snap || !Json::IsObject(authVal)) return;
        const SChar* status = Json::AsString(Json::Get(authVal, S("status")));
        snap->CliLoggedIn = (SStr_CompareIgnoreCaseAscii(status, S("logged_in")) == 0);
    }

    void ParseOkxBalanceAllJson(const Json::Value* balAll, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
    {
        if (!balAll || !snap || !Json::IsObject(balAll)) return;
        const Json::Value* root = UnwrapOkxData(balAll);
        if (!Json::IsObject(root)) root = balAll;

        bool gotVal = false, gotTr = false, gotFd = false;
        if (const Json::Value* valObj = Json::Get(root, S("valuation")); IsSectionAvailable(valObj))
            gotVal = ParseValuationObject(valObj, snap, meta);

        if (const Json::Value* trObj = Json::Get(root, S("trading")); IsSectionAvailable(trObj))
        {
            const Json::Value* trItem = Json::IsArray(trObj) && trObj->ArrayValue.Count > 0 ? &trObj->ArrayValue.Items[0] : trObj;
            gotTr = ParseTradingObject(trItem, snap, meta);
        }

        if (const Json::Value* fdObj = Json::Get(root, S("funding")); IsSectionAvailable(fdObj))
        {
            const Json::Value* details = Json::IsArray(fdObj) ? fdObj : (Json::IsObject(fdObj) ? Json::Get(fdObj, S("details")) : nullptr);
            gotFd = ParseFundingArray(details, snap, meta);
        }

        SumBalanceUsdIfNoValuation(snap, gotVal);
        snap->Synced = (gotTr || gotFd || gotVal);
    }

    void ParseOkxRestAssetValuationJson(const Json::Value* valJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
    {
        if (!valJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(valJson);
        if (Json::IsArray(arr) && arr->ArrayValue.Count > 0) ParseValuationObject(&arr->ArrayValue.Items[0], snap, meta);
    }

    void ParseOkxRestTradingBalanceJson(const Json::Value* trJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
    {
        if (!trJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(trJson);
        if (Json::IsArray(arr) && arr->ArrayValue.Count > 0) ParseTradingObject(&arr->ArrayValue.Items[0], snap, meta);
        if (!(meta && meta->GotValuationTotal) && snap->TotalValuationUsdt <= 0.0 && snap->TradingEquityUsdt > 0.0)
            snap->TotalValuationUsdt = snap->TradingEquityUsdt + snap->FundingTotalUsdt;
    }

    void ParseOkxRestFundingBalancesJson(const Json::Value* fdJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
    {
        if (!fdJson || !snap) return;
        ParseFundingArray(UnwrapOkxData(fdJson), snap, meta);
        SumBalanceUsdIfNoValuation(snap, meta && meta->GotValuationTotal);
    }

    void ParseOkxPositionsJson(const Json::Value* posJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta)
    {
        if (!posJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(posJson);
        if (!Json::IsArray(arr)) return;

        for (u32 i = 0; i < arr->ArrayValue.Count && snap->PositionCount < MaxRealPositions; i++)
        {
            const Json::Value* p = &arr->ArrayValue.Items[i];
            if (!Json::IsObject(p)) continue;
            const SChar* instId = Json::AsString(Json::Get(p, S("instId")));
            const f64 rawPos = ParseJsonNumberFlexible(Json::Get(p, S("pos")), 0.0);
            if (!instId || !instId[0] || fabs(rawPos) <= 1e-9) continue;

            const SChar* instTypeStr = Json::AsString(Json::Get(p, S("instType")));
            const SChar* posSideStr = Json::AsString(Json::Get(p, S("posSide")));
            f64 jsonCtVal = 0.0;
            const bool hasJsonCtVal = TryParseJsonNumberFlexible(Json::Get(p, S("ctVal")), &jsonCtVal) && jsonCtVal > 0.0;
            const bool isContractDeriv = (SStr_CompareIgnoreCaseAscii(instTypeStr, S("SWAP")) == 0) ||
                                         (SStr_CompareIgnoreCaseAscii(instTypeStr, S("FUTURES")) == 0) ||
                                         EndsWithIgnoreCaseAscii(instId, S("-SWAP"));

            const u32 posIdx = snap->PositionCount++;
            RealPositionItem& rp = snap->Positions[posIdx];
            rp = {};
            SStr_Copy(rp.InstId, instId);
            rp.Type = (SStr_CompareIgnoreCaseAscii(instTypeStr, S("SPOT")) == 0) ? InstType::Spot : InstType::Swap;
            rp.Side = SStr_CompareIgnoreCaseAscii(posSideStr, S("short")) == 0  ? PosSide::Short
                      : SStr_CompareIgnoreCaseAscii(posSideStr, S("long")) == 0 ? PosSide::Long
                                                                                : (rawPos >= 0.0 ? PosSide::Long : PosSide::Short);

            rp.Quantity = fabs(rawPos) * (hasJsonCtVal ? jsonCtVal : 1.0);
            if (!hasJsonCtVal && isContractDeriv && meta && posIdx < 32) meta->PosNeedsCtValMask |= (1u << posIdx);
            rp.AvgEntry = ParseJsonNumberFlexible(Json::Get(p, S("avgPx")), 0.0);
            rp.MarkPrice = ParseJsonNumberFlexible(Json::Get(p, S("markPx")), rp.AvgEntry);
            rp.UnrealizedPnl = ParseJsonNumberFlexible(Json::Get(p, S("upl")), 0.0);
            rp.Leverage = ParseJsonNumberFlexible(Json::Get(p, S("lever")), 1.0);
            rp.MarginUsed = ParseJsonNumberFlexible(Json::Get(p, S("margin")), ParseJsonNumberFlexible(Json::Get(p, S("imr")), 0.0));
        }
    }

    void ParseOkxSwapFeesJson(const Json::Value* feeSwapJson, OkxRealSnapshot* snap)
    {
        if (snap) ParseOkxFeeJsonCommon(feeSwapJson, true, &snap->SwapMakerFee, &snap->SwapTakerFee);
    }

    void ParseOkxSpotFeesJson(const Json::Value* feeSpotJson, OkxRealSnapshot* snap)
    {
        if (snap) ParseOkxFeeJsonCommon(feeSpotJson, false, &snap->SpotMakerFee, &snap->SpotTakerFee);
    }

    void EnrichOkxSnapshotFromMarket(const EngineState* eng, OkxRealSnapshot* snap, const OkxAccountParseMeta& meta)
    {
        if (!eng || !snap) return;

        for (u32 i = 0; i < snap->PositionCount && i < 32; i++)
        {
            RealPositionItem& rp = snap->Positions[i];
            f64 ctVal = 0.0, livePx = 0.0;
            const i32 instIdx = FindInstrumentIndex(eng, rp.InstId);
            if (instIdx >= 0)
            {
                ctVal = eng->Instruments[instIdx].ContractVal;
                livePx =
                    eng->Instruments[instIdx].MarkPrice > 0.0 ? eng->Instruments[instIdx].MarkPrice : eng->Instruments[instIdx].LastPrice;
            }
            const i32 catIdx = (ctVal <= 0.0 || livePx <= 0.0) ? FindCatalogIndex(eng, rp.InstId) : -1;
            if (catIdx >= 0)
            {
                if (ctVal <= 0.0) ctVal = eng->Catalog[catIdx].ContractVal;
                if (livePx <= 0.0) livePx = eng->Catalog[catIdx].LastPrice;
            }
            if ((meta.PosNeedsCtValMask & (1u << i)) != 0 && ctVal > 0.0) rp.Quantity *= ctVal;
            if (rp.MarkPrice <= 0.0 && livePx > 0.0) rp.MarkPrice = livePx;
        }

        f64 addedFundingUsd = 0.0;
        for (u32 i = 0; i < snap->BalanceCount && i < MaxRealBalances; i++)
        {
            const f64 unvaluedQty = meta.UnvaluedFundingQty[i];
            if (unvaluedQty <= 1e-9) continue;
            RealAssetItem& item = snap->Balances[i];
            f64 px = LookupCurrencyUsdtPrice(eng, item.Ccy);
            const f64 valuedQty = item.TotalBal - unvaluedQty;
            if (px <= 0.0 && valuedQty > 1e-9 && item.UsdValue > 0.0) px = item.UsdValue / valuedQty;
            if (px > 0.0)
            {
                const f64 addUsd = unvaluedQty * px;
                item.UsdValue += addUsd;
                addedFundingUsd += addUsd;
            }
        }

        if (!meta.GotFundingValuation && addedFundingUsd > 0.0) snap->FundingTotalUsdt += addedFundingUsd;
        if (!meta.GotValuationTotal)
        {
            f64 sumUsd = 0.0;
            for (u32 i = 0; i < snap->BalanceCount; i++)
                sumUsd += snap->Balances[i].UsdValue;
            const f64 acctSum = snap->TradingEquityUsdt + snap->FundingTotalUsdt;
            snap->TotalValuationUsdt = acctSum > sumUsd ? acctSum : sumUsd;
        }
    }

    void FinalizeOkxSnapshotStatus(OkxRealSnapshot* snap, UiLang lang)
    {
        if (!snap) return;
        const bool isEn = (lang == UiLang::EnUS);
        if (snap->Synced)
        {
            const SChar* via = isEn ? (snap->ApiConnected ? S("API KEY READ-ONLY") : S("CLI OAUTH READ-ONLY"))
                                    : (snap->ApiConnected ? S("API Key 只读") : S("CLI OAuth 只读"));
            SStr_Format(snap->StatusNote,
                        isEn ? S("OKX CONNECTED (%s) // ASSETS: %u | POS: %u | NET: %.2f USDT")
                             : S("OKX 已连接（%s） // 资产: %u | 持仓: %u | 净值: %.2f USDT"),
                        via, snap->BalanceCount, snap->PositionCount, snap->TotalValuationUsdt);
        }
        else if (snap->CliLoggedIn)
        {
            SStr_Copy(snap->StatusNote, isEn ? S("OKX OAUTH LOGGED IN // PARTIAL READ — CHECK NETWORK OR SESSION")
                                             : S("OKX OAuth 已登录 // 部分读取受限 — 请检查网络或会话"));
        }
        else
        {
            SStr_Copy(snap->StatusNote, isEn ? S("OKX SESSION EXPIRED OR NOT CONNECTED // USE IN-APP LOGIN OR READ-ONLY API KEY")
                                             : S("OKX 会话已过期或未连接 // 请使用应用内登录或只读 API Key"));
        }
    }
} // namespace Trade::Bridge::Detail
