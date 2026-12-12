#include "loopui/loopui.h"
#include "okx_bridge.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#endif

#include <cmath>
#include <stdlib.h>
#include <string.h>
#include <type_traits>

namespace Trade::Bridge
{
    namespace
    {
        struct CliSyncJob
        {
            EngineState* Engine;
            bool CloneToMirror;
            u32 InFlight;
            u32 CancelRequested;
#if defined(_WIN32)
            SLock ProcLock;
            HANDLE ActiveJobObj;
#endif
            OkxRealSnapshot Result;
            Tasks::Handle TaskHandle;
        };

        struct MarketPollContext
        {
            EngineState* Engine;
            Http::RequestId TickerSwapReq;
            Http::RequestId TickerSpotReq;
            Http::RequestId BookReq;
            Http::RequestId CandleReq;
            Http::RequestId FundingReq;
            Http::RequestId OpenInterestReq;
            Http::RequestId CatalogSwapReq;
            Http::RequestId CatalogSpotReq;

            SChar BookReqInstId[32];
            SChar CandleReqInstId[32];
            u32 CandleReqBarIndex;
            SChar FundingReqInstId[32];
            SChar OiReqInstId[32];

            bool HasLiveCandles[MaxInstruments];
            bool HasLiveSwapAux[MaxInstruments];
            u64 LastFastPollUs;
            u64 LastCandlePollUs;
            u32 LastPolledInst;
            u32 LastPolledBar;
        };

        struct HistoryFetchContext
        {
            EngineState* Engine;
            Http::RequestId ReqId;
            u32 InstIndex;
            u32 BarIndex;
            SChar InstId[32];
            u64 AfterTsMs;
            bool TriedArchiveEndpoint;
        };

        enum class WsEventKind : u8
        {
            Ticker = 0,
            Book5 = 1,
            MarkPrice = 2,
            IndexPrice = 3,
            FundingRate = 4,
            OpenInterest = 5,
            Candle = 6,
        };

        struct WsEvent
        {
            WsEventKind Kind;
            bool IsSwap;
            bool HasAux2;
            SChar InstId[32];
            SChar BarName[8];
            u64 TsMs;

            union
            {
                struct
                {
                    f64 Last;
                    f64 Open24h;
                    f64 High24h;
                    f64 Low24h;
                    f64 Vol24hRaw;
                    f64 VolCcy24hRaw;
                } Ticker;

                struct
                {
                    f64 AskPx[5];
                    f64 AskRawSz[5];
                    u32 AskCount;
                    f64 BidPx[5];
                    f64 BidRawSz[5];
                    u32 BidCount;
                } Book5;

                struct
                {
                    f64 Val1;
                    f64 Val2;
                    f64 Val3;
                    u64 TimeMs;
                } Aux;

                CandleBar Candle;
            };
        };

        inline constexpr u32 MaxWsSubArgs = 64;
        inline constexpr u32 MaxStagedWsEvents = 512;

        struct WsSubArg
        {
            char Channel[24];
            char InstId[32];
        };

        struct WsSubSet
        {
            WsSubArg Args[MaxWsSubArgs];
            u32 Count;
        };

#if defined(_WIN32)
        struct WsEndpointState
        {
            const wchar_t* PathWide;
            bool IsBusiness;
            SLock HandleLock;
            SLock SendLock;
            HINTERNET SessionHandle;
            HINTERNET ConnHandle;
            HINTERNET ReqHandle;
            HINTERNET WsHandle;
            HANDLE ThreadHandle;
            SEvent StopEvent;
            u32 Connected;
            u32 AppliedGen;
            u64 LastActivityMs;
            WsSubSet ActiveSubs;
        };
#endif

        struct WsBridgeState
        {
            EngineState* Engine;
            EventQueue::Queue* UiQueue;
            u32 StopRequested;
            u32 WakePending;
            u32 StatusChanged;

            SLock QueueLock;
            u32 QueueHead;
            u32 QueueTail;
            WsEvent Queue[MaxStagedWsEvents];

            SLock SubLock;
            u32 DesiredGen;
            WsSubSet DesiredPub;
            WsSubSet DesiredBiz;
            WsSubSet CachedDesiredPub;
            WsSubSet CachedDesiredBiz;
            SEvent ControlWakeEvent;

#if defined(_WIN32)
            HANDLE ControlThreadHandle;
            WsEndpointState PublicEp;
            WsEndpointState BusinessEp;
#endif
        };

        static_assert(std::is_trivially_destructible_v<CliSyncJob>, "CliSyncJob must remain POD");
        static_assert(std::is_trivially_destructible_v<MarketPollContext>, "MarketPollContext must remain POD");
        static_assert(std::is_trivially_destructible_v<HistoryFetchContext>, "HistoryFetchContext must remain POD");
        static_assert(std::is_trivially_destructible_v<WsBridgeState>, "WsBridgeState must remain POD");

        CliSyncJob* g_cliJob = nullptr;
        MarketPollContext* g_mkt = nullptr;
        HistoryFetchContext* g_hist = nullptr;
        WsBridgeState* g_ws = nullptr;

        f64 MaxF64(f64 a, f64 b) { return a > b ? a : b; }
        f64 MinF64(f64 a, f64 b) { return a < b ? a : b; }

        f64 ParseJsonNumberFlexible(const Json::Value* v, f64 fallback = 0.0)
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

        u64 ParseJsonU64Flexible(const Json::Value* v, u64 fallback = 0)
        {
            if (!v) return fallback;
            if (Json::IsNumber(v))
            {
                const f64 num = v->NumberValue;
                if (Json::IsFinite(&num) && num >= 0.0)
                    return (u64)num;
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
            case 0: return 60000ull;
            case 1: return 300000ull;
            case 2: return 900000ull;
            case 3: return 3600000ull;
            case 4: return 14400000ull;
            case 5: return 86400000ull;
            default: return 900000ull;
            }
        }

        bool StartsWithAscii(const SChar* str, const char* prefix)
        {
            if (!str || !prefix) return false;
            for (u32 i = 0; prefix[i] != '\0'; i++)
            {
                if (str[i] == u'\0' || str[i] != (SChar)(unsigned char)prefix[i])
                    return false;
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
                if (const Json::Value* d = Json::Get(root, S("data")))
                    return d;
            }
            return root;
        }

        // Strict compile & runtime read-only guard: blocks any non-read OKX CLI subcommands.
        bool IsStrictlyReadOnlyOkxArgs(const SChar* args)
        {
            if (!args || !args[0]) return false;
            const bool allowedPrefix =
                (SStr_CompareIgnoreCaseAscii(args, S("auth status --json")) == 0) ||
                (SStr_CompareIgnoreCaseAscii(args, S("account balance-all --json")) == 0) ||
                (SStr_CompareIgnoreCaseAscii(args, S("account positions --json")) == 0) ||
                (SStr_CompareIgnoreCaseAscii(args, S("account fees --instType SPOT --json")) == 0) ||
                (SStr_CompareIgnoreCaseAscii(args, S("account fees --instType SWAP --json")) == 0);
            return allowedPrefix;
        }

        bool IsCliSyncCanceled(const CliSyncJob* job)
        {
            return Tasks::IsCanceled() || (job && SAtomicLoad(&job->CancelRequested) != 0);
        }

#if defined(_WIN32)
        void TerminateActiveCliJobTree(CliSyncJob* job)
        {
            if (!job) return;
            SLockAcquire(&job->ProcLock);
            if (job->ActiveJobObj)
                ::TerminateJobObject(job->ActiveJobObj, 1);
            SLockRelease(&job->ProcLock);
        }

        bool RunOkxReadOnlyJson(CliSyncJob* job, SArena* arena, const SChar* subArgs, Json::Value* outVal)
        {
            if (IsCliSyncCanceled(job)) return false;
            if (!IsStrictlyReadOnlyOkxArgs(subArgs)) return false;

            const SChar* okxCmdPath = FileSystem::Exists(S("D:/node.js/node_global/okx.cmd"))
                ? S("D:\\node.js\\node_global\\okx.cmd")
                : S("okx.cmd");

            SChar cmdLine[512];
            SStr_Format(cmdLine, S("cmd.exe /d /s /c \"\"%s\" %s\""), okxCmdPath, subArgs);

            SECURITY_ATTRIBUTES sa = {};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;

            HANDLE readPipe = nullptr;
            HANDLE writePipe = nullptr;
            if (!::CreatePipe(&readPipe, &writePipe, &sa, 0))
                return false;
            ::SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

            HANDLE hJob = ::CreateJobObjectW(nullptr, nullptr);
            if (hJob)
            {
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = {};
                jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                ::SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
            }

            STARTUPINFOW si = {};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            si.hStdOutput = writePipe;
            si.hStdError = writePipe;
            si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);

            PROCESS_INFORMATION pi = {};
            const BOOL launched = ::CreateProcessW(
                nullptr,
                (wchar_t*)cmdLine,
                nullptr,
                nullptr,
                TRUE,
                CREATE_NO_WINDOW | CREATE_SUSPENDED,
                nullptr,
                nullptr,
                &si,
                &pi);

            ::CloseHandle(writePipe);
            if (!launched)
            {
                if (hJob) ::CloseHandle(hJob);
                ::CloseHandle(readPipe);
                return false;
            }

            if (hJob)
                ::AssignProcessToJobObject(hJob, pi.hProcess);

            bool canceledBeforeStart = false;
            if (job)
            {
                SLockAcquire(&job->ProcLock);
                if (IsCliSyncCanceled(job))
                {
                    canceledBeforeStart = true;
                }
                else
                {
                    job->ActiveJobObj = hJob;
                }
                SLockRelease(&job->ProcLock);
            }

            if (canceledBeforeStart)
            {
                if (hJob) ::TerminateJobObject(hJob, 1);
                else ::TerminateProcess(pi.hProcess, 1);
                ::CloseHandle(pi.hThread);
                ::CloseHandle(pi.hProcess);
                if (hJob) ::CloseHandle(hJob);
                ::CloseHandle(readPipe);
                return false;
            }

            ::ResumeThread(pi.hThread);
            ::CloseHandle(pi.hThread);

            constexpr u32 maxBytes = 512 * 1024;
            char* rawBuf = SArena_PushArrayRaw<char>(arena, maxBytes);
            u32 totalRead = 0;

            for (;;)
            {
                if (IsCliSyncCanceled(job) || totalRead + 4096 >= maxBytes) break;
                DWORD chunk = 0;
                const BOOL ok = ::ReadFile(readPipe, rawBuf + totalRead, 4096, &chunk, nullptr);
                if (!ok || chunk == 0) break;
                totalRead += (u32)chunk;
            }

            const bool canceled = IsCliSyncCanceled(job);
            if (canceled)
            {
                if (hJob) ::TerminateJobObject(hJob, 1);
                else ::TerminateProcess(pi.hProcess, 1);
            }

            ::WaitForSingleObject(pi.hProcess, canceled ? 50u : 8000u);
            DWORD exitCode = 1;
            ::GetExitCodeProcess(pi.hProcess, &exitCode);

            if (job)
            {
                SLockAcquire(&job->ProcLock);
                if (job->ActiveJobObj == hJob)
                    job->ActiveJobObj = nullptr;
                SLockRelease(&job->ProcLock);
            }

            ::CloseHandle(pi.hProcess);
            if (hJob) ::CloseHandle(hJob);
            ::CloseHandle(readPipe);

            if (canceled || totalRead == 0) return false;

            // Find first '{' or '[' in stdout in case of CLI banner lines
            u32 start = 0;
            while (start < totalRead && rawBuf[start] != '{' && rawBuf[start] != '[')
                start++;
            if (start >= totalRead) return false;

            const u32 jsonBytes = totalRead - start;
            SChar* utf16 = SArena_PushArrayRaw<SChar>(arena, jsonBytes + 2);
            const u32 u16Len = SStr_FromUtf8(rawBuf + start, jsonBytes, utf16, jsonBytes + 2);

