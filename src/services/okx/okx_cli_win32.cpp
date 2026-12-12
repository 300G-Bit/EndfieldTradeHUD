#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <type_traits>

namespace Trade::Bridge::Detail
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

        static_assert(std::is_trivially_destructible_v<CliSyncJob>, "CliSyncJob must remain POD");

        CliSyncJob* g_cliJob = nullptr;

        // Strict compile & runtime read-only guard: blocks any non-read OKX CLI subcommands.
        bool IsStrictlyReadOnlyOkxArgs(const SChar* args)
        {
            if (!args || !args[0]) return false;
            const bool allowedPrefix = (SStr_CompareIgnoreCaseAscii(args, S("auth status --json")) == 0) ||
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
            if (job->ActiveJobObj) ::TerminateJobObject(job->ActiveJobObj, 1);
            SLockRelease(&job->ProcLock);
        }

        bool RunOkxReadOnlyJson(CliSyncJob* job, SArena* arena, const SChar* subArgs, Json::Value* outVal)
        {
            if (IsCliSyncCanceled(job)) return false;
            if (!IsStrictlyReadOnlyOkxArgs(subArgs)) return false;

            const SChar* okxCmdPath =
                FileSystem::Exists(S("D:/node.js/node_global/okx.cmd")) ? S("D:\\node.js\\node_global\\okx.cmd") : S("okx.cmd");

            SChar cmdLine[512];
            SStr_Format(cmdLine, S("cmd.exe /d /s /c \"\"%s\" %s\""), okxCmdPath, subArgs);

            SECURITY_ATTRIBUTES sa = {};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;

            HANDLE readPipe = nullptr;
            HANDLE writePipe = nullptr;
            if (!::CreatePipe(&readPipe, &writePipe, &sa, 0)) return false;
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
            const BOOL launched = ::CreateProcessW(nullptr, (wchar_t*)cmdLine, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                                                   nullptr, nullptr, &si, &pi);

            ::CloseHandle(writePipe);
            if (!launched)
            {
                if (hJob) ::CloseHandle(hJob);
                ::CloseHandle(readPipe);
                return false;
            }

            if (hJob) ::AssignProcessToJobObject(hJob, pi.hProcess);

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
                if (hJob)
                    ::TerminateJobObject(hJob, 1);
                else
                    ::TerminateProcess(pi.hProcess, 1);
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
                if (hJob)
                    ::TerminateJobObject(hJob, 1);
                else
                    ::TerminateProcess(pi.hProcess, 1);
            }

            ::WaitForSingleObject(pi.hProcess, canceled ? 50u : 8000u);
            DWORD exitCode = 1;
            ::GetExitCodeProcess(pi.hProcess, &exitCode);

            if (job)
            {
                SLockAcquire(&job->ProcLock);
                if (job->ActiveJobObj == hJob) job->ActiveJobObj = nullptr;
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
        bool RunOkxReadOnlyJson(CliSyncJob*, SArena*, const SChar*, Json::Value*)
        {
            return false;
        }
#endif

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
                ParseOkxAuthStatusJson(&authVal, snap);
            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value balAll = {};
            if (RunOkxReadOnlyJson(job, a, S("account balance-all --json"), &balAll) && Json::IsObject(&balAll))
                ParseOkxBalanceAllJson(&balAll, snap);
            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value posJson = {};
            if (RunOkxReadOnlyJson(job, a, S("account positions --json"), &posJson)) ParseOkxPositionsJson(&posJson, snap);
            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value feeSwapJson = {};
            if (RunOkxReadOnlyJson(job, a, S("account fees --instType SWAP --json"), &feeSwapJson))
                ParseOkxSwapFeesJson(&feeSwapJson, snap);
            if (IsCliSyncCanceled(job))
            {
                SArena_EndScratch(scratch);
                return;
            }

            Json::Value feeSpotJson = {};
            if (RunOkxReadOnlyJson(job, a, S("account fees --instType SPOT --json"), &feeSpotJson))
                ParseOkxSpotFeesJson(&feeSpotJson, snap);

            FinalizeOkxSnapshotStatus(snap);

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
    } // namespace

    void CliInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_cliJob = SArena_Push<CliSyncJob>(permanentArena);
        g_cliJob->Engine = eng;
        g_cliJob->TaskHandle = Tasks::InvalidHandle;
    }

    void CliBeginShutdownCancel()
    {
        if (g_cliJob)
        {
            SAtomicStore(&g_cliJob->CancelRequested, 1);
#if defined(_WIN32)
            TerminateActiveCliJobTree(g_cliJob);
#endif
        }
    }

    void CliFinishShutdown()
    {
        if (g_cliJob && Tasks::IsValid(g_cliJob->TaskHandle))
        {
            Tasks::Cancel(g_cliJob->TaskHandle);
            g_cliJob->TaskHandle = Tasks::InvalidHandle;
        }
    }

    void CliRequestReadOnlySync(EngineState* eng, bool cloneToMirrorOnFinish)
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
            eng->RealOkx.Balances[0] = {{u'U', u'S', u'D', u'T', 0}, 28500.0, 28500.0, 0.0, 28500.0};
            SStr_Copy(eng->RealOkx.Balances[1].Ccy, S("ETH"));
            eng->RealOkx.Balances[1].TotalBal = 3.88;
            eng->RealOkx.Balances[1].AvailBal = 3.88;
            eng->RealOkx.Balances[1].UsdValue = 3.88 * 3640.2;
            SStr_Copy(eng->RealOkx.StatusNote, S("OKX LIVE READ-ONLY // AUTOMATED HARNESS SNAPSHOT [mode: live]"));
            if (cloneToMirrorOnFinish) CloneRealAccountToMirror(eng, 1796894400ull);
            return;
        }

        if (SAtomicCompareExchange(&g_cliJob->InFlight, 0, 1))
        {
            SAtomicStore(&g_cliJob->CancelRequested, 0);
            g_cliJob->Engine = eng;
            g_cliJob->CloneToMirror = cloneToMirrorOnFinish;
            g_cliJob->TaskHandle = Tasks::Submit(CliSyncWorker, CliSyncDone, g_cliJob);
            if (!Tasks::IsValid(g_cliJob->TaskHandle)) SAtomicStore(&g_cliJob->InFlight, 0);
        }
    }

    bool CliIsSyncInFlight()
    {
        return g_cliJob && SAtomicLoad(&g_cliJob->InFlight) != 0;
    }
} // namespace Trade::Bridge::Detail
