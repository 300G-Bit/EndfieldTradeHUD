#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <cmath>
#include <stdlib.h>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        void UpsertRealBalance(OkxRealSnapshot* snap, const SChar* ccy, f64 total, f64 avail, f64 frozen, f64 usdVal)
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
                    return;
                }
            }
            if (snap->BalanceCount < MaxRealBalances)
            {
                RealAssetItem& item = snap->Balances[snap->BalanceCount++];
                item = {};
                SStr_Copy(item.Ccy, ccy);
                item.TotalBal = total;
                item.AvailBal = avail;
                item.FrozenBal = frozen;
                item.UsdValue = usdVal;
            }
        }
    } // namespace

    f64 ParseJsonNumberFlexible(const Json::Value* v, f64 fallback)
    {
        if (!v) return fallback;
        if (Json::IsNumber(v)) return Json::AsNumber(v, fallback);
        if (Json::IsString(v) && v->StringValue.Chars && v->StringValue.Length > 0)
        {
            char buf[64] = {};
            const u32 n = v->StringValue.Length < 60 ? v->StringValue.Length : 60;
            for (u32 i = 0; i < n; i++)
            {
                const SChar c = v->StringValue.Chars[i];
                buf[i] = (c < 128) ? (char)c : ' ';
            }
            buf[n] = '\0';
            char* endPtr = nullptr;
            const f64 parsed = strtod(buf, &endPtr);
            if (endPtr != buf && Json::IsFinite(&parsed)) return parsed;
        }
        return fallback;
    }

    bool TryParseJsonNumberFlexible(const Json::Value* v, f64* outValue)
    {
        if (!v || !outValue) return false;
        if (Json::IsNumber(v))
        {
            const f64 num = v->NumberValue;
            if (Json::IsFinite(&num))
            {
                *outValue = num;
                return true;
            }
            return false;
        }
        if (Json::IsString(v) && v->StringValue.Chars && v->StringValue.Length > 0)
        {
            char buf[64] = {};
            const u32 n = v->StringValue.Length < 60 ? v->StringValue.Length : 60;
            for (u32 i = 0; i < n; i++)
            {
                const SChar c = v->StringValue.Chars[i];
                buf[i] = (c < 128) ? (char)c : ' ';
            }
            buf[n] = '\0';
            char* endPtr = nullptr;
            const f64 parsed = strtod(buf, &endPtr);
            if (endPtr != buf && Json::IsFinite(&parsed))
            {
                *outValue = parsed;
                return true;
            }
        }
        return false;
    }

    u64 ParseJsonU64Flexible(const Json::Value* v, u64 fallback)
    {
        if (!v) return fallback;
        if (Json::IsNumber(v))
        {
            const f64 num = v->NumberValue;
            if (Json::IsFinite(&num) && num >= 0.0) return (u64)num;
            return fallback;
        }
        if (Json::IsString(v) && v->StringValue.Chars && v->StringValue.Length > 0)
        {
            char buf[32] = {};
            const u32 n = v->StringValue.Length < 28 ? v->StringValue.Length : 28;
            for (u32 i = 0; i < n; i++)
            {
                const SChar c = v->StringValue.Chars[i];
                buf[i] = (c < 128) ? (char)c : ' ';
            }
            buf[n] = '\0';
            char* endPtr = nullptr;
            const unsigned long long parsed = strtoull(buf, &endPtr, 10);
            if (endPtr != buf) return (u64)parsed;
        }
        return fallback;
    }

    u64 BarIntervalDurationMs(u32 barIndex)
    {
        switch (barIndex)
        {
        case 0:
            return 60000ull;
        case 1:
            return 300000ull;
        case 2:
            return 900000ull;
        case 3:
            return 3600000ull;
        case 4:
            return 14400000ull;
        case 5:
            return 86400000ull;
        default:
            return 900000ull;
        }
    }

    bool StartsWithAscii(const SChar* str, const char* prefix)
    {
        if (!str || !prefix) return false;
        for (u32 i = 0; prefix[i] != '\0'; i++)
        {
            if (str[i] == u'\0' || str[i] != (SChar)(unsigned char)prefix[i]) return false;
        }
        return true;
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
        const u32 len16 = SStr_FromUtf8((const char*)resp->Body, len8, u16, len8 + 2);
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

    void ParseAndStageWsMessage(SArena* scratchArena, const char* utf8, u32 utf8Len)
    {
        if (!utf8 || utf8Len == 0) return;
        if (utf8Len == 4 && memcmp(utf8, "pong", 4) == 0) return;
        if (utf8[0] != '{') return;

        SArenaTemp temp = SArena_BeginTemp(scratchArena);
        SChar* u16 = SArena_PushArrayRaw<SChar>(scratchArena, utf8Len + 2);
        const u32 len16 = SStr_FromUtf8(utf8, utf8Len, u16, utf8Len + 2);

        bool ok = false;
        const Json::Value root = Json::Parse(scratchArena, u16, len16, &ok);
        if (!ok || !Json::IsObject(&root))
        {
            SArena_EndTemp(temp);
            return;
        }

        if (Json::Get(&root, S("event")) != nullptr)
        {
            SArena_EndTemp(temp);
            return;
        }

        const Json::Value* arg = Json::Get(&root, S("arg"));
        const Json::Value* data = Json::Get(&root, S("data"));
        if (!Json::IsObject(arg) || !Json::IsArray(data) || data->ArrayValue.Count == 0)
        {
            SArena_EndTemp(temp);
            return;
        }

        const SChar* channel = Json::AsString(Json::Get(arg, S("channel")));
        const SChar* argInstId = Json::AsString(Json::Get(arg, S("instId")));
        if (!channel || !channel[0])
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
                ev.IsSwap = (SStr_CompareIgnoreCaseAscii(instType, S("SWAP")) == 0) ||
                            (SStr_Length(instId) > 5 && SStr_CompareIgnoreCaseAscii(instId + SStr_Length(instId) - 5, S("-SWAP")) == 0);
                SStr_Copy(ev.InstId, instId);
                ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                ev.Ticker.Last = ParseJsonNumberFlexible(Json::Get(item, S("last")), 0.0);
                ev.Ticker.Open24h = ParseJsonNumberFlexible(Json::Get(item, S("open24h")), 0.0);
                ev.Ticker.High24h = ParseJsonNumberFlexible(Json::Get(item, S("high24h")), 0.0);
                ev.Ticker.Low24h = ParseJsonNumberFlexible(Json::Get(item, S("low24h")), 0.0);
                ev.Ticker.Vol24hRaw = ParseJsonNumberFlexible(Json::Get(item, S("vol24h")), 0.0);
                ev.Ticker.VolCcy24hRaw = ParseJsonNumberFlexible(Json::Get(item, S("volCcy24h")), 0.0);
                EnqueueWsEvent(ev);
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

                if (const Json::Value* asks = Json::Get(bObj, S("asks")); Json::IsArray(asks))
                {
                    for (u32 i = 0; i < asks->ArrayValue.Count && ev.Book5.AskCount < 5; i++)
                    {
                        const Json::Value* row = &asks->ArrayValue.Items[i];
                        if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                        const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                        const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
                        if (px <= 0.0) continue;
                        const u32 slot = ev.Book5.AskCount++;
                        ev.Book5.AskPx[slot] = px;
                        ev.Book5.AskRawSz[slot] = sz;
                    }
                }
                if (const Json::Value* bids = Json::Get(bObj, S("bids")); Json::IsArray(bids))
                {
                    for (u32 i = 0; i < bids->ArrayValue.Count && ev.Book5.BidCount < 5; i++)
                    {
                        const Json::Value* row = &bids->ArrayValue.Items[i];
                        if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                        const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                        const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
                        if (px <= 0.0) continue;
                        const u32 slot = ev.Book5.BidCount++;
                        ev.Book5.BidPx[slot] = px;
                        ev.Book5.BidRawSz[slot] = sz;
                    }
                }
                if (ev.Book5.AskCount > 0 || ev.Book5.BidCount > 0) EnqueueWsEvent(ev);
            }
        }
        else if (SStr_Compare(channel, S("mark-price")) == 0)
        {
            const Json::Value* item = &data->ArrayValue.Items[0];
            if (Json::IsObject(item))
            {
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
                const f64 markPx = ParseJsonNumberFlexible(Json::Get(item, S("markPx")), 0.0);
                if (instId && instId[0] && markPx > 0.0)
                {
                    WsEvent ev = {};
                    ev.Kind = WsEventKind::MarkPrice;
                    SStr_Copy(ev.InstId, instId);
                    ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                    ev.Aux.Val1 = markPx;
                    EnqueueWsEvent(ev);
                }
            }
        }
        else if (SStr_Compare(channel, S("index-tickers")) == 0)
        {
            const Json::Value* item = &data->ArrayValue.Items[0];
            if (Json::IsObject(item))
            {
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
                const f64 idxPx = ParseJsonNumberFlexible(Json::Get(item, S("idxPx")), 0.0);
                if (instId && instId[0] && idxPx > 0.0)
                {
                    WsEvent ev = {};
                    ev.Kind = WsEventKind::IndexPrice;
                    SStr_Copy(ev.InstId, instId);
                    ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                    ev.Aux.Val1 = idxPx;
                    EnqueueWsEvent(ev);
                }
            }
        }
        else if (SStr_Compare(channel, S("funding-rate")) == 0)
        {
            const Json::Value* item = &data->ArrayValue.Items[0];
            if (Json::IsObject(item))
            {
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
                f64 curRate = 0.0;
                if (instId && instId[0] && TryParseJsonNumberFlexible(Json::Get(item, S("fundingRate")), &curRate))
                {
                    WsEvent ev = {};
                    ev.Kind = WsEventKind::FundingRate;
                    SStr_Copy(ev.InstId, instId);
                    ev.Aux.Val1 = curRate;
                    f64 nextRate = 0.0;
                    ev.HasAux2 = TryParseJsonNumberFlexible(Json::Get(item, S("nextFundingRate")), &nextRate);
                    ev.Aux.Val2 = nextRate;
                    const u64 fundingTimeMs = ParseJsonU64Flexible(Json::Get(item, S("fundingTime")), 0);
                    const u64 nextFundingTimeMs = ParseJsonU64Flexible(Json::Get(item, S("nextFundingTime")), 0);
                    ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                    if (fundingTimeMs > 0 && (ev.TsMs == 0 || fundingTimeMs > ev.TsMs))
                        ev.Aux.TimeMs = fundingTimeMs;
                    else if (nextFundingTimeMs > 0)
                        ev.Aux.TimeMs = nextFundingTimeMs;
                    else
                        ev.Aux.TimeMs = fundingTimeMs;
                    EnqueueWsEvent(ev);
                }
            }
        }
        else if (SStr_Compare(channel, S("open-interest")) == 0)
        {
            const Json::Value* item = &data->ArrayValue.Items[0];
            if (Json::IsObject(item))
            {
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")), argInstId);
                if (instId && instId[0])
                {
                    WsEvent ev = {};
                    ev.Kind = WsEventKind::OpenInterest;
                    SStr_Copy(ev.InstId, instId);
                    ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                    ev.Aux.Val1 = ParseJsonNumberFlexible(Json::Get(item, S("oiCcy")), 0.0);
                    ev.Aux.Val2 = ParseJsonNumberFlexible(Json::Get(item, S("oiUsd")), 0.0);
                    ev.Aux.Val3 = ParseJsonNumberFlexible(Json::Get(item, S("oi")), 0.0);
                    EnqueueWsEvent(ev);
                }
            }
        }
        else if (StartsWithAscii(channel, "candle") && SStr_Length(channel) > 6)
        {
            for (u32 i = 0; i < data->ArrayValue.Count; i++)
            {
                const Json::Value* row = &data->ArrayValue.Items[i];
                if (!Json::IsArray(row) || row->ArrayValue.Count < 6 || !argInstId || !argInstId[0]) continue;

                WsEvent ev = {};
                ev.Kind = WsEventKind::Candle;
                SStr_Copy(ev.InstId, argInstId);
                SStr_Copy(ev.BarName, channel + 6);
                ev.Candle.TimestampMs = ParseJsonU64Flexible(&row->ArrayValue.Items[0], 0);
                ev.Candle.Open = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
                ev.Candle.High = ParseJsonNumberFlexible(&row->ArrayValue.Items[2], 0.0);
                ev.Candle.Low = ParseJsonNumberFlexible(&row->ArrayValue.Items[3], 0.0);
                ev.Candle.Close = ParseJsonNumberFlexible(&row->ArrayValue.Items[4], 0.0);
                ev.Candle.Volume = ParseJsonNumberFlexible(&row->ArrayValue.Items[5], 0.0);
                // Candle row[0] is the bar open timestamp (up to 15m/1H/4H/1D in the past), NOT current market wall-clock time.
                ev.TsMs = 0;
                if (ev.Candle.TimestampMs > 0 && ev.Candle.Close > 0.0) EnqueueWsEvent(ev);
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

    void ParseOkxBalanceAllJson(const Json::Value* balAll, OkxRealSnapshot* snap)
    {
        if (!balAll || !snap || !Json::IsObject(balAll)) return;
        const Json::Value* root = UnwrapOkxData(balAll);
        if (!Json::IsObject(root)) root = balAll;

        if (const Json::Value* valObj = Json::Get(root, S("valuation")); Json::IsObject(valObj))
        {
            snap->TotalValuationUsdt = ParseJsonNumberFlexible(Json::Get(valObj, S("totalBal")), 0.0);
        }

        if (const Json::Value* trObj = Json::Get(root, S("trading")); trObj)
        {
            const Json::Value* trItem = Json::IsArray(trObj) && trObj->ArrayValue.Count > 0 ? &trObj->ArrayValue.Items[0] : trObj;
            if (Json::IsObject(trItem))
            {
                snap->TradingEquityUsdt = ParseJsonNumberFlexible(Json::Get(trItem, S("totalEq")), 0.0);
                if (const Json::Value* details = Json::Get(trItem, S("details")); Json::IsArray(details))
                {
                    for (u32 i = 0; i < details->ArrayValue.Count; i++)
                    {
                        const Json::Value* d = &details->ArrayValue.Items[i];
                        const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                        const f64 eq =
                            ParseJsonNumberFlexible(Json::Get(d, S("eq")), ParseJsonNumberFlexible(Json::Get(d, S("cashBal")), 0.0));
                        const f64 avail =
                            ParseJsonNumberFlexible(Json::Get(d, S("availBal")), ParseJsonNumberFlexible(Json::Get(d, S("availEq")), 0.0));
                        const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                        const f64 eqUsd = ParseJsonNumberFlexible(Json::Get(d, S("eqUsd")), 0.0);
                        UpsertRealBalance(snap, ccy, eq, avail, frozen, eqUsd);
                    }
                }
            }
        }

        if (const Json::Value* fdObj = Json::Get(root, S("funding")); fdObj)
        {
            const Json::Value* details = Json::IsArray(fdObj) ? fdObj : (Json::IsObject(fdObj) ? Json::Get(fdObj, S("details")) : nullptr);
            if (Json::IsArray(details))
            {
                for (u32 i = 0; i < details->ArrayValue.Count; i++)
                {
                    const Json::Value* d = &details->ArrayValue.Items[i];
                    const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                    const f64 bal = ParseJsonNumberFlexible(Json::Get(d, S("bal")), 0.0);
                    const f64 avail = ParseJsonNumberFlexible(Json::Get(d, S("availBal")), 0.0);
                    const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                    const bool isUsd = SStr_CompareIgnoreCaseAscii(ccy, S("USDT")) == 0 ||
                                       SStr_CompareIgnoreCaseAscii(ccy, S("USDC")) == 0 || SStr_CompareIgnoreCaseAscii(ccy, S("USDG")) == 0;
                    if (isUsd) snap->FundingTotalUsdt += bal;
                    UpsertRealBalance(snap, ccy, bal, avail, frozen, isUsd ? bal : 0.0);
                }
            }
        }

        if (snap->TotalValuationUsdt <= 0.0)
        {
            for (u32 i = 0; i < snap->BalanceCount; i++)
                snap->TotalValuationUsdt += snap->Balances[i].UsdValue;
        }
        snap->Synced = true;
    }

    void ParseOkxRestAssetValuationJson(const Json::Value* valJson, OkxRealSnapshot* snap)
    {
        if (!valJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(valJson);
        if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;
        const Json::Value* item = &arr->ArrayValue.Items[0];
        if (!Json::IsObject(item)) return;

        const f64 totalBal = ParseJsonNumberFlexible(Json::Get(item, S("totalBal")), 0.0);
        if (totalBal > 0.0) snap->TotalValuationUsdt = totalBal;
        if (const Json::Value* det = Json::Get(item, S("details")); Json::IsObject(det))
        {
            const f64 funding = ParseJsonNumberFlexible(Json::Get(det, S("funding")), 0.0);
            const f64 trading = ParseJsonNumberFlexible(Json::Get(det, S("trading")), 0.0);
            if (funding > 0.0) snap->FundingTotalUsdt = funding;
            if (trading > 0.0 && snap->TradingEquityUsdt <= 0.0) snap->TradingEquityUsdt = trading;
        }
        snap->Synced = true;
    }

    void ParseOkxRestTradingBalanceJson(const Json::Value* trJson, OkxRealSnapshot* snap)
    {
        if (!trJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(trJson);
        if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;
        const Json::Value* trItem = &arr->ArrayValue.Items[0];
        if (!Json::IsObject(trItem)) return;

        const f64 totalEq = ParseJsonNumberFlexible(Json::Get(trItem, S("totalEq")), 0.0);
        if (totalEq >= 0.0) snap->TradingEquityUsdt = totalEq;

        if (const Json::Value* details = Json::Get(trItem, S("details")); Json::IsArray(details))
        {
            for (u32 i = 0; i < details->ArrayValue.Count; i++)
            {
                const Json::Value* d = &details->ArrayValue.Items[i];
                const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                const f64 eq = ParseJsonNumberFlexible(Json::Get(d, S("eq")), ParseJsonNumberFlexible(Json::Get(d, S("cashBal")), 0.0));
                const f64 avail =
                    ParseJsonNumberFlexible(Json::Get(d, S("availBal")), ParseJsonNumberFlexible(Json::Get(d, S("availEq")), 0.0));
                const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                const f64 eqUsd = ParseJsonNumberFlexible(Json::Get(d, S("eqUsd")), 0.0);
                UpsertRealBalance(snap, ccy, eq, avail, frozen, eqUsd);
            }
        }
        if (snap->TotalValuationUsdt <= 0.0 && snap->TradingEquityUsdt > 0.0)
            snap->TotalValuationUsdt = snap->TradingEquityUsdt + snap->FundingTotalUsdt;
        snap->Synced = true;
    }

    void ParseOkxRestFundingBalancesJson(const Json::Value* fdJson, OkxRealSnapshot* snap)
    {
        if (!fdJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(fdJson);
        if (!Json::IsArray(arr)) return;

        f64 stableFunding = 0.0;
        for (u32 i = 0; i < arr->ArrayValue.Count; i++)
        {
            const Json::Value* d = &arr->ArrayValue.Items[i];
            if (!Json::IsObject(d)) continue;
            const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
            const f64 bal = ParseJsonNumberFlexible(Json::Get(d, S("bal")), 0.0);
            const f64 avail = ParseJsonNumberFlexible(Json::Get(d, S("availBal")), 0.0);
            const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
            const bool isUsd = SStr_CompareIgnoreCaseAscii(ccy, S("USDT")) == 0 || SStr_CompareIgnoreCaseAscii(ccy, S("USDC")) == 0 ||
                               SStr_CompareIgnoreCaseAscii(ccy, S("USDG")) == 0;
            if (isUsd) stableFunding += bal;
            UpsertRealBalance(snap, ccy, bal, avail, frozen, isUsd ? bal : 0.0);
        }
        if (snap->FundingTotalUsdt <= 0.0 && stableFunding > 0.0) snap->FundingTotalUsdt = stableFunding;
        if (snap->TotalValuationUsdt <= 0.0)
        {
            for (u32 i = 0; i < snap->BalanceCount; i++)
                snap->TotalValuationUsdt += snap->Balances[i].UsdValue;
        }
        snap->Synced = true;
    }

    void ParseOkxPositionsJson(const Json::Value* posJson, OkxRealSnapshot* snap)
    {
        if (!posJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(posJson);
        if (!Json::IsArray(arr)) return;

        for (u32 i = 0; i < arr->ArrayValue.Count && snap->PositionCount < MaxRealPositions; i++)
        {
            const Json::Value* p = &arr->ArrayValue.Items[i];
            const SChar* instId = Json::AsString(Json::Get(p, S("instId")));
            const f64 rawPos = ParseJsonNumberFlexible(Json::Get(p, S("pos")), 0.0);
            if (!instId || !instId[0] || fabs(rawPos) <= 1e-9) continue;

            const SChar* instTypeStr = Json::AsString(Json::Get(p, S("instType")));
            const SChar* posSideStr = Json::AsString(Json::Get(p, S("posSide")));
            const f64 ctVal = ParseJsonNumberFlexible(Json::Get(p, S("ctVal")), 1.0);

            RealPositionItem& rp = snap->Positions[snap->PositionCount++];
            rp = {};
            SStr_Copy(rp.InstId, instId);
            rp.Type = (SStr_CompareIgnoreCaseAscii(instTypeStr, S("SPOT")) == 0) ? InstType::Spot : InstType::Swap;
            if (SStr_CompareIgnoreCaseAscii(posSideStr, S("short")) == 0)
                rp.Side = PosSide::Short;
            else if (SStr_CompareIgnoreCaseAscii(posSideStr, S("long")) == 0)
                rp.Side = PosSide::Long;
            else
                rp.Side = rawPos >= 0.0 ? PosSide::Long : PosSide::Short;

            rp.Quantity = fabs(rawPos) * (ctVal > 0.0 ? ctVal : 1.0);
            rp.AvgEntry = ParseJsonNumberFlexible(Json::Get(p, S("avgPx")), 0.0);
            rp.MarkPrice = ParseJsonNumberFlexible(Json::Get(p, S("markPx")), rp.AvgEntry);
            rp.UnrealizedPnl = ParseJsonNumberFlexible(Json::Get(p, S("upl")), 0.0);
            rp.Leverage = ParseJsonNumberFlexible(Json::Get(p, S("lever")), 1.0);
            rp.MarginUsed = ParseJsonNumberFlexible(Json::Get(p, S("margin")), ParseJsonNumberFlexible(Json::Get(p, S("imr")), 0.0));
        }
    }

    void ParseOkxSwapFeesJson(const Json::Value* feeSwapJson, OkxRealSnapshot* snap)
    {
        if (!feeSwapJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(feeSwapJson);
        if (Json::IsArray(arr) && arr->ArrayValue.Count > 0)
        {
            const Json::Value* f = &arr->ArrayValue.Items[0];
            const f64 mk =
                fabs(ParseJsonNumberFlexible(Json::Get(f, S("makerU")), ParseJsonNumberFlexible(Json::Get(f, S("maker")), 0.0002)));
            const f64 tk =
                fabs(ParseJsonNumberFlexible(Json::Get(f, S("takerU")), ParseJsonNumberFlexible(Json::Get(f, S("taker")), 0.0005)));
            if (mk > 0.0 && mk < 0.05) snap->SwapMakerFee = mk;
            if (tk > 0.0 && tk < 0.05) snap->SwapTakerFee = tk;
        }
    }

    void ParseOkxSpotFeesJson(const Json::Value* feeSpotJson, OkxRealSnapshot* snap)
    {
        if (!feeSpotJson || !snap) return;
        const Json::Value* arr = UnwrapOkxData(feeSpotJson);
        if (Json::IsArray(arr) && arr->ArrayValue.Count > 0)
        {
            const Json::Value* f = &arr->ArrayValue.Items[0];
            const f64 mk = fabs(ParseJsonNumberFlexible(Json::Get(f, S("maker")), 0.0008));
            const f64 tk = fabs(ParseJsonNumberFlexible(Json::Get(f, S("taker")), 0.0010));
            if (mk > 0.0 && mk < 0.05) snap->SpotMakerFee = mk;
            if (tk > 0.0 && tk < 0.05) snap->SpotTakerFee = tk;
        }
    }

    void FinalizeOkxSnapshotStatus(OkxRealSnapshot* snap)
    {
        if (!snap) return;
        if (snap->Synced)
        {
            const SChar* via = snap->ApiConnected ? S("API KEY READ-ONLY") : S("CLI OAUTH READ-ONLY");
            SStr_Format(snap->StatusNote, S("OKX CONNECTED (%s) // ASSETS: %u | POS: %u | NET: %.2f USDT"), via, snap->BalanceCount,
                        snap->PositionCount, snap->TotalValuationUsdt);
        }
        else if (snap->CliLoggedIn)
        {
            SStr_Copy(snap->StatusNote, S("OKX OAUTH LOGGED IN // PARTIAL READ — CHECK NETWORK OR SESSION"));
        }
        else
        {
            SStr_Copy(snap->StatusNote, S("OKX SESSION EXPIRED OR NOT CONNECTED // USE IN-APP LOGIN OR READ-ONLY API KEY"));
        }
    }
} // namespace Trade::Bridge::Detail