            bool parsedOk = false;
            *outVal = Json::Parse(arena, utf16, u16Len, &parsedOk);
            return parsedOk && (exitCode == 0 || Json::IsObject(outVal) || Json::IsArray(outVal));
        }
#else
        bool RunOkxReadOnlyJson(CliSyncJob*, SArena*, const SChar*, Json::Value*) { return false; }
#endif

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

        void CliSyncWorker(void* ctx)
        {
            CliSyncJob* job = (CliSyncJob*)ctx;
            SArenaTemp scratch = SArena_BeginScratch();
            SArena* a = scratch.Arena;

            OkxRealSnapshot* snap = SArena_Push<OkxRealSnapshot>(a);
            snap->SpotMakerFee = 0.0008;
            snap->SpotTakerFee = 0.0010;
            snap->SwapMakerFee = 0.0002;
            snap->SwapTakerFee = 0.0005;

            Json::Value authVal = {};
            if (RunOkxReadOnlyJson(job, a, S("auth status --json"), &authVal) && Json::IsObject(&authVal))
            {
                const SChar* status = Json::AsString(Json::Get(&authVal, S("status")));
                snap->CliLoggedIn = (SStr_CompareIgnoreCaseAscii(status, S("logged_in")) == 0);
            }
            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value balAll = {};
            if (RunOkxReadOnlyJson(job, a, S("account balance-all --json"), &balAll) && Json::IsObject(&balAll))
            {
                const Json::Value* root = UnwrapOkxData(&balAll);
                if (!Json::IsObject(root)) root = &balAll;

                if (const Json::Value* valObj = Json::Get(root, S("valuation")); Json::IsObject(valObj))
                {
                    snap->TotalValuationUsdt = ParseJsonNumberFlexible(Json::Get(valObj, S("totalBal")), 0.0);
                }

                if (const Json::Value* trObj = Json::Get(root, S("trading")); trObj)
                {
                    const Json::Value* trItem = Json::IsArray(trObj) && trObj->ArrayValue.Count > 0
                        ? &trObj->ArrayValue.Items[0]
                        : trObj;
                    if (Json::IsObject(trItem))
                    {
                        snap->TradingEquityUsdt = ParseJsonNumberFlexible(Json::Get(trItem, S("totalEq")), 0.0);
                        if (const Json::Value* details = Json::Get(trItem, S("details")); Json::IsArray(details))
                        {
                            for (u32 i = 0; i < details->ArrayValue.Count; i++)
                            {
                                const Json::Value* d = &details->ArrayValue.Items[i];
                                const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                                const f64 eq = ParseJsonNumberFlexible(Json::Get(d, S("eq")),
                                    ParseJsonNumberFlexible(Json::Get(d, S("cashBal")), 0.0));
                                const f64 avail = ParseJsonNumberFlexible(Json::Get(d, S("availBal")),
                                    ParseJsonNumberFlexible(Json::Get(d, S("availEq")), 0.0));
                                const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                                const f64 eqUsd = ParseJsonNumberFlexible(Json::Get(d, S("eqUsd")), 0.0);
                                UpsertRealBalance(snap, ccy, eq, avail, frozen, eqUsd);
                            }
                        }
                    }
                }

                if (const Json::Value* fdObj = Json::Get(root, S("funding")); fdObj)
                {
                    const Json::Value* details = Json::IsArray(fdObj)
                        ? fdObj
                        : (Json::IsObject(fdObj) ? Json::Get(fdObj, S("details")) : nullptr);
                    if (Json::IsArray(details))
                    {
                        for (u32 i = 0; i < details->ArrayValue.Count; i++)
                        {
                            const Json::Value* d = &details->ArrayValue.Items[i];
                            const SChar* ccy = Json::AsString(Json::Get(d, S("ccy")));
                            const f64 bal = ParseJsonNumberFlexible(Json::Get(d, S("bal")), 0.0);
                            const f64 avail = ParseJsonNumberFlexible(Json::Get(d, S("availBal")), 0.0);
                            const f64 frozen = ParseJsonNumberFlexible(Json::Get(d, S("frozenBal")), 0.0);
                            const bool isUsd = SStr_CompareIgnoreCaseAscii(ccy, S("USDT")) == 0
                                || SStr_CompareIgnoreCaseAscii(ccy, S("USDC")) == 0
                                || SStr_CompareIgnoreCaseAscii(ccy, S("USDG")) == 0;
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

            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value posJson = {};
            if (RunOkxReadOnlyJson(job, a, S("account positions --json"), &posJson))
            {
                const Json::Value* arr = UnwrapOkxData(&posJson);
                if (Json::IsArray(arr))
                {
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
                        rp.MarginUsed = ParseJsonNumberFlexible(Json::Get(p, S("margin")),
                            ParseJsonNumberFlexible(Json::Get(p, S("imr")), 0.0));
                    }
                }
            }

            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value feeSwapJson = {};
            if (RunOkxReadOnlyJson(job, a, S("account fees --instType SWAP --json"), &feeSwapJson))
            {
                const Json::Value* arr = UnwrapOkxData(&feeSwapJson);
                if (Json::IsArray(arr) && arr->ArrayValue.Count > 0)
                {
                    const Json::Value* f = &arr->ArrayValue.Items[0];
                    const f64 mk = fabs(ParseJsonNumberFlexible(Json::Get(f, S("makerU")),
                        ParseJsonNumberFlexible(Json::Get(f, S("maker")), 0.0002)));
                    const f64 tk = fabs(ParseJsonNumberFlexible(Json::Get(f, S("takerU")),
                        ParseJsonNumberFlexible(Json::Get(f, S("taker")), 0.0005)));
                    if (mk > 0.0 && mk < 0.05) snap->SwapMakerFee = mk;
                    if (tk > 0.0 && tk < 0.05) snap->SwapTakerFee = tk;
                }
            }

            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value feeSpotJson = {};
            if (RunOkxReadOnlyJson(job, a, S("account fees --instType SPOT --json"), &feeSpotJson))
            {
                const Json::Value* arr = UnwrapOkxData(&feeSpotJson);
                if (Json::IsArray(arr) && arr->ArrayValue.Count > 0)
                {
                    const Json::Value* f = &arr->ArrayValue.Items[0];
                    const f64 mk = fabs(ParseJsonNumberFlexible(Json::Get(f, S("maker")), 0.0008));
                    const f64 tk = fabs(ParseJsonNumberFlexible(Json::Get(f, S("taker")), 0.0010));
                    if (mk > 0.0 && mk < 0.05) snap->SpotMakerFee = mk;
                    if (tk > 0.0 && tk < 0.05) snap->SpotTakerFee = tk;
                }
            }

            if (snap->Synced)
            {
                SStr_Format(snap->StatusNote,
                    S("OKX LIVE READ-ONLY // ASSETS: %u | POS: %u | NET: %.2f USDT [mode: live]"),
                    snap->BalanceCount, snap->PositionCount, snap->TotalValuationUsdt);
            }
            else if (snap->CliLoggedIn)
            {
                SStr_Copy(snap->StatusNote, S("OKX OAUTH LOGGED IN // PARTIAL READ — CHECK NETWORK OR SESSION"));
            }
            else
            {
                SStr_Copy(snap->StatusNote, S("OKX CLI NOT LOGGED IN // RUN `okx auth login` IN TERMINAL (USING LOCAL SEED)"));
            }

            job->Result = *snap;
            SArena_EndScratch(scratch);
        }

        void CliSyncDone(void* ctx)
        {
            CliSyncJob* job = (CliSyncJob*)ctx;
            EngineState* eng = job->Engine;
            eng->RealOkx = job->Result;
            eng->RealOkx.LastSyncEpochSec = UI::GetFrameTimeUs() / 1000000ull;

            if (job->CloneToMirror && eng->RealOkx.Synced)
            {
                CloneRealAccountToMirror(eng, eng->RealOkx.LastSyncEpochSec);
            }
            else if (!eng->RealOkx.Synced)
            {
                eng->PendingToastKind = 3;
                SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("OKX CLI SYNC NOTICE") : S("OKX CLI 同步提示"));
                SStr_Copy(eng->LastToastMsg, eng->RealOkx.StatusNote);
            }
            job->TaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&job->InFlight, 0);
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        // =====================================================================
        // Shared Ticker / OrderBook / Candle Application Helpers (UI Thread)
        // =====================================================================
        void ApplyTickerToEngine(EngineState* eng, const SChar* instId, bool isSwapHint,
            f64 last, f64 open24, f64 high24, f64 low24, f64 vol24Raw, f64 volCcy24Raw, bool fromWs, bool* outTouchedSelectedCandles)
        {
            if (!instId || !instId[0]) return;

            const i32 idx = FindInstrumentIndex(eng, instId);
            if (idx >= 0)
            {
                InstrumentSpec& s = eng->Instruments[idx];
                const bool isSwap = (s.Type == InstType::Swap);
                if (last > 0.0)
                {
                    s.LastPrice = last;
                    if (!fromWs || s.Type == InstType::Spot || s.MarkPrice <= 0.0)
                        s.MarkPrice = last;

                    const u32 cc = eng->CandleCounts[idx];
                    if (cc > 0)
                    {
                        CandleBar& tip = eng->Candles[idx][cc - 1];
                        tip.Close = last;
                        if (last > tip.High) tip.High = last;
                        if (last < tip.Low) tip.Low = last;
                        if ((u32)idx == eng->SelectedInstrument && outTouchedSelectedCandles)
                            *outTouchedSelectedCandles = true;
                    }
                }
                if (open24 > 0.0)
                {
                    s.Open24h = open24;
                    if (s.LastPrice > 0.0)
                        s.Change24hPct = ((s.LastPrice - open24) / open24) * 100.0;
                }
                if (high24 > 0.0) s.High24h = high24;
                if (low24 > 0.0) s.Low24h = low24;

                // OKX v5 units:
                // SPOT: vol24h = base qty, volCcy24h = quote (USDT) turnover
                // SWAP: vol24h = contracts, volCcy24h = base qty (ctValCcy)
                const f64 px = s.LastPrice > 0.0 ? s.LastPrice : last;
                if (isSwap)
                {
                    const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
                    const f64 baseVol = volCcy24Raw > 0.0 ? volCcy24Raw : (vol24Raw * ctVal);
                    if (baseVol > 0.0)
                    {
                        s.VolBase24h = baseVol;
                        if (px > 0.0) s.VolUsd24h = baseVol * px;
                    }
                }
                else
                {
                    if (vol24Raw > 0.0) s.VolBase24h = vol24Raw;
                    if (volCcy24Raw > 0.0) s.VolUsd24h = volCcy24Raw;
                    else if (vol24Raw > 0.0 && px > 0.0) s.VolUsd24h = vol24Raw * px;

                    if (last > 0.0)
                        s.IndexPrice = last;
                }

                if ((u32)idx != eng->SelectedInstrument)
                    SynthesizeOrderBookFromPrice(eng, (u32)idx);
            }

            // Enrich SWAP IndexPrice fallback from <Base>-USDT SPOT ticker if IndexPrice not yet set
            if (!isSwapHint && last > 0.0)
            {
                for (u32 i = 0; i < eng->InstrumentCount; i++)
                {
                    InstrumentSpec& sw = eng->Instruments[i];
                    if (sw.Type != InstType::Swap) continue;
                    SChar spotId[32];
                    SStr_Format(spotId, S("%s-USDT"), sw.BaseCcy);
                    if (SStr_CompareIgnoreCaseAscii(spotId, instId) == 0 && (sw.IndexPrice <= 0.0 || !fromWs))
                        sw.IndexPrice = last;
                }
            }

            // Enrich public CatalogInstrument entry if present
            const i32 cIdx = FindCatalogIndex(eng, instId);
            if (cIdx >= 0)
            {
                CatalogInstrument& c = eng->Catalog[cIdx];
                if (last > 0.0) c.LastPrice = last;
                if (open24 > 0.0 && c.LastPrice > 0.0)
                    c.Change24hPct = ((c.LastPrice - open24) / open24) * 100.0;

                const f64 px = c.LastPrice > 0.0 ? c.LastPrice : last;
                if (c.Type == InstType::Swap)
                {
                    const f64 ctVal = c.ContractVal > 0.0 ? c.ContractVal : 1.0;
                    const f64 baseVol = volCcy24Raw > 0.0 ? volCcy24Raw : (vol24Raw * ctVal);
                    if (baseVol > 0.0 && px > 0.0)
                        c.VolUsd24h = baseVol * px;
                }
                else
                {
                    if (volCcy24Raw > 0.0) c.VolUsd24h = volCcy24Raw;
                    else if (vol24Raw > 0.0 && px > 0.0) c.VolUsd24h = vol24Raw * px;
                }
            }
        }

        void FinalizeOrderBookMetrics(EngineState* eng, u32 instIdx, u64 updatedMs, bool updateLastFromMid)
        {
            OrderBookSnapshot& book = eng->Books[instIdx];
            SStr_Copy(book.InstId, eng->Instruments[instIdx].InstId);
            if (updatedMs > 0) book.UpdatedMs = updatedMs;

            if (book.AskCount > 0 && book.BidCount > 0)
            {
                book.Spread = book.Asks[0].Price - book.Bids[0].Price;
                const f64 mid = (book.Asks[0].Price + book.Bids[0].Price) * 0.5;
                book.SpreadBps = mid > 0.0 ? (book.Spread / mid) * 10000.0 : 0.0;
                const f64 totA = book.Asks[book.AskCount - 1].CumSize;
                const f64 totB = book.Bids[book.BidCount - 1].CumSize;
                book.ImbalancePct = (totA + totB) > 1e-9 ? ((totB - totA) / (totA + totB)) * 100.0 : 0.0;
                if (updateLastFromMid || eng->Instruments[instIdx].LastPrice <= 0.0)
                {
                    eng->Instruments[instIdx].LastPrice = mid;
                    if (eng->Instruments[instIdx].MarkPrice <= 0.0)
                        eng->Instruments[instIdx].MarkPrice = mid;
                }
            }
        }

        // =====================================================================
        // Native WinHTTP WebSocket Real-Time Stream (/ws/v5/public + /ws/v5/business)
        // =====================================================================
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
                if (ch >= 32 && ch < 127 && ch != u'"' && ch != u'\\')
                    dst[pos++] = (char)ch;
            }
            dst[pos] = '\0';
        }

        bool SubArgEquals(const WsSubArg& a, const WsSubArg& b)
        {
            return strcmp(a.Channel, b.Channel) == 0 && strcmp(a.InstId, b.InstId) == 0;
        }

        bool SubSetContains(const WsSubSet& set, const WsSubArg& arg)
        {
            for (u32 i = 0; i < set.Count; i++)
            {
                if (SubArgEquals(set.Args[i], arg))
                    return true;
            }
            return false;
        }

        void SubSetAddUnique(WsSubSet* set, const char* channel, const SChar* instIdSChar)
        {
            if (!set || set->Count >= MaxWsSubArgs || !channel || !channel[0] || !instIdSChar || !instIdSChar[0])
                return;
            WsSubArg candidate = {};
            u32 cLen = 0;
            AppendAscii(candidate.Channel, sizeof(candidate.Channel), &cLen, channel);
            CopySCharToSafeAscii(instIdSChar, candidate.InstId, sizeof(candidate.InstId));
            if (!candidate.InstId[0] || SubSetContains(*set, candidate))
                return;
            set->Args[set->Count++] = candidate;
        }

        bool SubSetEquals(const WsSubSet& a, const WsSubSet& b)
        {
            if (a.Count != b.Count) return false;
            for (u32 i = 0; i < a.Count; i++)
            {
                if (!SubArgEquals(a.Args[i], b.Args[i]))
                    return false;
            }
            return true;
        }

        void BuildDesiredSubscriptions(const EngineState* eng, WsSubSet* outPub, WsSubSet* outBiz)
        {
            *outPub = {};
            *outBiz = {};
            if (!eng || eng->InstrumentCount == 0) return;

            const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;

            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                if (eng->Instruments[i].InWatchlist || i == selIdx)
                    SubSetAddUnique(outPub, "tickers", eng->Instruments[i].InstId);
            }

            const InstrumentSpec& sel = eng->Instruments[selIdx];
            SubSetAddUnique(outPub, "books5", sel.InstId);
            SubSetAddUnique(outPub, "mark-price", sel.InstId);

            SChar indexId[32];
            if (sel.BaseCcy[0])
                SStr_Format(indexId, S("%s-USDT"), sel.BaseCcy);
            else
            {
                SChar extracted[12];
                ExtractBaseBeforeDash(sel.InstId, extracted, 12);
                SStr_Format(indexId, S("%s-USDT"), extracted);
            }
            SubSetAddUnique(outPub, "index-tickers", indexId);

            if (sel.Type == InstType::Swap)
            {
                SubSetAddUnique(outPub, "funding-rate", sel.InstId);
                SubSetAddUnique(outPub, "open-interest", sel.InstId);
            }

            char candleChan[24] = {};
            u32 chanLen = 0;
            AppendAscii(candleChan, sizeof(candleChan), &chanLen, "candle");
            char barAscii[12] = {};
            CopySCharToSafeAscii(BarIntervalName(eng->SelectedBarIndex), barAscii, sizeof(barAscii));
            AppendAscii(candleChan, sizeof(candleChan), &chanLen, barAscii);
            SubSetAddUnique(outBiz, candleChan, sel.InstId);
        }

        void OnWsUiWake(void*)
        {
            if (g_ws)
                SAtomicStore(&g_ws->WakePending, 0);
        }

        void NotifyWsUiThread()
        {
            if (!g_ws || SAtomicLoad(&g_ws->StopRequested) != 0) return;
            EventQueue::Queue* q = g_ws->UiQueue;
            if (q && SAtomicCompareExchange(&g_ws->WakePending, 0, 1))
                EventQueue::Call(q, OnWsUiWake, nullptr);
        }

        void EnqueueWsEvent(const WsEvent& ev)
        {
            if (!g_ws || SAtomicLoad(&g_ws->StopRequested) != 0) return;
            SLockAcquire(&g_ws->QueueLock);
            const u32 nextTail = (g_ws->QueueTail + 1) % MaxStagedWsEvents;
            if (nextTail == g_ws->QueueHead)
                g_ws->QueueHead = (g_ws->QueueHead + 1) % MaxStagedWsEvents;
            g_ws->Queue[g_ws->QueueTail] = ev;
            g_ws->QueueTail = nextTail;
            SLockRelease(&g_ws->QueueLock);
            NotifyWsUiThread();
        }

        void ParseAndStageWsMessage(SArena* scratchArena, const char* utf8, u32 utf8Len)
        {
            if (!utf8 || utf8Len == 0) return;
            if (utf8Len == 4 && memcmp(utf8, "pong", 4) == 0)
                return;
            if (utf8[0] != '{')
                return;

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
                    ev.IsSwap = (SStr_CompareIgnoreCaseAscii(instType, S("SWAP")) == 0)
                        || (SStr_Length(instId) > 5 && SStr_CompareIgnoreCaseAscii(instId + SStr_Length(instId) - 5, S("-SWAP")) == 0);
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
                    if (ev.Book5.AskCount > 0 || ev.Book5.BidCount > 0)
                        EnqueueWsEvent(ev);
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
                        ev.Aux.TimeMs = ParseJsonU64Flexible(Json::Get(item, S("fundingTime")), 0);
                        ev.TsMs = ParseJsonU64Flexible(Json::Get(item, S("ts")), ev.Aux.TimeMs);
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
                    if (!Json::IsArray(row) || row->ArrayValue.Count < 6 || !argInstId || !argInstId[0])
                        continue;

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
                    ev.TsMs = ev.Candle.TimestampMs;
                    if (ev.Candle.TimestampMs > 0 && ev.Candle.Close > 0.0)
                        EnqueueWsEvent(ev);
                }
            }

            SArena_EndTemp(temp);
        }

#if defined(_WIN32)
        void CloseEndpointHandles(WsEndpointState* ep)
        {
            HINTERNET ws = nullptr;
            HINTERNET req = nullptr;
            HINTERNET conn = nullptr;
            HINTERNET sess = nullptr;

            SLockAcquire(&ep->HandleLock);
            ws = ep->WsHandle;
            ep->WsHandle = nullptr;
            req = ep->ReqHandle;
            ep->ReqHandle = nullptr;
            conn = ep->ConnHandle;
            ep->ConnHandle = nullptr;
            sess = ep->SessionHandle;
            ep->SessionHandle = nullptr;
            SLockRelease(&ep->HandleLock);

            if (ws) ::WinHttpCloseHandle(ws);
            if (req) ::WinHttpCloseHandle(req);
            if (conn) ::WinHttpCloseHandle(conn);
            if (sess) ::WinHttpCloseHandle(sess);
        }

        bool SendWsUtf8Locked(WsEndpointState* ep, const char* data, u32 len)
        {
            HINTERNET ws = nullptr;
            SLockAcquire(&ep->HandleLock);
            if (SAtomicLoad(&g_ws->StopRequested) == 0)
                ws = ep->WsHandle;
            SLockRelease(&ep->HandleLock);

            if (!ws) return false;
            const DWORD err = ::WinHttpWebSocketSend(
                ws,
                WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                (PVOID)data,
                (DWORD)len);
            if (err != NO_ERROR) return false;
            ep->LastActivityMs = ::GetTickCount64();
            return true;
        }

        bool SendSubBatchLocked(WsEndpointState* ep, const char* opName, const WsSubArg* args, u32 count)
        {
            if (count == 0) return true;
            constexpr u32 batchSize = 20;
            char payload[2560];
            for (u32 offset = 0; offset < count; offset += batchSize)
            {
                const u32 end = (offset + batchSize < count) ? (offset + batchSize) : count;
                u32 len = 0;
                payload[0] = '\0';
                AppendAscii(payload, sizeof(payload), &len, "{\"op\":\"");
                AppendAscii(payload, sizeof(payload), &len, opName);
                AppendAscii(payload, sizeof(payload), &len, "\",\"args\":[");
                for (u32 i = offset; i < end; i++)
                {
                    if (i > offset) AppendAscii(payload, sizeof(payload), &len, ",");
                    AppendAscii(payload, sizeof(payload), &len, "{\"channel\":\"");
                    AppendAscii(payload, sizeof(payload), &len, args[i].Channel);
                    AppendAscii(payload, sizeof(payload), &len, "\",\"instId\":\"");
                    AppendAscii(payload, sizeof(payload), &len, args[i].InstId);
                    AppendAscii(payload, sizeof(payload), &len, "\"}");
                }
                AppendAscii(payload, sizeof(payload), &len, "]}");
                if (!SendWsUtf8Locked(ep, payload, len))
                    return false;
            }
            return true;
        }

        bool SyncEndpointSubscriptions(WsEndpointState* ep)
        {
            WsSubSet desired = {};
            u32 targetGen = 0;
            SLockAcquire(&g_ws->SubLock);
            desired = ep->IsBusiness ? g_ws->DesiredBiz : g_ws->DesiredPub;
            targetGen = g_ws->DesiredGen;
            SLockRelease(&g_ws->SubLock);

            SLockAcquire(&ep->SendLock);
            WsSubSet toUnsub = {};
            for (u32 i = 0; i < ep->ActiveSubs.Count; i++)
            {
                if (!SubSetContains(desired, ep->ActiveSubs.Args[i]))
                    toUnsub.Args[toUnsub.Count++] = ep->ActiveSubs.Args[i];
            }

            WsSubSet toSub = {};
            for (u32 i = 0; i < desired.Count; i++)
            {
                if (!SubSetContains(ep->ActiveSubs, desired.Args[i]))
                    toSub.Args[toSub.Count++] = desired.Args[i];
            }

            bool ok = true;
            if (toUnsub.Count > 0)
                ok = SendSubBatchLocked(ep, "unsubscribe", toUnsub.Args, toUnsub.Count);
            if (ok && toSub.Count > 0)
                ok = SendSubBatchLocked(ep, "subscribe", toSub.Args, toSub.Count);

            if (ok)
            {
                ep->ActiveSubs = desired;
                ep->AppliedGen = targetGen;
            }
            SLockRelease(&ep->SendLock);
            return ok;
        }

        void MaybeSendPingAndResubscribe(WsEndpointState* ep)
        {
            if (SAtomicLoad(&ep->Connected) == 0 || SAtomicLoad(&g_ws->StopRequested) != 0)
                return;

            u32 desiredGen = 0;
            SLockAcquire(&g_ws->SubLock);
            desiredGen = g_ws->DesiredGen;
            SLockRelease(&g_ws->SubLock);

            if (ep->AppliedGen != desiredGen)
            {
                if (!SyncEndpointSubscriptions(ep))
                    return;
            }

            const u64 nowMs = ::GetTickCount64();
            SLockAcquire(&ep->SendLock);
            if (nowMs > ep->LastActivityMs && (nowMs - ep->LastActivityMs) >= 19000ull)
            {
                SendWsUtf8Locked(ep, "ping", 4);
            }
            SLockRelease(&ep->SendLock);
        }

        DWORD WINAPI WsControlThreadProc(LPVOID)
        {
            while (SAtomicLoad(&g_ws->StopRequested) == 0)
            {
                SEventWaitFor(&g_ws->ControlWakeEvent, 1000);
                if (SAtomicLoad(&g_ws->StopRequested) != 0)
                    break;
                MaybeSendPingAndResubscribe(&g_ws->PublicEp);
                MaybeSendPingAndResubscribe(&g_ws->BusinessEp);
            }
            return 0;
        }

        DWORD WINAPI WsEndpointThreadProc(LPVOID param)
        {
            WsEndpointState* ep = (WsEndpointState*)param;
            SArena* wsArena = SArena_Create({ .Name = ep->IsBusiness ? "okx_ws_biz" : "okx_ws_pub", .Reserve = 8 * 1024 * 1024 });

            constexpr u32 maxMsgBytes = 256 * 1024;
            constexpr u32 chunkBytes = 16 * 1024;
            char* msgBuf = SArena_PushArrayRaw<char>(wsArena, maxMsgBytes);
            char* chunkBuf = SArena_PushArrayRaw<char>(wsArena, chunkBytes);

            u32 backoffMs = 1500;

            while (SAtomicLoad(&g_ws->StopRequested) == 0)
            {
                ep->ActiveSubs = {};
                ep->AppliedGen = 0;

                HINTERNET hSession = ::WinHttpOpen(
                    L"EndfieldTradeHUD/3.0",
                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                    WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS,
                    0);

                if (hSession)
                {
                    ::WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 35000);
                    BOOL fastIpv6 = TRUE;
                    ::WinHttpSetOption(hSession, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fastIpv6, sizeof(fastIpv6));

                    SLockAcquire(&ep->HandleLock);
                    if (SAtomicLoad(&g_ws->StopRequested) != 0)
                    {
                        SLockRelease(&ep->HandleLock);
                        ::WinHttpCloseHandle(hSession);
                        break;
                    }
                    ep->SessionHandle = hSession;
                    SLockRelease(&ep->HandleLock);

                    HINTERNET hConn = ::WinHttpConnect(hSession, L"ws.okx.com", 8443, 0);
                    if (hConn)
                    {
                        SLockAcquire(&ep->HandleLock);
                        if (SAtomicLoad(&g_ws->StopRequested) != 0)
                        {
                            SLockRelease(&ep->HandleLock);
                            ::WinHttpCloseHandle(hConn);
                            CloseEndpointHandles(ep);
                            break;
                        }
                        ep->ConnHandle = hConn;
                        SLockRelease(&ep->HandleLock);

                        HINTERNET hReq = ::WinHttpOpenRequest(
                            hConn,
                            L"GET",
                            ep->PathWide,
                            nullptr,
                            WINHTTP_NO_REFERER,
                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                            WINHTTP_FLAG_SECURE);

                        if (hReq)
                        {
                            DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM;
                            ::WinHttpSetOption(hReq, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon));

                            SLockAcquire(&ep->HandleLock);
                            if (SAtomicLoad(&g_ws->StopRequested) != 0)
                            {
                                SLockRelease(&ep->HandleLock);
                                ::WinHttpCloseHandle(hReq);
                                CloseEndpointHandles(ep);
                                break;
                            }
                            ep->ReqHandle = hReq;
                            SLockRelease(&ep->HandleLock);

                            BOOL upgraded = ::WinHttpSetOption(hReq, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0);
                            if (upgraded)
                                upgraded = ::WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
                            if (upgraded)
                                upgraded = ::WinHttpReceiveResponse(hReq, nullptr);

                            if (upgraded && SAtomicLoad(&g_ws->StopRequested) == 0)
                            {
                                HINTERNET hWs = ::WinHttpWebSocketCompleteUpgrade(hReq, 0);
                                if (hWs)
                                {
                                    HINTERNET oldReq = nullptr;
                                    SLockAcquire(&ep->HandleLock);
                                    if (SAtomicLoad(&g_ws->StopRequested) != 0)
                                    {
                                        SLockRelease(&ep->HandleLock);
                                        ::WinHttpCloseHandle(hWs);
                                        CloseEndpointHandles(ep);
                                        break;
                                    }
                                    oldReq = ep->ReqHandle;
                                    ep->ReqHandle = nullptr;
                                    ep->WsHandle = hWs;
                                    SLockRelease(&ep->HandleLock);

                                    if (oldReq) ::WinHttpCloseHandle(oldReq);

                                    ep->LastActivityMs = ::GetTickCount64();
                                    if (SyncEndpointSubscriptions(ep))
                                    {
                                        backoffMs = 1500;
                                        SAtomicStore(&ep->Connected, 1);
                                        SAtomicStore(&g_ws->StatusChanged, 1);
                                        NotifyWsUiThread();

                                        u32 assembledLen = 0;
                                        bool overflowDrop = false;

                                        while (SAtomicLoad(&g_ws->StopRequested) == 0)
                                        {
                                            DWORD bytesRead = 0;
                                            WINHTTP_WEB_SOCKET_BUFFER_TYPE bufType = WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
                                            const DWORD err = ::WinHttpWebSocketReceive(hWs, chunkBuf, chunkBytes, &bytesRead, &bufType);
                                            if (err != NO_ERROR)
                                                break;

                                            ep->LastActivityMs = ::GetTickCount64();
                                            if (bufType == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE)
                                                break;

                                            if (bufType == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE
                                                || bufType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                                            {
                                                if (!overflowDrop && assembledLen + bytesRead < maxMsgBytes)
                                                {
                                                    if (bytesRead > 0)
                                                        memcpy(msgBuf + assembledLen, chunkBuf, bytesRead);
                                                    assembledLen += bytesRead;
                                                }
                                                else
                                                {
                                                    overflowDrop = true;
                                                }

                                                if (bufType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                                                {
                                                    if (!overflowDrop && assembledLen > 0)
                                                    {
                                                        msgBuf[assembledLen] = '\0';
                                                        ParseAndStageWsMessage(wsArena, msgBuf, assembledLen);
                                                    }
                                                    assembledLen = 0;
                                                    overflowDrop = false;
                                                }
                                            }
                                            else
                                            {
                                                assembledLen = 0;
                                                overflowDrop = false;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                const bool wasConnected = SAtomicExchange(&ep->Connected, 0) != 0;
                if (SAtomicLoad(&g_ws->StopRequested) == 0)
                {
                    SLockAcquire(&ep->SendLock);
                    CloseEndpointHandles(ep);
                    SLockRelease(&ep->SendLock);
                    if (wasConnected)
                    {
                        SAtomicStore(&g_ws->StatusChanged, 1);
                        NotifyWsUiThread();
                    }
                    SEventWaitFor(&ep->StopEvent, backoffMs);
                    backoffMs = backoffMs < 5000 ? (backoffMs + 1200 > 5000 ? 5000 : backoffMs + 1200) : 5000;
                }
                else
                {
                    CloseEndpointHandles(ep);
                    break;
                }
            }

            SArena_Release(wsArena);
            return 0;
        }
#endif

        u32 DrainStagedWsEvents(EngineState* eng, u64 frameTimeUs)
        {
            if (!g_ws) return 0;

            u32 drained = 0;
            u64 latestTsMs = 0;
            bool touchedTech[MaxInstruments] = {};

            for (;;)
            {
                WsEvent batch[32];
                u32 batchCount = 0;

                SLockAcquire(&g_ws->QueueLock);
                while (batchCount < 32 && g_ws->QueueHead != g_ws->QueueTail)
                {
                    batch[batchCount++] = g_ws->Queue[g_ws->QueueHead];
                    g_ws->QueueHead = (g_ws->QueueHead + 1) % MaxStagedWsEvents;
                }
                SLockRelease(&g_ws->QueueLock);

                if (batchCount == 0)
                    break;

                for (u32 b = 0; b < batchCount; b++)
                {
                    const WsEvent& ev = batch[b];
                    drained++;
                    if (ev.TsMs > latestTsMs) latestTsMs = ev.TsMs;

                    switch (ev.Kind)
                    {
                    case WsEventKind::Ticker:
                    {
                        bool touchedSel = false;
                        ApplyTickerToEngine(
                            eng,
                            ev.InstId,
                            ev.IsSwap,
                            ev.Ticker.Last,
                            ev.Ticker.Open24h,
                            ev.Ticker.High24h,
                            ev.Ticker.Low24h,
                            ev.Ticker.Vol24hRaw,
                            ev.Ticker.VolCcy24hRaw,
                            true,
                            &touchedSel);
                        if (touchedSel && eng->SelectedInstrument < MaxInstruments)
                            touchedTech[eng->SelectedInstrument] = true;
                        break;
                    }
                    case WsEventKind::Book5:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            OrderBookSnapshot& book = eng->Books[idx];
                            const f64 ctFactor = eng->Instruments[idx].Type == InstType::Swap
                                ? (eng->Instruments[idx].ContractVal > 0.0 ? eng->Instruments[idx].ContractVal : 1.0)
                                : 1.0;

                            book.AskCount = 0;
                            f64 cumAsk = 0.0;
                            for (u32 i = 0; i < ev.Book5.AskCount && book.AskCount < MaxBookLevels; i++)
                            {
                                const f64 sz = ev.Book5.AskRawSz[i] * ctFactor;
                                cumAsk += sz;
                                book.Asks[book.AskCount++] = { ev.Book5.AskPx[i], sz, cumAsk };
                            }

                            book.BidCount = 0;
                            f64 cumBid = 0.0;
                            for (u32 i = 0; i < ev.Book5.BidCount && book.BidCount < MaxBookLevels; i++)
                            {
                                const f64 sz = ev.Book5.BidRawSz[i] * ctFactor;
                                cumBid += sz;
                                book.Bids[book.BidCount++] = { ev.Book5.BidPx[i], sz, cumBid };
                            }

                            FinalizeOrderBookMetrics(eng, (u32)idx, ev.TsMs, false);
                        }
                        break;
                    }
                    case WsEventKind::MarkPrice:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0 && ev.Aux.Val1 > 0.0)
                            eng->Instruments[idx].MarkPrice = ev.Aux.Val1;
                        break;
                    }
                    case WsEventKind::IndexPrice:
                    {
                        if (ev.Aux.Val1 > 0.0)
                        {
                            for (u32 i = 0; i < eng->InstrumentCount; i++)
                            {
                                SChar indexPair[32];
                                SStr_Format(indexPair, S("%s-USDT"), eng->Instruments[i].BaseCcy);
                                if (SStr_CompareIgnoreCaseAscii(indexPair, ev.InstId) == 0)
                                    eng->Instruments[i].IndexPrice = ev.Aux.Val1;
                            }
                        }
                        break;
                    }
                    case WsEventKind::FundingRate:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            InstrumentSpec& s = eng->Instruments[idx];
                            s.FundingRate = ev.Aux.Val1;
                            s.NextFundingRate = ev.HasAux2 ? ev.Aux.Val2 : ev.Aux.Val1;
                            if (ev.Aux.TimeMs > 0)
                                s.NextFundingTimeMs = ev.Aux.TimeMs;
                            if (g_mkt) g_mkt->HasLiveSwapAux[idx] = true;
                        }
                        break;
                    }
                    case WsEventKind::OpenInterest:
                    {
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx >= 0)
                        {
                            InstrumentSpec& s = eng->Instruments[idx];
                            const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
                            const f64 oiBase = ev.Aux.Val1 > 0.0 ? ev.Aux.Val1 : (ev.Aux.Val3 * ctVal);
                            if (oiBase > 0.0)
                            {
                                s.OpenInterestBase = oiBase;
                                s.OpenInterestUsd = ev.Aux.Val2 > 0.0 ? ev.Aux.Val2 : (oiBase * s.LastPrice);
                                if (g_mkt) g_mkt->HasLiveSwapAux[idx] = true;
                            }
                        }
                        break;
                    }
                    case WsEventKind::Candle:
                    {
                        if (SStr_Compare(ev.BarName, BarIntervalName(eng->SelectedBarIndex)) != 0)
                            break;
                        const i32 idx = FindInstrumentIndex(eng, ev.InstId);
                        if (idx < 0)
                            break;

                        const u32 instIdx = (u32)idx;
                        InstrumentSpec& s = eng->Instruments[instIdx];
                        if (ev.Candle.Close > 0.0)
                        {
                            s.LastPrice = ev.Candle.Close;
                            if (s.Type == InstType::Spot || s.MarkPrice <= 0.0)
                                s.MarkPrice = ev.Candle.Close;
                        }

                        u32 cc = eng->CandleCounts[instIdx];
                        if (g_mkt && g_mkt->HasLiveCandles[instIdx] && cc > 0)
                        {
                            CandleBar& tip = eng->Candles[instIdx][cc - 1];
                            if (ev.Candle.TimestampMs == tip.TimestampMs)
                            {
                                tip = ev.Candle;
                                touchedTech[instIdx] = true;
                            }
                            else if (ev.Candle.TimestampMs > tip.TimestampMs)
                            {
                                if (cc < MaxCandles)
                                {
                                    eng->Candles[instIdx][cc] = ev.Candle;
                                    eng->CandleCounts[instIdx] = cc + 1;
                                }
                                else
                                {
                                    memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][1], (MaxCandles - 1) * sizeof(CandleBar));
                                    eng->Candles[instIdx][MaxCandles - 1] = ev.Candle;
                                }
                                touchedTech[instIdx] = true;
                            }
                            else if (cc >= 2 && ev.Candle.TimestampMs == eng->Candles[instIdx][cc - 2].TimestampMs)
                            {
                                eng->Candles[instIdx][cc - 2] = ev.Candle;
                                touchedTech[instIdx] = true;
                            }
                        }
                        else if (cc > 0)
                        {
                            // Smoothly track price on synthetic seed tip while initial 300-bar REST snapshot is in flight
                            CandleBar& tip = eng->Candles[instIdx][cc - 1];
                            tip.Close = ev.Candle.Close;
                            if (ev.Candle.Close > tip.High) tip.High = ev.Candle.Close;
                            if (ev.Candle.Close < tip.Low) tip.Low = ev.Candle.Close;
                            touchedTech[instIdx] = true;
                        }
                        break;
                    }
                    }
                }
            }

            if (drained > 0)
            {
                eng->WsTickCount += drained;
                eng->LastMarketUpdateMs = latestTsMs > 0 ? latestTsMs : (frameTimeUs / 1000ull);
                for (u32 i = 0; i < eng->InstrumentCount; i++)
                {
                    if (touchedTech[i])
                        RecomputeTechnicals(eng, i);
                }
                StepMarketAndMatching(eng, frameTimeUs / 1000000ull);
            }
            else
            {
                SAtomicExchange(&g_ws->StatusChanged, 0);
            }

            return drained;
        }

        // =====================================================================
        // Public OKX REST Endpoints (Catalog, 300-Bar Snapshot, 2048-Bar Pagination, Fallback Polls)
        // =====================================================================
        void ParseUtf8HttpBody(Http::Response* resp, Json::Value* outRoot, bool* outOk)
        {
            *outOk = false;
            if (!resp || !resp->Succeeded() || !resp->Body || resp->BodyLengthBytes == 0 || resp->BodyLengthBytes > (4ull << 20))
                return;
            const u32 len8 = (u32)resp->BodyLengthBytes;
            SChar* u16 = SArena_PushArrayRaw<SChar>(resp->Arena, len8 + 2);
            const u32 len16 = SStr_FromUtf8((const char*)resp->Body, len8, u16, len8 + 2);
            *outRoot = Json::Parse(resp->Arena, u16, len16, outOk);
        }

        void StartTickerPoll(bool isSwap);

        void HandleTickersHttpResponse(Http::Response* resp, bool isSwap)
        {
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (isSwap) ctx->TickerSwapReq = Http::InvalidRequestId;
            else ctx->TickerSpotReq = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr)) return;

            EngineState* eng = ctx->Engine;
            bool touchedSelCandles = false;
            u64 latestTs = 0;

            for (u32 i = 0; i < arr->ArrayValue.Count; i++)
            {
                const Json::Value* item = &arr->ArrayValue.Items[i];
                if (!Json::IsObject(item)) continue;
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")));
                if (!instId || !instId[0]) continue;

                const f64 last = ParseJsonNumberFlexible(Json::Get(item, S("last")), 0.0);
                const f64 open24 = ParseJsonNumberFlexible(Json::Get(item, S("open24h")), 0.0);
                const f64 high24 = ParseJsonNumberFlexible(Json::Get(item, S("high24h")), 0.0);
                const f64 low24 = ParseJsonNumberFlexible(Json::Get(item, S("low24h")), 0.0);
                const f64 vol24 = ParseJsonNumberFlexible(Json::Get(item, S("vol24h")), 0.0);
                const f64 volCcy24 = ParseJsonNumberFlexible(Json::Get(item, S("volCcy24h")), 0.0);
                const u64 ts = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                if (ts > latestTs) latestTs = ts;

                ApplyTickerToEngine(eng, instId, isSwap, last, open24, high24, low24, vol24, volCcy24, false, &touchedSelCandles);
            }

            if (latestTs > 0) eng->LastMarketUpdateMs = latestTs;
            if (touchedSelCandles && eng->SelectedInstrument < eng->InstrumentCount)
                RecomputeTechnicals(eng, eng->SelectedInstrument);
            StepMarketAndMatching(eng, UI::GetFrameTimeUs() / 1000000ull);
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void OnSwapTickersResponse(Http::Response* resp) { HandleTickersHttpResponse(resp, true); }
        void OnSpotTickersResponse(Http::Response* resp) { HandleTickersHttpResponse(resp, false); }

        void StartTickerPoll(bool isSwap)
        {
            if (!g_mkt || UI::IsAutomated()) return;
            Http::RequestId& slot = isSwap ? g_mkt->TickerSwapReq : g_mkt->TickerSpotReq;
            if (slot != Http::InvalidRequestId) return;

            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = isSwap
                ? S("https://www.okx.com/api/v5/market/tickers?instType=SWAP")
                : S("https://www.okx.com/api/v5/market/tickers?instType=SPOT");
            req.ResponseCallback = isSwap ? OnSwapTickersResponse : OnSpotTickersResponse;
            req.UserData = g_mkt;
            slot = Http::Start(req);
        }

        void OnOrderBookResponse(Http::Response* resp)
        {
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            ctx->BookReq = Http::InvalidRequestId;
            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;

            EngineState* eng = ctx->Engine;
            const i32 foundIdx = FindInstrumentIndex(eng, ctx->BookReqInstId);
            if (foundIdx < 0) return;

            const u32 instIdx = (u32)foundIdx;
            const Json::Value* bObj = &arr->ArrayValue.Items[0];
            OrderBookSnapshot& book = eng->Books[instIdx];
            const f64 ctFactor = eng->Instruments[instIdx].Type == InstType::Swap
                ? (eng->Instruments[instIdx].ContractVal > 0.0 ? eng->Instruments[instIdx].ContractVal : 1.0)
                : 1.0;

            if (const Json::Value* asks = Json::Get(bObj, S("asks")); Json::IsArray(asks))
            {
                book.AskCount = 0;
                f64 cum = 0.0;
                for (u32 i = 0; i < asks->ArrayValue.Count && book.AskCount < MaxBookLevels; i++)
                {
                    const Json::Value* row = &asks->ArrayValue.Items[i];
                    if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                    const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                    const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0) * ctFactor;
                    if (px <= 0.0) continue;
                    cum += sz;
                    book.Asks[book.AskCount++] = { px, sz, cum };
                }
            }

            if (const Json::Value* bids = Json::Get(bObj, S("bids")); Json::IsArray(bids))
            {
                book.BidCount = 0;
                f64 cum = 0.0;
                for (u32 i = 0; i < bids->ArrayValue.Count && book.BidCount < MaxBookLevels; i++)
                {
                    const Json::Value* row = &bids->ArrayValue.Items[i];
                    if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                    const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                    const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0) * ctFactor;
                    if (px <= 0.0) continue;
                    cum += sz;
                    book.Bids[book.BidCount++] = { px, sz, cum };
                }
            }

            const u64 ts = ParseJsonU64Flexible(Json::Get(bObj, S("ts")), UI::GetFrameTimeUs() / 1000ull);
            FinalizeOrderBookMetrics(eng, instIdx, ts, !IsWebSocketConnected());
            eng->LastMarketUpdateMs = ts;
            StepMarketAndMatching(eng, UI::GetFrameTimeUs() / 1000000ull);
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void OnFundingRateResponse(Http::Response* resp)
        {
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            ctx->FundingReq = Http::InvalidRequestId;
            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;

            EngineState* eng = ctx->Engine;
            const Json::Value* item = &arr->ArrayValue.Items[0];
            if (!Json::IsObject(item)) return;

            const SChar* instId = Json::AsString(Json::Get(item, S("instId")), ctx->FundingReqInstId);
            const i32 idx = FindInstrumentIndex(eng, instId);
            if (idx < 0) return;

            InstrumentSpec& s = eng->Instruments[idx];
            f64 curRate = 0.0;
            if (TryParseJsonNumberFlexible(Json::Get(item, S("fundingRate")), &curRate))
            {
                s.FundingRate = curRate;
                f64 nextRate = 0.0;
                s.NextFundingRate = TryParseJsonNumberFlexible(Json::Get(item, S("nextFundingRate")), &nextRate) ? nextRate : curRate;
            }
            const u64 fTime = ParseJsonU64Flexible(Json::Get(item, S("fundingTime")), 0);
            if (fTime > 0) s.NextFundingTimeMs = fTime;
            ctx->HasLiveSwapAux[idx] = true;
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void OnOpenInterestResponse(Http::Response* resp)
        {
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            ctx->OpenInterestReq = Http::InvalidRequestId;
            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;

            EngineState* eng = ctx->Engine;
            const Json::Value* item = &arr->ArrayValue.Items[0];
            if (!Json::IsObject(item)) return;

            const SChar* instId = Json::AsString(Json::Get(item, S("instId")), ctx->OiReqInstId);
            const i32 idx = FindInstrumentIndex(eng, instId);
            if (idx < 0) return;

            InstrumentSpec& s = eng->Instruments[idx];
            const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
            const f64 oiCcy = ParseJsonNumberFlexible(Json::Get(item, S("oiCcy")), 0.0);
            const f64 oiRaw = ParseJsonNumberFlexible(Json::Get(item, S("oi")), 0.0);
            const f64 oiUsd = ParseJsonNumberFlexible(Json::Get(item, S("oiUsd")), 0.0);
            const f64 oiBase = oiCcy > 0.0 ? oiCcy : (oiRaw * ctVal);
            if (oiBase > 0.0)
            {
                s.OpenInterestBase = oiBase;
                s.OpenInterestUsd = oiUsd > 0.0 ? oiUsd : (oiBase * s.LastPrice);
                ctx->HasLiveSwapAux[idx] = true;
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }
        }

        void OnCandlesResponse(Http::Response* resp)
        {
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            ctx->CandleReq = Http::InvalidRequestId;
            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count < 5) return;

            EngineState* eng = ctx->Engine;
            if (ctx->CandleReqBarIndex != eng->SelectedBarIndex)
                return;

            const i32 foundIdx = FindInstrumentIndex(eng, ctx->CandleReqInstId);
            if (foundIdx < 0) return;
            const u32 instIdx = (u32)foundIdx;

            const u32 rawCount = arr->ArrayValue.Count < MaxCandles ? arr->ArrayValue.Count : MaxCandles;
            CandleBar* incoming = SArena_PushArrayRaw<CandleBar>(resp->Arena, rawCount);
            u32 inCount = 0;

            // OKX returns newest first; reverse into chronological oldest -> newest
            for (i32 i = (i32)rawCount - 1; i >= 0; i--)
            {
                const Json::Value* row = &arr->ArrayValue.Items[i];
                if (!Json::IsArray(row) || row->ArrayValue.Count < 6) continue;
                CandleBar b = {};
                b.TimestampMs = ParseJsonU64Flexible(&row->ArrayValue.Items[0], 0);
                b.Open = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
                b.High = ParseJsonNumberFlexible(&row->ArrayValue.Items[2], 0.0);
                b.Low = ParseJsonNumberFlexible(&row->ArrayValue.Items[3], 0.0);
                b.Close = ParseJsonNumberFlexible(&row->ArrayValue.Items[4], 0.0);
                b.Volume = ParseJsonNumberFlexible(&row->ArrayValue.Items[5], 0.0);
                if (b.TimestampMs > 0 && b.Close > 0.0)
                    incoming[inCount++] = b;
            }

            if (inCount < 5) return;

            if (!ctx->HasLiveCandles[instIdx] || eng->CandleCounts[instIdx] == 0)
            {
                memcpy(&eng->Candles[instIdx][0], incoming, inCount * sizeof(CandleBar));
                eng->CandleCounts[instIdx] = inCount;
                ctx->HasLiveCandles[instIdx] = true;
                eng->CandleHistoryExhausted[instIdx] = false;
            }
            else
            {
                // Preserve older deep-paginated history strictly preceding incoming[0].TimestampMs
                const u64 firstIncomingTs = incoming[0].TimestampMs;
                const u32 oldCount = eng->CandleCounts[instIdx];
                u32 keepOlder = 0;
                while (keepOlder < oldCount && eng->Candles[instIdx][keepOlder].TimestampMs < firstIncomingTs)
                    keepOlder++;

                if (keepOlder + inCount <= MaxCandles)
                {
                    memcpy(&eng->Candles[instIdx][keepOlder], incoming, inCount * sizeof(CandleBar));
                    eng->CandleCounts[instIdx] = keepOlder + inCount;
                }
                else
                {
                    const u32 maxKeep = MaxCandles > inCount ? (MaxCandles - inCount) : 0;
                    const u32 dropPrefix = keepOlder > maxKeep ? (keepOlder - maxKeep) : 0;
                    if (maxKeep > 0 && dropPrefix > 0)
                        memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][dropPrefix], maxKeep * sizeof(CandleBar));
                    memcpy(&eng->Candles[instIdx][maxKeep], incoming, inCount * sizeof(CandleBar));
                    eng->CandleCounts[instIdx] = maxKeep + inCount;
                }
            }

            const u32 finalCount = eng->CandleCounts[instIdx];
            if (finalCount > 0)
            {
                eng->Instruments[instIdx].LastPrice = eng->Candles[instIdx][finalCount - 1].Close;
                if (eng->Instruments[instIdx].Type == InstType::Spot || eng->Instruments[instIdx].MarkPrice <= 0.0)
                    eng->Instruments[instIdx].MarkPrice = eng->Instruments[instIdx].LastPrice;
                eng->LastMarketUpdateMs = eng->Candles[instIdx][finalCount - 1].TimestampMs;
                RecomputeTechnicals(eng, instIdx);
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }
        }

        void StartHistoryHttpRequest(HistoryFetchContext* hctx)
        {
            if (!hctx || !hctx->Engine) return;
            SChar url[256];
            const SChar* endpoint = hctx->TriedArchiveEndpoint
                ? S("https://www.okx.com/api/v5/market/history-candles")
                : S("https://www.okx.com/api/v5/market/candles");
            SStr_Format(url, S("%s?instId=%s&bar=%s&after=%llu&limit=100"),
                endpoint,
                hctx->InstId,
                BarIntervalName(hctx->BarIndex),
                (unsigned long long)hctx->AfterTsMs);

            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
            req.UserData = hctx;
            req.ResponseCallback = [](Http::Response* resp)
            {
                HistoryFetchContext* hc = (HistoryFetchContext*)resp->UserData;
                hc->ReqId = Http::InvalidRequestId;
                EngineState* eng = hc->Engine;
                if (!eng) return;

                const u32 instIdx = hc->InstIndex;
                if (instIdx >= eng->InstrumentCount
                    || hc->BarIndex != eng->SelectedBarIndex
                    || SStr_CompareIgnoreCaseAscii(eng->Instruments[instIdx].InstId, hc->InstId) != 0)
                {
                    if (instIdx < MaxInstruments)
                        eng->CandleHistoryLoading[instIdx] = false;
                    return;
                }

                if (!resp->Succeeded())
                {
                    eng->CandleHistoryLoading[instIdx] = false;
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                    return;
                }

                Json::Value root = {};
                bool ok = false;
                ParseUtf8HttpBody(resp, &root, &ok);
                if (!ok)
                {
                    eng->CandleHistoryLoading[instIdx] = false;
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                    return;
                }

                const Json::Value* arr = UnwrapOkxData(&root);
                const u32 rawCount = Json::IsArray(arr) ? arr->ArrayValue.Count : 0;
                const u32 curCount = eng->CandleCounts[instIdx];
                const u64 oldestExistingTs = curCount > 0 ? eng->Candles[instIdx][0].TimestampMs : UINT64_MAX;

                CandleBar* parsed = rawCount > 0 ? SArena_PushArrayRaw<CandleBar>(resp->Arena, rawCount) : nullptr;
                u32 parsedCount = 0;

                // OKX returns newest first; reverse into oldest -> newest and keep strictly < oldestExistingTs
                for (i32 i = (i32)rawCount - 1; i >= 0; i--)
                {
                    const Json::Value* row = &arr->ArrayValue.Items[i];
                    if (!Json::IsArray(row) || row->ArrayValue.Count < 6) continue;
                    CandleBar b = {};
                    b.TimestampMs = ParseJsonU64Flexible(&row->ArrayValue.Items[0], 0);
                    b.Open = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0);
                    b.High = ParseJsonNumberFlexible(&row->ArrayValue.Items[2], 0.0);
                    b.Low = ParseJsonNumberFlexible(&row->ArrayValue.Items[3], 0.0);
                    b.Close = ParseJsonNumberFlexible(&row->ArrayValue.Items[4], 0.0);
                    b.Volume = ParseJsonNumberFlexible(&row->ArrayValue.Items[5], 0.0);
                    if (b.TimestampMs > 0 && b.TimestampMs < oldestExistingTs && b.Close > 0.0)
                        parsed[parsedCount++] = b;
                }

                if (parsedCount == 0)
                {
                    if (!hc->TriedArchiveEndpoint)
                    {
                        hc->TriedArchiveEndpoint = true;
                        StartHistoryHttpRequest(hc);
                        return;
                    }
                    eng->CandleHistoryLoading[instIdx] = false;
                    eng->CandleHistoryExhausted[instIdx] = true;
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                    return;
                }

                const u32 room = curCount < MaxCandles ? (MaxCandles - curCount) : 0;
                const u32 take = parsedCount <= room ? parsedCount : room;
                if (take > 0)
                {
                    memmove(&eng->Candles[instIdx][take], &eng->Candles[instIdx][0], curCount * sizeof(CandleBar));
                    memcpy(&eng->Candles[instIdx][0], parsed + (parsedCount - take), take * sizeof(CandleBar));
                    eng->CandleCounts[instIdx] = curCount + take;
                }

                eng->CandleHistoryLoading[instIdx] = false;
                if (eng->CandleCounts[instIdx] >= MaxCandles)
                    eng->CandleHistoryExhausted[instIdx] = true;

                RecomputeTechnicals(eng, instIdx);
                UI::RequestNextFrame(UI::FrameReason::Animation);
            };

            hctx->ReqId = Http::Start(req);
            if (hctx->ReqId == Http::InvalidRequestId && hctx->InstIndex < MaxInstruments)
                hctx->Engine->CandleHistoryLoading[hctx->InstIndex] = false;
        }

        void HandleCatalogInstrumentsResponse(Http::Response* resp, bool isSwap)
        {
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (isSwap) ctx->CatalogSwapReq = Http::InvalidRequestId;
            else ctx->CatalogSpotReq = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr)) return;

            EngineState* eng = ctx->Engine;

            // Leave balanced headroom so both SWAP and SPOT populate when combined live pairs exceed 512
            const u32 otherReserved = ((isSwap ? ctx->CatalogSpotReq : ctx->CatalogSwapReq) != Http::InvalidRequestId) ? 180u : 0u;
            const u32 capLimit = MaxCatalogItems > otherReserved ? (MaxCatalogItems - otherReserved) : MaxCatalogItems;

            for (u32 i = 0; i < arr->ArrayValue.Count; i++)
            {
                const Json::Value* item = &arr->ArrayValue.Items[i];
                if (!Json::IsObject(item)) continue;

                const SChar* state = Json::AsString(Json::Get(item, S("state")));
                if (SStr_CompareIgnoreCaseAscii(state, S("live")) != 0)
                    continue;

                const SChar* instId = Json::AsString(Json::Get(item, S("instId")));
                if (!instId || !instId[0]) continue;

                SChar baseCcy[12] = {};
                SChar quoteCcy[12] = {};
                f64 tickSz = ParseJsonNumberFlexible(Json::Get(item, S("tickSz")), 0.0);
                f64 lotRaw = ParseJsonNumberFlexible(Json::Get(item, S("lotSz")), 0.0);
                f64 ctVal = 1.0;

                if (isSwap)
                {
                    const SChar* ctType = Json::AsString(Json::Get(item, S("ctType")));
                    const SChar* settleCcy = Json::AsString(Json::Get(item, S("settleCcy")));
                    if (SStr_CompareIgnoreCaseAscii(ctType, S("linear")) != 0
                        || SStr_CompareIgnoreCaseAscii(settleCcy, S("USDT")) != 0)
                        continue;

                    const SChar* ctValCcy = Json::AsString(Json::Get(item, S("ctValCcy")));
                    if (ctValCcy && ctValCcy[0])
                        SStr_Copy(baseCcy, ctValCcy);
                    else
                        ExtractBaseBeforeDash(instId, baseCcy, 12);
                    SStr_Copy(quoteCcy, S("USDT"));

                    ctVal = ParseJsonNumberFlexible(Json::Get(item, S("ctVal")), 1.0);
                    if (ctVal <= 0.0) ctVal = 1.0;
                }
                else
                {
                    const SChar* bCcy = Json::AsString(Json::Get(item, S("baseCcy")));
                    const SChar* qCcy = Json::AsString(Json::Get(item, S("quoteCcy")));
                    if (SStr_CompareIgnoreCaseAscii(qCcy, S("USDT")) != 0)
                        continue;
                    if (bCcy && bCcy[0])
                        SStr_Copy(baseCcy, bCcy);
                    else
                        ExtractBaseBeforeDash(instId, baseCcy, 12);
                    SStr_Copy(quoteCcy, S("USDT"));
                    ctVal = 1.0;
                }

                if (!baseCcy[0] || tickSz <= 0.0)
                    continue;
                const f64 lotBase = (lotRaw > 0.0 ? lotRaw : 1.0) * ctVal;

                // Also refine precision on active watchlist instruments if present
                const i32 activeIdx = FindInstrumentIndex(eng, instId);
                if (activeIdx >= 0)
                {
                    eng->Instruments[activeIdx].TickSize = tickSz;
                    eng->Instruments[activeIdx].ContractVal = ctVal;
                    if (lotBase > 0.0)
                        eng->Instruments[activeIdx].LotSize = lotBase;
                }

                const i32 existingCat = FindCatalogIndex(eng, instId);
                if (existingCat >= 0)
                {
                    CatalogInstrument& c = eng->Catalog[existingCat];
                    SStr_Copy(c.BaseCcy, baseCcy);
                    SStr_Copy(c.QuoteCcy, quoteCcy);
                    c.Type = isSwap ? InstType::Swap : InstType::Spot;
                    c.TickSize = tickSz;
                    c.LotSize = lotBase;
                    c.ContractVal = ctVal;
                }
                else if (eng->CatalogCount < capLimit && eng->CatalogCount < MaxCatalogItems)
                {
                    CatalogInstrument& c = eng->Catalog[eng->CatalogCount++];
                    c = {};
                    SStr_Copy(c.InstId, instId);
                    SStr_Copy(c.BaseCcy, baseCcy);
                    SStr_Copy(c.QuoteCcy, quoteCcy);
                    c.Type = isSwap ? InstType::Swap : InstType::Spot;
                    c.TickSize = tickSz;
                    c.LotSize = lotBase;
                    c.ContractVal = ctVal;
                }
            }

            // Enrich LastPrice / Change24hPct / VolUsd24h for newly inserted catalog instruments
            StartTickerPoll(isSwap);
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void OnCatalogSwapResponse(Http::Response* resp) { HandleCatalogInstrumentsResponse(resp, true); }
        void OnCatalogSpotResponse(Http::Response* resp) { HandleCatalogInstrumentsResponse(resp, false); }
    }

    void Initialize(SArena* permanentArena, EngineState* eng)
    {
        g_cliJob = SArena_Push<CliSyncJob>(permanentArena);
        g_cliJob->Engine = eng;
        g_cliJob->TaskHandle = Tasks::InvalidHandle;

        g_mkt = SArena_Push<MarketPollContext>(permanentArena);
        g_mkt->Engine = eng;
        g_mkt->LastPolledInst = UINT32_MAX;
        g_mkt->LastPolledBar = UINT32_MAX;

        g_hist = SArena_Push<HistoryFetchContext>(permanentArena);
        g_hist->Engine = eng;
        g_hist->ReqId = Http::InvalidRequestId;

        g_ws = SArena_Push<WsBridgeState>(permanentArena);
        g_ws->Engine = eng;

        if (UI::IsAutomated())
        {
            eng->MarketStreamMode = StreamMode::OfflineSim;
            return;
        }

        eng->MarketStreamMode = StreamMode::RestPolling;
        g_ws->UiQueue = EventQueue::Current();

        BuildDesiredSubscriptions(eng, &g_ws->DesiredPub, &g_ws->DesiredBiz);
        g_ws->CachedDesiredPub = g_ws->DesiredPub;
        g_ws->CachedDesiredBiz = g_ws->DesiredBiz;
        g_ws->DesiredGen = 1;

#if defined(_WIN32)
        g_ws->PublicEp.PathWide = L"/ws/v5/public";
        g_ws->PublicEp.IsBusiness = false;
        g_ws->BusinessEp.PathWide = L"/ws/v5/business";
        g_ws->BusinessEp.IsBusiness = true;

        g_ws->PublicEp.ThreadHandle = ::CreateThread(nullptr, 128 * 1024, WsEndpointThreadProc, &g_ws->PublicEp, 0, nullptr);
        g_ws->BusinessEp.ThreadHandle = ::CreateThread(nullptr, 128 * 1024, WsEndpointThreadProc, &g_ws->BusinessEp, 0, nullptr);
        g_ws->ControlThreadHandle = ::CreateThread(nullptr, 64 * 1024, WsControlThreadProc, nullptr, 0, nullptr);
#endif

        RequestCatalogRefresh(eng);
        RequestMarketRefresh(eng, true);
        RequestOkxCliReadOnlySync(eng, false);
    }

    void Shutdown()
    {
        if (g_cliJob)
        {
            SAtomicStore(&g_cliJob->CancelRequested, 1);
#if defined(_WIN32)
            TerminateActiveCliJobTree(g_cliJob);
#endif
        }

        if (g_ws)
        {
            SAtomicStore(&g_ws->StopRequested, 1);
            g_ws->UiQueue = nullptr;
            SEventSignal(&g_ws->ControlWakeEvent);

#if defined(_WIN32)
            SEventSignal(&g_ws->PublicEp.StopEvent);
            SEventSignal(&g_ws->BusinessEp.StopEvent);
            CloseEndpointHandles(&g_ws->PublicEp);
            CloseEndpointHandles(&g_ws->BusinessEp);

            HANDLE threads[3] = {};
            u32 threadCount = 0;
            if (g_ws->PublicEp.ThreadHandle) threads[threadCount++] = g_ws->PublicEp.ThreadHandle;
            if (g_ws->BusinessEp.ThreadHandle) threads[threadCount++] = g_ws->BusinessEp.ThreadHandle;
            if (g_ws->ControlThreadHandle) threads[threadCount++] = g_ws->ControlThreadHandle;

            if (threadCount > 0)
                ::WaitForMultipleObjects(threadCount, threads, TRUE, 300);

            if (g_ws->PublicEp.ThreadHandle)
            {
                ::CloseHandle(g_ws->PublicEp.ThreadHandle);
                g_ws->PublicEp.ThreadHandle = nullptr;
            }
            if (g_ws->BusinessEp.ThreadHandle)
            {
                ::CloseHandle(g_ws->BusinessEp.ThreadHandle);
                g_ws->BusinessEp.ThreadHandle = nullptr;
            }
            if (g_ws->ControlThreadHandle)
            {
                ::CloseHandle(g_ws->ControlThreadHandle);
                g_ws->ControlThreadHandle = nullptr;
            }
#endif
        }

        if (g_cliJob && Tasks::IsValid(g_cliJob->TaskHandle))
        {
            Tasks::Cancel(g_cliJob->TaskHandle);
            g_cliJob->TaskHandle = Tasks::InvalidHandle;
        }

        if (g_hist && g_hist->ReqId != Http::InvalidRequestId)
        {
            Http::Cancel(g_hist->ReqId);
            g_hist->ReqId = Http::InvalidRequestId;
        }

        if (g_mkt)
        {
            if (g_mkt->TickerSwapReq != Http::InvalidRequestId) Http::Cancel(g_mkt->TickerSwapReq);
            if (g_mkt->TickerSpotReq != Http::InvalidRequestId) Http::Cancel(g_mkt->TickerSpotReq);
            if (g_mkt->BookReq != Http::InvalidRequestId) Http::Cancel(g_mkt->BookReq);
            if (g_mkt->CandleReq != Http::InvalidRequestId) Http::Cancel(g_mkt->CandleReq);
            if (g_mkt->FundingReq != Http::InvalidRequestId) Http::Cancel(g_mkt->FundingReq);
            if (g_mkt->OpenInterestReq != Http::InvalidRequestId) Http::Cancel(g_mkt->OpenInterestReq);
            if (g_mkt->CatalogSwapReq != Http::InvalidRequestId) Http::Cancel(g_mkt->CatalogSwapReq);
            if (g_mkt->CatalogSpotReq != Http::InvalidRequestId) Http::Cancel(g_mkt->CatalogSpotReq);
            g_mkt->TickerSwapReq = Http::InvalidRequestId;
            g_mkt->TickerSpotReq = Http::InvalidRequestId;
            g_mkt->BookReq = Http::InvalidRequestId;
            g_mkt->CandleReq = Http::InvalidRequestId;
            g_mkt->FundingReq = Http::InvalidRequestId;
            g_mkt->OpenInterestReq = Http::InvalidRequestId;
            g_mkt->CatalogSwapReq = Http::InvalidRequestId;
            g_mkt->CatalogSpotReq = Http::InvalidRequestId;
        }
    }

    void RequestCatalogRefresh(EngineState* eng)
    {
        if (!g_mkt || !eng || UI::IsAutomated()) return;
        g_mkt->Engine = eng;

        if (g_mkt->CatalogSwapReq == Http::InvalidRequestId)
        {
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = S("https://www.okx.com/api/v5/public/instruments?instType=SWAP");
            req.ResponseCallback = OnCatalogSwapResponse;
            req.UserData = g_mkt;
            g_mkt->CatalogSwapReq = Http::Start(req);
        }

        if (g_mkt->CatalogSpotReq == Http::InvalidRequestId)
        {
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = S("https://www.okx.com/api/v5/public/instruments?instType=SPOT");
            req.ResponseCallback = OnCatalogSpotResponse;
            req.UserData = g_mkt;
            g_mkt->CatalogSpotReq = Http::Start(req);
        }
    }

    void RequestMarketRefresh(EngineState* eng, bool includeCandles)
    {
        if (!g_mkt || !eng || eng->InstrumentCount == 0 || UI::IsAutomated()) return;
        g_mkt->Engine = eng;

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];

        if (!IsWebSocketConnected())
        {
            StartTickerPoll(true);
            StartTickerPoll(false);
        }

        if (g_mkt->BookReq != Http::InvalidRequestId
            && SStr_CompareIgnoreCaseAscii(g_mkt->BookReqInstId, spec.InstId) != 0)
        {
            Http::Cancel(g_mkt->BookReq);
            g_mkt->BookReq = Http::InvalidRequestId;
        }

        if (g_mkt->BookReq == Http::InvalidRequestId)
        {
            SStr_Copy(g_mkt->BookReqInstId, spec.InstId);
            SChar url[192];
            SStr_Format(url, S("https://www.okx.com/api/v5/market/books?instId=%s&sz=10"), spec.InstId);
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
            req.ResponseCallback = OnOrderBookResponse;
            req.UserData = g_mkt;
            g_mkt->BookReq = Http::Start(req);
        }

        if (includeCandles)
        {
            if (g_mkt->CandleReq != Http::InvalidRequestId
                && (SStr_CompareIgnoreCaseAscii(g_mkt->CandleReqInstId, spec.InstId) != 0
                    || g_mkt->CandleReqBarIndex != eng->SelectedBarIndex))
            {
                Http::Cancel(g_mkt->CandleReq);
                g_mkt->CandleReq = Http::InvalidRequestId;
            }

            if (g_mkt->CandleReq == Http::InvalidRequestId)
            {
                SStr_Copy(g_mkt->CandleReqInstId, spec.InstId);
                g_mkt->CandleReqBarIndex = eng->SelectedBarIndex;
                SChar url[192];
                SStr_Format(url, S("https://www.okx.com/api/v5/market/candles?instId=%s&bar=%s&limit=300"),
                    spec.InstId, BarIntervalName(eng->SelectedBarIndex));
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = OnCandlesResponse;
                req.UserData = g_mkt;
                g_mkt->CandleReq = Http::Start(req);
            }
        }

        // Enrich SWAP funding-rate & open-interest on first selection or when WS is disconnected
        if (spec.Type == InstType::Swap && (!IsWebSocketConnected() || !g_mkt->HasLiveSwapAux[instIdx]))
        {
            if (g_mkt->FundingReq != Http::InvalidRequestId
                && SStr_CompareIgnoreCaseAscii(g_mkt->FundingReqInstId, spec.InstId) != 0)
            {
                Http::Cancel(g_mkt->FundingReq);
                g_mkt->FundingReq = Http::InvalidRequestId;
            }
            if (g_mkt->FundingReq == Http::InvalidRequestId)
            {
                SStr_Copy(g_mkt->FundingReqInstId, spec.InstId);
                SChar url[192];
                SStr_Format(url, S("https://www.okx.com/api/v5/public/funding-rate?instId=%s"), spec.InstId);
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = OnFundingRateResponse;
                req.UserData = g_mkt;
                g_mkt->FundingReq = Http::Start(req);
            }

            if (g_mkt->OpenInterestReq != Http::InvalidRequestId
                && SStr_CompareIgnoreCaseAscii(g_mkt->OiReqInstId, spec.InstId) != 0)
            {
                Http::Cancel(g_mkt->OpenInterestReq);
                g_mkt->OpenInterestReq = Http::InvalidRequestId;
            }
            if (g_mkt->OpenInterestReq == Http::InvalidRequestId)
            {
                SStr_Copy(g_mkt->OiReqInstId, spec.InstId);
                SChar url[192];
                SStr_Format(url, S("https://www.okx.com/api/v5/public/open-interest?instType=SWAP&instId=%s"), spec.InstId);
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = OnOpenInterestResponse;
                req.UserData = g_mkt;
                g_mkt->OpenInterestReq = Http::Start(req);
            }
        }
    }

    void RequestMoreHistory(EngineState* eng, u32 instIdx)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;

        const u32 curCount = eng->CandleCounts[instIdx];
        if (curCount == 0) return;
        if (curCount >= MaxCandles)
        {
            eng->CandleHistoryLoading[instIdx] = false;
            eng->CandleHistoryExhausted[instIdx] = true;
            return;
        }
        if (eng->CandleHistoryLoading[instIdx] || eng->CandleHistoryExhausted[instIdx])
            return;

        if (UI::IsAutomated())
        {
            const u32 room = MaxCandles - curCount;
            const u32 addCount = room < 160u ? room : 160u;
            const u64 stepMs = (curCount >= 2 && eng->Candles[instIdx][1].TimestampMs > eng->Candles[instIdx][0].TimestampMs)
                ? (eng->Candles[instIdx][1].TimestampMs - eng->Candles[instIdx][0].TimestampMs)
                : BarIntervalDurationMs(eng->SelectedBarIndex);

            memmove(&eng->Candles[instIdx][addCount], &eng->Candles[instIdx][0], curCount * sizeof(CandleBar));

            u32 rng = 0xA5A5F00Du ^ (instIdx * 2654435761u) ^ (curCount * 2246822519u);
            auto nextRand = [&]() -> f64
            {
                rng ^= rng << 13;
                rng ^= rng >> 17;
                rng ^= rng << 5;
                return (f64)(rng & 0xFFFFu) / 65535.0;
            };

            const f64 anchorPrice = eng->Instruments[instIdx].LastPrice > 0.0
                ? eng->Instruments[instIdx].LastPrice
                : eng->Candles[instIdx][addCount].Close;

            for (i32 i = (i32)addCount - 1; i >= 0; i--)
            {
                const CandleBar& newer = eng->Candles[instIdx][i + 1];
                CandleBar& b = eng->Candles[instIdx][i];
                b.TimestampMs = newer.TimestampMs > stepMs ? (newer.TimestampMs - stepMs) : 0ull;
                b.Close = newer.Open;

                const f64 volStep = MaxF64(eng->Instruments[instIdx].TickSize, b.Close * 0.0038);
                const f64 drift = (nextRand() - 0.495) * volStep;
                const f64 wave = sin((f64)(curCount + (u32)i) * 0.14 + (f64)instIdx) * (volStep * 0.32);
                b.Open = MaxF64(anchorPrice * 0.25, b.Close - drift - wave);

                const f64 hiBase = MaxF64(b.Open, b.Close);
                const f64 loBase = MinF64(b.Open, b.Close);
                b.High = hiBase + nextRand() * volStep * 0.72;
                b.Low = MaxF64(anchorPrice * 0.15, loBase - nextRand() * volStep * 0.72);
                b.Volume = (45.0 + nextRand() * 240.0) * (1000.0 / MaxF64(1.0, anchorPrice * 0.01));
            }

            eng->CandleCounts[instIdx] = curCount + addCount;
            eng->CandleHistoryLoading[instIdx] = false;
            eng->CandleHistoryExhausted[instIdx] = (eng->CandleCounts[instIdx] >= MaxCandles);
            RecomputeTechnicals(eng, instIdx);
            UI::RequestNextFrame(UI::FrameReason::Animation);
            return;
        }

        if (!g_hist || !g_mkt) return;

        // Wait for initial 300-bar live snapshot before paginating backwards from synthetic seed timestamps
        if (!g_mkt->HasLiveCandles[instIdx])
        {
            if (g_mkt->CandleReq == Http::InvalidRequestId && instIdx == eng->SelectedInstrument)
                RequestMarketRefresh(eng, true);
            return;
        }

        if (g_hist->ReqId != Http::InvalidRequestId)
        {
            if (g_hist->InstIndex == instIdx && g_hist->BarIndex == eng->SelectedBarIndex)
                return;
            const u32 prevIdx = g_hist->InstIndex;
            Http::Cancel(g_hist->ReqId);
            g_hist->ReqId = Http::InvalidRequestId;
            if (prevIdx < MaxInstruments)
                eng->CandleHistoryLoading[prevIdx] = false;
        }

        g_hist->Engine = eng;
        g_hist->InstIndex = instIdx;
        g_hist->BarIndex = eng->SelectedBarIndex;
        SStr_Copy(g_hist->InstId, eng->Instruments[instIdx].InstId);
        g_hist->AfterTsMs = eng->Candles[instIdx][0].TimestampMs;
        g_hist->TriedArchiveEndpoint = false;
        eng->CandleHistoryLoading[instIdx] = true;

        StartHistoryHttpRequest(g_hist);
    }

    void Tick(EngineState* eng, u64 frameTimeUs)
    {
        if (!eng) return;
        if (UI::IsAutomated() || !g_mkt)
        {
            eng->MarketStreamMode = StreamMode::OfflineSim;
            return;
        }

        // Sync desired WebSocket subscriptions whenever SelectedInstrument, SelectedBarIndex, or Watchlist changes
        if (g_ws)
        {
            WsSubSet desiredPub = {};
            WsSubSet desiredBiz = {};
            BuildDesiredSubscriptions(eng, &desiredPub, &desiredBiz);

            if (!SubSetEquals(desiredPub, g_ws->CachedDesiredPub)
                || !SubSetEquals(desiredBiz, g_ws->CachedDesiredBiz))
            {
                g_ws->CachedDesiredPub = desiredPub;
                g_ws->CachedDesiredBiz = desiredBiz;

                SLockAcquire(&g_ws->SubLock);
                g_ws->DesiredPub = desiredPub;
                g_ws->DesiredBiz = desiredBiz;
                g_ws->DesiredGen++;
                SLockRelease(&g_ws->SubLock);

                SEventSignal(&g_ws->ControlWakeEvent);
            }
        }

        DrainStagedWsEvents(eng, frameTimeUs);

        const bool wsLive = IsWebSocketConnected();
        eng->MarketStreamMode = wsLive ? StreamMode::WebSocketLive : StreamMode::RestPolling;

        const bool barChanged = (g_mkt->LastPolledBar != UINT32_MAX && g_mkt->LastPolledBar != eng->SelectedBarIndex);
        if (barChanged)
        {
            if (g_hist && g_hist->ReqId != Http::InvalidRequestId)
            {
                Http::Cancel(g_hist->ReqId);
                g_hist->ReqId = Http::InvalidRequestId;
            }
            for (u32 i = 0; i < MaxInstruments; i++)
            {
                g_mkt->HasLiveCandles[i] = false;
                eng->CandleHistoryLoading[i] = false;
                eng->CandleHistoryExhausted[i] = false;
            }
        }

        const bool symbolOrBarChanged = (g_mkt->LastPolledInst != eng->SelectedInstrument)
            || (g_mkt->LastPolledBar != eng->SelectedBarIndex);

        if (symbolOrBarChanged)
        {
            g_mkt->LastPolledInst = eng->SelectedInstrument;
            g_mkt->LastPolledBar = eng->SelectedBarIndex;
            g_mkt->LastFastPollUs = frameTimeUs;
            g_mkt->LastCandlePollUs = frameTimeUs;
            const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
            const bool needCandleSnapshot = !g_mkt->HasLiveCandles[selIdx] || barChanged;
            RequestMarketRefresh(eng, needCandleSnapshot);
            return;
        }

        // True 0% idle CPU when WebSocket is connected: no periodic REST polling timers!
        if (wsLive)
        {
#if defined(_WIN32)
            // If /ws/v5/business is still handshaking or reconnecting, refresh candles lightly only when needed
            if (g_ws && SAtomicLoad(&g_ws->BusinessEp.Connected) == 0
                && frameTimeUs - g_mkt->LastCandlePollUs >= 15000000ull)
            {
                g_mkt->LastCandlePollUs = frameTimeUs;
                RequestMarketRefresh(eng, true);
            }
#endif
            return;
        }

        // Fallback REST polling every 2.5s only while WebSocket is disconnected
        if (frameTimeUs - g_mkt->LastFastPollUs >= 2500000ull)
        {
            g_mkt->LastFastPollUs = frameTimeUs;
            const bool dueCandles = (frameTimeUs - g_mkt->LastCandlePollUs >= 12000000ull);
            if (dueCandles) g_mkt->LastCandlePollUs = frameTimeUs;
            RequestMarketRefresh(eng, dueCandles);
        }
        else
        {
            UI::RequestFrameAfter(2500000ull - (frameTimeUs - g_mkt->LastFastPollUs));
        }
    }

    void RequestOkxCliReadOnlySync(EngineState* eng, bool cloneToMirrorOnFinish)
    {
        if (!g_cliJob) return;
        if (UI::IsAutomated())
        {
            eng->RealOkx.CliLoggedIn = true;
            eng->RealOkx.Synced = true;
            eng->RealOkx.TotalValuationUsdt = 42650.0;
            eng->RealOkx.TradingEquityUsdt = 32650.0;
            eng->RealOkx.FundingTotalUsdt = 10000.0;
            eng->RealOkx.BalanceCount = 2;
            SStr_Copy(eng->RealOkx.Balances[0].Ccy, S("USDT"));
            eng->RealOkx.Balances[0] = { { u'U', u'S', u'D', u'T', 0 }, 28500.0, 28500.0, 0.0, 28500.0 };
            SStr_Copy(eng->RealOkx.Balances[1].Ccy, S("ETH"));
            eng->RealOkx.Balances[1].TotalBal = 3.88;
            eng->RealOkx.Balances[1].AvailBal = 3.88;
            eng->RealOkx.Balances[1].UsdValue = 3.88 * 3640.2;
            SStr_Copy(eng->RealOkx.StatusNote, S("OKX LIVE READ-ONLY // AUTOMATED HARNESS SNAPSHOT [mode: live]"));
            if (cloneToMirrorOnFinish)
                CloneRealAccountToMirror(eng, 1796894400ull);
            return;
        }

        if (SAtomicCompareExchange(&g_cliJob->InFlight, 0, 1))
        {
            SAtomicStore(&g_cliJob->CancelRequested, 0);
            g_cliJob->Engine = eng;
            g_cliJob->CloneToMirror = cloneToMirrorOnFinish;
            g_cliJob->TaskHandle = Tasks::Submit(CliSyncWorker, CliSyncDone, g_cliJob);
            if (!Tasks::IsValid(g_cliJob->TaskHandle))
                SAtomicStore(&g_cliJob->InFlight, 0);
        }
    }

    bool IsWebSocketConnected()
    {
#if defined(_WIN32)
        return !UI::IsAutomated() && g_ws && SAtomicLoad(&g_ws->PublicEp.Connected) != 0;
#else
        return false;
#endif
    }

    bool IsOkxSyncInFlight()
    {
        return g_cliJob && SAtomicLoad(&g_cliJob->InFlight) != 0;
    }

    bool IsMarketPollInFlight()
    {
        return g_mkt && (g_mkt->TickerSwapReq != Http::InvalidRequestId
            || g_mkt->TickerSpotReq != Http::InvalidRequestId
            || g_mkt->BookReq != Http::InvalidRequestId
            || g_mkt->CandleReq != Http::InvalidRequestId);
    }
}
