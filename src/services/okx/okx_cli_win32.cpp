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
#include <shellapi.h>
#endif

#include <string.h>
#include <type_traits>

namespace Trade::Bridge::Detail
{
    namespace
    {
        enum class CliExecStatus : u8
        {
            Ok = 0,
            NotInstalled,
            SpawnFailed,
            Canceled,
            TimedOut,
            NonZeroExit,
            InvalidJson
        };

        struct CliExecResult
        {
            CliExecStatus Status;
            u32 ExitCode;
            SChar ErrorSummary[128];
        };

        struct CliProcControl
        {
            u32 CancelRequested;
#if defined(_WIN32)
            SLock ProcLock;
            HANDLE ActiveJobObj;
#endif
        };

        struct CliSyncJob
        {
            EngineState* Engine;
            u32 InFlight;
            CliProcControl Proc;
            CliExecResult Exec;
            u8 AuthState; // 0=other/logged_in, 1=pending, 2=not_logged_in
            OkxRealSnapshot Result;
            Tasks::Handle TaskHandle;
        };

        struct CliOAuthJob
        {
            EngineState* Engine;
            u32 InFlight;
            CliProcControl Proc;
            OkxSite Site;
            CliExecResult Exec;
            u8 Outcome; // 0=failed, 1=device_code, 2=skipped_api_key, 3=already_logged_in
            SChar Url[256];
            SChar UserCode[32];
            u32 ExpiresSec;
            Tasks::Handle TaskHandle;
        };

        static_assert(std::is_trivially_destructible_v<CliExecResult>, "CliExecResult must remain POD");
        static_assert(std::is_trivially_destructible_v<CliProcControl>, "CliProcControl must remain POD");
        static_assert(std::is_trivially_destructible_v<CliSyncJob>, "CliSyncJob must remain POD");
        static_assert(std::is_trivially_destructible_v<CliOAuthJob>, "CliOAuthJob must remain POD");

        CliSyncJob* g_cliJob = nullptr;
        CliOAuthJob* g_oauthJob = nullptr;

        // Strict compile & runtime read-only guard: blocks any trading/transfer OKX CLI subcommands.
        bool IsStrictlyReadOnlyOkxArgs(const SChar* args)
        {
            static const SChar* const kAllowed[] = {S("auth status --json"),
                                                    S("auth login --manual --site global"),
                                                    S("auth login --manual --site eea"),
                                                    S("auth login --manual --site us"),
                                                    S("auth login --manual --site tr"),
                                                    S("account balance-all --json"),
                                                    S("account positions --json"),
                                                    S("account fees --instType SPOT --json"),
                                                    S("account fees --instType SWAP --json")};
            if (!args || !args[0]) return false;
            for (const SChar* ok : kAllowed)
                if (SStr_CompareIgnoreCaseAscii(args, ok) == 0) return true;
            return false;
        }

        const SChar* OAuthLoginArgsForSite(OkxSite site)
        {
            static const SChar* const kArgs[4] = {S("auth login --manual --site global"), S("auth login --manual --site eea"),
                                                  S("auth login --manual --site us"), S("auth login --manual --site tr")};
            return kArgs[(u32)site < 4 ? (u32)site : 0];
        }

        const SChar* OAuthPendingStatusNote(bool isEn)
        {
            return isEn ? S("AWAITING BROWSER LOGIN // CONFIRM DEVICE CODE THEN CLICK VERIFY & SYNC")
                        : S("等待浏览器授权完成 // 确认验证码后点击「验证并同步」");
        }

        bool IsCliProcCanceled(const CliProcControl* proc)
        {
            return Tasks::IsCanceled() || (proc && SAtomicLoad(&proc->CancelRequested) != 0);
        }

        bool ContainsOkxAuthSpawnError(const SChar* msg)
        {
            const SChar* needle = S("Failed to spawn okx-auth");
            return msg && msg[0] && SStr_ContainsCountedIgnoreCaseAscii(msg, SStr_Length(msg), needle, SStr_Length(needle));
        }

        const SChar* GetJsonStr2(const Json::Value* root, const SChar* const* keys, u32 n)
        {
            const Json::Value* data = (root && Json::IsObject(root)) ? Json::Get(root, S("data")) : nullptr;
            if (!Json::IsObject(data)) data = nullptr;
            for (u32 i = 0; i < n; i++)
            {
                if (const SChar* v = root ? Json::AsString(Json::Get(root, keys[i])) : nullptr; v && v[0]) return v;
                if (const SChar* v = data ? Json::AsString(Json::Get(data, keys[i])) : nullptr; v && v[0]) return v;
            }
            return nullptr;
        }

        const SChar* GetJsonStr1(const Json::Value* root, const SChar* key)
        {
            return GetJsonStr2(root, &key, 1);
        }

        void ExtractOAuthFields(const Json::Value* root, SChar* outUrl, u32 urlCap, SChar* outCode, u32 codeCap, u32* outExp)
        {
            static const SChar* const kUrl[] = {S("verificationUriComplete"), S("verification_uri_complete"), S("verificationUri"),
                                                S("verification_uri"), S("url")};
            static const SChar* const kCode[] = {S("userCode"), S("user_code"), S("code")};
            static const SChar* const kExp[] = {S("expiresIn"), S("expires_in"), S("ttl")};
            if (const SChar* u = GetJsonStr2(root, kUrl, 5)) SStr_Copy(outUrl, urlCap, u);
            if (const SChar* c = GetJsonStr2(root, kCode, 3)) SStr_Copy(outCode, codeCap, c);
            const Json::Value* data = (root && Json::IsObject(root)) ? Json::Get(root, S("data")) : nullptr;
            u64 exp = 0;
            for (u32 i = 0; i < 3 && exp == 0; i++)
                exp = ParseJsonU64Flexible(Json::Get(root, kExp[i]),
                                           Json::IsObject(data) ? ParseJsonU64Flexible(Json::Get(data, kExp[i]), 0) : 0);
            *outExp = exp > 0 ? (u32)exp : 600u;
        }

        void FormatCliFailure(const CliExecResult& exec, u8 authState, bool isEn, SChar* outTitle, u32 titleCap, SChar* outMsg, u32 msgCap)
        {
            static const SChar* const kTbl[6][4] = {
                {S("OKX CLI NOT FOUND"), S("未检测到 OKX CLI"),
                 S("okx CLI not found on PATH. Install @okx_ai/okx-trade-cli or use Read-Only API Key."),
                 S("本机未找到 okx CLI，请安装 @okx_ai/okx-trade-cli，或改用「只读 API Key」。")},
                {S("OKX-AUTH PLUGIN MISSING"), S("缺少 okx-auth 认证组件"),
                 S("okx CLI found, but okx-auth binary is missing. Run 'okx auth install' in terminal."),
                 S("已检测到 okx CLI，但缺少 okx-auth 组件，请在终端运行 okx auth install 后重试。")},
                {S("OKX CLI TIMEOUT"), S("OKX CLI 响应超时"), S("okx CLI timed out. Check network/proxy or use in-app Read-Only API Key."),
                 S("okx CLI 响应超时，请检查网络或代理设置，或改用「只读 API Key」。")},
                {S("OKX CLI LAUNCH FAILED"), S("启动 OKX CLI 失败"),
                 S("Found okx CLI but failed to launch subprocess. Check permissions or use Read-Only API Key."),
                 S("已检测到 okx CLI，但子进程启动失败，请检查权限或改用「只读 API Key」。")},
                {S("OAUTH PENDING"), S("等待浏览器授权"), S("AWAITING BROWSER LOGIN // CONFIRM DEVICE CODE THEN CLICK VERIFY & SYNC"),
                 S("等待浏览器授权完成 // 确认验证码后点击「验证并同步」")},
                {S("OKX ACCOUNT NOTICE"), S("OKX 账户连接提示"),
                 S("OKX CLI NOT LOGGED IN // CLICK START BROWSER LOGIN OR USE READ-ONLY API KEY"),
                 S("OKX CLI 未登录或会话已过期 // 请点击「发起浏览器一键登录」或改用「只读 API Key」")},
            };
            const u32 idx = exec.Status == CliExecStatus::NotInstalled     ? 0u
                            : ContainsOkxAuthSpawnError(exec.ErrorSummary) ? 1u
                            : exec.Status == CliExecStatus::TimedOut       ? 2u
                            : exec.Status == CliExecStatus::SpawnFailed    ? 3u
                            : authState == 1                               ? 4u
                            : authState == 2                               ? 5u
                                                                           : 6u;
            if (idx < 6u)
            {
                SStr_Copy(outTitle, titleCap, kTbl[idx][isEn ? 0 : 1]);
                SStr_Copy(outMsg, msgCap, kTbl[idx][isEn ? 2 : 3]);
                return;
            }
            SStr_Copy(outTitle, titleCap, isEn ? S("OKX CLI CONNECTION FAILED") : S("OKX CLI 连接失败"));
            if (exec.ErrorSummary[0])
                SStr_Copy(outMsg, msgCap, exec.ErrorSummary);
            else
                SStr_Format(outMsg, msgCap,
                            isEn ? S("okx CLI returned unexpected output (exit %u). Run 'okx auth status' to inspect.")
                                 : S("已检测到 okx CLI，但返回异常（退出码 %u），请检查网络或改用「只读 API Key」。"),
                            exec.ExitCode);
        }

#if defined(_WIN32)
        static_assert(sizeof(SChar) == sizeof(wchar_t), "SChar must match wchar_t on Win32");

        void TerminateActiveCliJobTree(CliProcControl* proc)
        {
            if (!proc) return;
            SLockAcquire(&proc->ProcLock);
            if (proc->ActiveJobObj) ::TerminateJobObject(proc->ActiveJobObj, 1);
            SLockRelease(&proc->ProcLock);
        }

        bool RegisterOrClearJob(CliProcControl* proc, HANDLE hJob, bool clear)
        {
            if (!proc) return false;
            SLockAcquire(&proc->ProcLock);
            const bool canceled = !clear && IsCliProcCanceled(proc);
            if (clear && proc->ActiveJobObj == hJob)
                proc->ActiveJobObj = nullptr;
            else if (!clear && !canceled)
                proc->ActiveJobObj = hJob;
            SLockRelease(&proc->ProcLock);
            return canceled;
        }

        bool IsRegularFileW(const wchar_t* path)
        {
            const DWORD a = (path && path[0]) ? ::GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
            return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) == 0);
        }

        // Dynamic executable discovery: PATH first, then common Windows npm/pnpm/yarn/volta/scoop/bun/fnm/nvm/node dirs.
        bool ResolveOkxExecutable(SChar* outPath, u32 cap, bool* outIsBatch)
        {
            static const wchar_t* const kNames[] = {L"okx.exe", L"okx.cmd", L"okx.bat"};
            static const bool kBatch[] = {false, true, true};
            static const wchar_t kFallbackDirs[] =
                L"%APPDATA%\\npm;%LOCALAPPDATA%\\pnpm;%LOCALAPPDATA%\\Yarn\\bin;%USERPROFILE%\\.volta\\bin;"
                L"%USERPROFILE%\\scoop\\shims;%USERPROFILE%\\.bun\\bin;%APPDATA%\\fnm\\aliases\\default;"
                L"%USERPROFILE%\\.fnm\\aliases\\default;%NVM_SYMLINK%;%LOCALAPPDATA%\\okx;%USERPROFILE%\\.okx\\bin;"
                L"%ProgramFiles%\\nodejs;D:\\node.js\\node_global";
            wchar_t expanded[2048] = {};
            const DWORD expN = ::ExpandEnvironmentStringsW(kFallbackDirs, expanded, 2048);
            const u32 passCount = (expN > 0 && expN < 2048) ? 2u : 1u;
            for (u32 s = 0; s < passCount; s++)
            {
                for (u32 i = 0; i < 3; i++)
                {
                    wchar_t found[512] = {};
                    const DWORD n = ::SearchPathW(s == 0 ? nullptr : expanded, kNames[i], nullptr, 512, found, nullptr);
                    if (n > 0 && n < 512 && IsRegularFileW(found) && (u32)n + 1 <= cap)
                    {
                        memcpy(outPath, found, (size_t)(n + 1) * sizeof(SChar));
                        *outIsBatch = kBatch[i];
                        return true;
                    }
                }
            }
            return false;
        }

        void ExtractActionableCliError(const char* errBuf, u32 errLen, const char* outBuf, u32 outLen, SChar* dst, u32 cap)
        {
            dst[0] = u'\0';
            if (cap < 2) return;
            auto pfx = [](const char* s, u32 n, const char* p) { return n >= strlen(p) && memcmp(s, p, strlen(p)) == 0; };
            const char *sel = nullptr, *bufs[2] = {errBuf, outBuf};
            u32 selLen = 0, lens[2] = {errLen, outLen};
            for (u32 b = 0; b < 2 && !sel; b++)
            {
                for (u32 i = 0; bufs[b] && i < lens[b];)
                {
                    const char* nl = (const char*)memchr(bufs[b] + i, '\n', lens[b] - i);
                    u32 ls = i, le = nl ? (u32)(nl - bufs[b]) : lens[b];
                    i = nl ? le + 1 : lens[b];
                    while (ls < le && (u8)bufs[b][ls] <= ' ')
                        ls++;
                    while (le > ls && (u8)bufs[b][le - 1] <= ' ')
                        le--;
                    const u32 ll = le - ls;
                    const char* ln = bufs[b] + ls;
                    if (!ll || pfx(ln, ll, "(node:") || pfx(ln, ll, "(Use `node ") || pfx(ln, ll, "Version:") || pfx(ln, ll, "at "))
                        continue;
                    const bool isErr = pfx(ln, ll, "Error:") || pfx(ln, ll, "error:");
                    if (isErr || (!sel && !pfx(ln, ll, "Code:")))
                    {
                        sel = ln;
                        selLen = ll;
                        if (isErr) break;
                    }
                }
            }
            if (!sel || !selLen) return;

            char clean[256] = {};
            u32 out = 0;
            for (u32 i = 0; i < selLen && out + 1 < (cap < 256u ? cap : 256u); i++)
            {
                const u8 ch = (u8)sel[i];
                if (ch == 0x1B && i + 1 < selLen && sel[i + 1] == '[')
                {
                    i++;
                    while (++i < selLen && ((u8)sel[i] < 0x40 || (u8)sel[i] > 0x7E))
                        continue;
                    continue;
                }
                clean[out++] = ch < 0x20 ? ' ' : (char)ch;
            }
            if (!out) return;
            int wLen = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, clean, (int)out, (wchar_t*)dst, (int)(cap - 1));
            if (wLen <= 0) wLen = ::MultiByteToWideChar(CP_ACP, 0, clean, (int)out, (wchar_t*)dst, (int)(cap - 1));
            dst[wLen > 0 ? (u32)wLen : 0u] = u'\0';
        }

        bool TryParseJsonSlice(SArena* arena, const char* utf8, u32 len, Json::Value* outVal)
        {
            if (!len) return false;
            SArenaTemp tmp = SArena_BeginTemp(arena);
            SChar* u16 = SArena_PushArrayRaw<SChar>(arena, (size_t)len + 2);
            const u32 u16Len = SStr_FromUtf8(utf8, len, u16, len + 2);
            bool ok = false;
            if (u16Len) u16[u16Len] = u'\0';
            Json::Value parsed = u16Len ? Json::Parse(arena, u16, u16Len, &ok) : Json::MakeNull();
            if (ok && (Json::IsObject(&parsed) || Json::IsArray(&parsed)))
            {
                *outVal = parsed;
                return true;
            }
            SArena_EndTemp(tmp);
            return false;
        }

        bool TryParseJsonFromOutput(SArena* arena, const char* raw, u32 totalRead, Json::Value* outVal)
        {
            if (!raw || !totalRead) return false;
            u32 s = (totalRead >= 3 && (u8)raw[0] == 0xEF && (u8)raw[1] == 0xBB && (u8)raw[2] == 0xBF) ? 3u : 0u;
            u32 te = totalRead;
            while (s < te && (u8)raw[s] <= ' ')
                s++;
            while (te > s && raw[te - 1] != '}' && raw[te - 1] != ']')
                te--;
            for (u32 pass = 0; pass < 2; pass++)
            {
                for (u32 i = s, n = 0; i < te && n < 16; i++)
                {
                    if (raw[i] != '{' && raw[i] != '[') continue;
                    if (pass == 0 && i > s && raw[i - 1] != '\n' && raw[i - 1] != '\r') continue;
                    n++;
                    if (TryParseJsonSlice(arena, raw + i, te - i, outVal)) return true;
                    const char* nl = (const char*)memchr(raw + i, '\n', te - i);
                    if (nl && TryParseJsonSlice(arena, raw + i, (u32)(nl - (raw + i)), outVal)) return true;
                }
            }
            return false;
        }

        bool DrainPipeNonBlocking(HANDLE pipe, char* buf, u32 cap, u32* ioLen, bool* ioEof)
        {
            bool readAny = false;
            for (DWORD avail = 0, got = 0; !*ioEof;)
            {
                if (!::PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr)) break;
                if (!avail) return readAny;
                char discard[1024];
                const bool space = (*ioLen < cap);
                const DWORD room = space ? (DWORD)(cap - *ioLen) : (DWORD)sizeof(discard);
                if (!::ReadFile(pipe, space ? (buf + *ioLen) : discard, avail < room ? avail : room, &got, nullptr) || !got) break;
                if (space) *ioLen += (u32)got;
                readAny = true;
            }
            *ioEof = true;
            return readAny;
        }

        bool RunOkxReadOnlyJson(CliProcControl* proc, SArena* arena, const SChar* subArgs, Json::Value* outVal, CliExecResult* outExec,
                                u32 timeoutMs)
        {
            if (!outExec) return false;
            CliExecResult& ex = *outExec;
            ex = {};
            auto fail = [&](CliExecStatus st)
            {
                ex.Status = st;
                return false;
            };
            if (IsCliProcCanceled(proc)) return fail(CliExecStatus::Canceled);
            if (!IsStrictlyReadOnlyOkxArgs(subArgs)) return fail(CliExecStatus::SpawnFailed);

            SChar okxPath[512] = {};
            bool isBatch = true;
            if (!ResolveOkxExecutable(okxPath, 512, &isBatch)) return fail(CliExecStatus::NotInstalled);

            wchar_t comSpec[512] = {};
            const wchar_t* appName = (const wchar_t*)okxPath;
            SChar cmdLine[768] = {};
            if (isBatch)
            {
                static const wchar_t kDefaultCmd[] = L"C:\\Windows\\System32\\cmd.exe";
                const DWORD n = ::GetEnvironmentVariableW(L"ComSpec", comSpec, 512);
                appName = (n > 0 && n < 512 && IsRegularFileW(comSpec)) ? comSpec : kDefaultCmd;
                SStr_Format(cmdLine, S("cmd.exe /d /s /c \"\"%s\" %s\""), okxPath, subArgs);
            }
            else
                SStr_Format(cmdLine, S("\"%s\" %s"), okxPath, subArgs);

            SECURITY_ATTRIBUTES sa = {};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;
            HANDLE outR = nullptr, outW = nullptr, errR = nullptr, errW = nullptr;
            if (!::CreatePipe(&outR, &outW, &sa, 0) || !::CreatePipe(&errR, &errW, &sa, 0))
            {
                if (outR) ::CloseHandle(outR);
                if (outW) ::CloseHandle(outW);
                return fail(CliExecStatus::SpawnFailed);
            }
            ::SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
            ::SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
            HANDLE nulIn =
                ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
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
            si.hStdOutput = outW;
            si.hStdError = errW;
            si.hStdInput = (nulIn != INVALID_HANDLE_VALUE) ? nulIn : ::GetStdHandle(STD_INPUT_HANDLE);

            PROCESS_INFORMATION pi = {};
            const BOOL launched = ::CreateProcessW(appName, (wchar_t*)cmdLine, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                                                   nullptr, nullptr, &si, &pi);
            ::CloseHandle(outW);
            ::CloseHandle(errW);
            if (nulIn != INVALID_HANDLE_VALUE) ::CloseHandle(nulIn);

            bool canceled = false, timedOut = false, procExited = false;
            DWORD exitCode = 1;
            constexpr u32 maxOut = 512 * 1024, maxErr = 32 * 1024;
            char *outBuf = nullptr, *errBuf = nullptr;
            u32 outLen = 0, errLen = 0;
            if (launched)
            {
                if (hJob) ::AssignProcessToJobObject(hJob, pi.hProcess);
                canceled = RegisterOrClearJob(proc, hJob, false);
                outBuf = SArena_PushArrayRaw<char>(arena, maxOut + 1);
                errBuf = SArena_PushArrayRaw<char>(arena, maxErr + 1);
                if (!canceled)
                {
                    ::ResumeThread(pi.hThread);
                    ::CloseHandle(pi.hThread);
                    pi.hThread = nullptr;
                    bool outEof = false, errEof = false;
                    const ULONGLONG t0 = ::GetTickCount64();
                    ULONGLONG tExit = 0;
                    while (!IsCliProcCanceled(proc))
                    {
                        const bool gOut = DrainPipeNonBlocking(outR, outBuf, maxOut, &outLen, &outEof);
                        const bool gErr = DrainPipeNonBlocking(errR, errBuf, maxErr, &errLen, &errEof);
                        if (gOut || gErr) continue;
                        if (outEof && errEof) break;
                        if (!procExited && ::WaitForSingleObject(pi.hProcess, 15u) == WAIT_OBJECT_0)
                        {
                            procExited = true;
                            tExit = ::GetTickCount64();
                            continue;
                        }
                        if (procExited && ::GetTickCount64() - tExit >= 150u) break;
                        if (procExited) ::Sleep(10u);
                        timedOut = (::GetTickCount64() - t0 >= (ULONGLONG)timeoutMs);
                        if (timedOut) break;
                    }
                    canceled = IsCliProcCanceled(proc);
                }
                if (canceled || timedOut) (void)(hJob ? ::TerminateJobObject(hJob, 1) : ::TerminateProcess(pi.hProcess, 1));
                if (pi.hThread) ::CloseHandle(pi.hThread);
                if (!procExited) ::WaitForSingleObject(pi.hProcess, (canceled || timedOut) ? 50u : 2000u);
                ::GetExitCodeProcess(pi.hProcess, &exitCode);
                RegisterOrClearJob(proc, hJob, true);
                ::CloseHandle(pi.hProcess);
            }
            if (hJob) ::CloseHandle(hJob);
            ::CloseHandle(outR);
            ::CloseHandle(errR);

            ex.ExitCode = (u32)exitCode;
            if (!launched) return fail(CliExecStatus::SpawnFailed);
            if (canceled || timedOut) return fail(canceled ? CliExecStatus::Canceled : CliExecStatus::TimedOut);
            const bool parsed = TryParseJsonFromOutput(arena, outBuf, outLen, outVal);
            ex.Status =
                (parsed && exitCode == 0) ? CliExecStatus::Ok : (exitCode != 0 ? CliExecStatus::NonZeroExit : CliExecStatus::InvalidJson);
            if (!parsed || exitCode != 0) ExtractActionableCliError(errBuf, errLen, outBuf, outLen, ex.ErrorSummary, 128);
            return parsed;
        }
#else
        bool RunOkxReadOnlyJson(CliProcControl*, SArena*, const SChar*, Json::Value*, CliExecResult* outExec, u32)
        {
            if (outExec)
            {
                *outExec = {};
                outExec->Status = CliExecStatus::NotInstalled;
                outExec->ExitCode = 1;
            }
            return false;
        }
#endif

        void CliSyncWorker(void* ctx)
        {
            CliSyncJob* job = (CliSyncJob*)ctx;
            job->Exec = {};
            job->AuthState = 0;
            SArenaTemp scratch = SArena_BeginScratch();
            SArena* a = scratch.Arena;
            OkxRealSnapshot* snap = SArena_Push<OkxRealSnapshot>(a);
            snap->SpotMakerFee = 0.0008;
            snap->SpotTakerFee = 0.0010;
            snap->SwapMakerFee = 0.0002;
            snap->SwapTakerFee = 0.0005;

            Json::Value v = {};
            CliExecResult ex = {};
            bool stopEarly = false;
            if (RunOkxReadOnlyJson(&job->Proc, a, S("auth status --json"), &v, &ex, 12000u) && Json::IsObject(&v))
            {
                ParseOkxAuthStatusJson(&v, snap);
                const SChar* st = GetJsonStr1(&v, S("status"));
                if (st && SStr_CompareIgnoreCaseAscii(st, S("pending")) == 0)
                {
                    job->AuthState = 1;
                    ExtractOAuthFields(&v, snap->OAuthUrl, 256, snap->OAuthCode, 32, &snap->OAuthExpiresSec);
                    if (snap->OAuthUrl[0] || snap->OAuthCode[0]) snap->OAuthLoginPending = true;
                }
                else if (st && SStr_CompareIgnoreCaseAscii(st, S("not_logged_in")) == 0)
                    job->AuthState = 2;
            }
            else
            {
                job->Exec = ex;
                stopEarly = (ex.Status == CliExecStatus::Canceled || ex.Status == CliExecStatus::NotInstalled);
            }

            if (!stopEarly && !IsCliProcCanceled(&job->Proc))
            {
                if (RunOkxReadOnlyJson(&job->Proc, a, S("account balance-all --json"), &v, &ex, 15000u) && Json::IsObject(&v) &&
                    ex.ExitCode == 0 && !Json::Get(&v, S("error")))
                {
                    ParseOkxBalanceAllJson(&v, snap);
                    job->Exec.Status = CliExecStatus::Ok;
                }
                else if (ex.Status == CliExecStatus::NotInstalled || job->Exec.Status == CliExecStatus::Ok)
                    job->Exec = ex;
                else if (!job->Exec.ErrorSummary[0] && ex.ErrorSummary[0])
                    SStr_Copy(job->Exec.ErrorSummary, ex.ErrorSummary);
            }

            if (!stopEarly && (snap->Synced || snap->CliLoggedIn) && !IsCliProcCanceled(&job->Proc))
            {
                if (RunOkxReadOnlyJson(&job->Proc, a, S("account positions --json"), &v, &ex, 15000u) && ex.ExitCode == 0)
                    ParseOkxPositionsJson(&v, snap);
                if (!IsCliProcCanceled(&job->Proc) &&
                    RunOkxReadOnlyJson(&job->Proc, a, S("account fees --instType SWAP --json"), &v, &ex, 15000u) && ex.ExitCode == 0)
                    ParseOkxSwapFeesJson(&v, snap);
                if (!IsCliProcCanceled(&job->Proc) &&
                    RunOkxReadOnlyJson(&job->Proc, a, S("account fees --instType SPOT --json"), &v, &ex, 15000u) && ex.ExitCode == 0)
                    ParseOkxSpotFeesJson(&v, snap);
            }

            FinalizeOkxSnapshotStatus(snap);
            if (!IsCliProcCanceled(&job->Proc)) job->Result = *snap;
            SArena_EndScratch(scratch);
        }

        void CliSyncDone(void* ctx)
        {
            CliSyncJob* job = (CliSyncJob*)ctx;
            if (!IsCliProcCanceled(&job->Proc) && job->Exec.Status != CliExecStatus::Canceled)
            {
                EngineState* eng = job->Engine;
                OkxRealSnapshot& rx = eng->RealOkx;
                const bool isEn = (eng->Language == UiLang::EnUS);
                job->Result.HasSavedApiCreds = rx.HasSavedApiCreds;
                SStr_Copy(job->Result.ApiKeyHint, rx.ApiKeyHint);
                if (!job->Result.Synced && job->AuthState != 2 && (job->AuthState == 1 || rx.OAuthLoginPending))
                {
                    job->Result.OAuthLoginPending = true;
                    if (!job->Result.OAuthUrl[0]) SStr_Copy(job->Result.OAuthUrl, rx.OAuthUrl);
                    if (!job->Result.OAuthCode[0]) SStr_Copy(job->Result.OAuthCode, rx.OAuthCode);
                    if (!job->Result.OAuthExpiresSec) job->Result.OAuthExpiresSec = rx.OAuthExpiresSec;
                }
                else
                    job->Result.OAuthLoginPending = false;
                rx = job->Result;
                rx.LastSyncEpochSec = UI::GetFrameTimeUs() / 1000000ull;
                eng->PendingToastKind = rx.Synced ? 2 : 3;
                if (rx.Synced)
                    SStr_Copy(eng->LastToastTitle, isEn ? S("OKX ACCOUNT CONNECTED") : S("OKX 账户已连接"));
                else
                    FormatCliFailure(job->Exec, job->AuthState, isEn, eng->LastToastTitle, 80, rx.StatusNote, 160);
                SStr_Copy(eng->LastToastMsg, rx.StatusNote);
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }
            job->TaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&job->InFlight, 0);
        }

        void CliOAuthWorker(void* ctx)
        {
            CliOAuthJob* ojob = (CliOAuthJob*)ctx;
            ojob->Exec = {};
            ojob->Outcome = 0;
            ojob->Url[0] = u'\0';
            ojob->UserCode[0] = u'\0';
            ojob->ExpiresSec = 0;

            SArenaTemp scratch = SArena_BeginScratch();
            Json::Value resp = {};
            if (RunOkxReadOnlyJson(&ojob->Proc, scratch.Arena, OAuthLoginArgsForSite(ojob->Site), &resp, &ojob->Exec, 15000u) &&
                Json::IsObject(&resp))
            {
                static const SChar* const kMsg[] = {S("message"), S("error"), S("msg")};
                const SChar *st = GetJsonStr1(&resp, S("status")), *rsn = GetJsonStr1(&resp, S("reason"));
                if (st && SStr_CompareIgnoreCaseAscii(st, S("skipped")) == 0 && rsn &&
                    SStr_CompareIgnoreCaseAscii(rsn, S("api_key_configured")) == 0)
                    ojob->Outcome = 2;
                else if (st && (SStr_CompareIgnoreCaseAscii(st, S("logged_in")) == 0 ||
                                SStr_CompareIgnoreCaseAscii(st, S("already_logged_in")) == 0))
                    ojob->Outcome = 3;
                else
                {
                    ExtractOAuthFields(&resp, ojob->Url, 256, ojob->UserCode, 32, &ojob->ExpiresSec);
                    if (ojob->Url[0])
                        ojob->Outcome = 1;
                    else if (const SChar* msg = GetJsonStr2(&resp, kMsg, 3))
                        SStr_Copy(ojob->Exec.ErrorSummary, msg);
                }
            }
            SArena_EndScratch(scratch);
        }

        void CliOAuthDone(void* ctx)
        {
            CliOAuthJob* ojob = (CliOAuthJob*)ctx;
            if (!IsCliProcCanceled(&ojob->Proc) && ojob->Exec.Status != CliExecStatus::Canceled)
            {
                EngineState* eng = ojob->Engine;
                OkxRealSnapshot& rx = eng->RealOkx;
                const bool isEn = (eng->Language == UiLang::EnUS);
                if (ojob->Outcome == 2 || ojob->Outcome == 3)
                {
                    const bool isApi = (ojob->Outcome == 2);
                    rx.OAuthLoginPending = false;
                    eng->PendingToastKind = 1;
                    SStr_Copy(eng->LastToastTitle, isApi ? (isEn ? S("OKX CLI USING API KEY") : S("OKX CLI 已配置 API Key"))
                                                         : (isEn ? S("OKX CLI ALREADY LOGGED IN") : S("OKX CLI 已处于登录状态")));
                    SStr_Copy(eng->LastToastMsg, isApi ? (isEn ? S("Local ~/.okx already uses API key; syncing account directly.")
                                                               : S("本机 ~/.okx 已配置 API Key，正在直接同步账户。"))
                                                       : (isEn ? S("Existing OKX CLI OAuth session is active; syncing account now.")
                                                               : S("本机 OKX CLI 会话已有效，正在直接同步账户。")));
                    CliRequestReadOnlySync(eng);
                }
                else if (ojob->Outcome == 1 && ojob->Url[0])
                {
                    rx.OAuthLoginPending = true;
                    rx.OAuthExpiresSec = ojob->ExpiresSec;
                    SStr_Copy(rx.OAuthUrl, ojob->Url);
                    SStr_Copy(rx.OAuthCode, ojob->UserCode);
                    SStr_Copy(rx.StatusNote, OAuthPendingStatusNote(isEn));
                    PlatformOpenUrlInBrowser(ojob->Url);
                    eng->PendingToastKind = 2;
                    SStr_Copy(eng->LastToastTitle, isEn ? S("BROWSER LOGIN OPENED") : S("已打开 OKX 浏览器授权"));
                    if (ojob->UserCode[0])
                        SStr_Format(eng->LastToastMsg,
                                    isEn ? S("Confirm code %s in browser, then click Verify & Sync.")
                                         : S("请在浏览器确认验证码 %s，授权完成后点击「验证并同步」。"),
                                    ojob->UserCode);
                    else
                        SStr_Copy(eng->LastToastMsg, isEn ? S("Complete authorization in browser, then click Verify & Sync.")
                                                          : S("请在浏览器中完成授权，完成后点击「验证并同步」。"));
                }
                else
                {
                    rx.OAuthLoginPending = false;
                    eng->PendingToastKind = 3;
                    FormatCliFailure(ojob->Exec, 0, isEn, eng->LastToastTitle, 80, eng->LastToastMsg, 180);
                    if (!rx.Synced) SStr_Copy(rx.StatusNote, eng->LastToastMsg);
                }
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }
            ojob->TaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&ojob->InFlight, 0);
        }
    } // namespace

    void CliInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_cliJob = SArena_Push<CliSyncJob>(permanentArena);
        g_cliJob->Engine = eng;
        g_cliJob->TaskHandle = Tasks::InvalidHandle;
        g_oauthJob = SArena_Push<CliOAuthJob>(permanentArena);
        g_oauthJob->Engine = eng;
        g_oauthJob->TaskHandle = Tasks::InvalidHandle;
    }

    void CliBeginShutdownCancel()
    {
        if (g_oauthJob) SAtomicStore(&g_oauthJob->Proc.CancelRequested, 1);
        if (g_cliJob) SAtomicStore(&g_cliJob->Proc.CancelRequested, 1);
#if defined(_WIN32)
        if (g_oauthJob) TerminateActiveCliJobTree(&g_oauthJob->Proc);
        if (g_cliJob) TerminateActiveCliJobTree(&g_cliJob->Proc);
#endif
    }

    void CliFinishShutdown()
    {
        if (g_oauthJob && Tasks::IsValid(g_oauthJob->TaskHandle))
        {
            Tasks::Cancel(g_oauthJob->TaskHandle);
            g_oauthJob->TaskHandle = Tasks::InvalidHandle;
        }
        if (g_cliJob && Tasks::IsValid(g_cliJob->TaskHandle))
        {
            Tasks::Cancel(g_cliJob->TaskHandle);
            g_cliJob->TaskHandle = Tasks::InvalidHandle;
        }
    }

    void CliRequestReadOnlySync(EngineState* eng)
    {
        if (!g_cliJob) return;
        if (UI::IsAutomated())
        {
            OkxRealSnapshot& rx = eng->RealOkx;
            rx.CliLoggedIn = rx.Synced = true;
            rx.TotalValuationUsdt = 42650.0;
            rx.TradingEquityUsdt = 32650.0;
            rx.FundingTotalUsdt = 10000.0;
            rx.BalanceCount = 2;
            rx.Balances[0] = {{u'U', u'S', u'D', u'T', 0}, 28500.0, 28500.0, 0.0, 28500.0};
            rx.Balances[1] = {{u'E', u'T', u'H', 0}, 3.88, 3.88, 0.0, 3.88 * 3640.2};
            SStr_Copy(rx.StatusNote, eng->Language == UiLang::EnUS ? S("OKX CONNECTED (READ-ONLY) // AUTOMATED HARNESS SNAPSHOT")
                                                                   : S("OKX 已连接（只读） // 自动化测试快照"));
            return;
        }
        if (SAtomicCompareExchange(&g_cliJob->InFlight, 0, 1))
        {
            SAtomicStore(&g_cliJob->Proc.CancelRequested, 0);
            g_cliJob->Engine = eng;
            g_cliJob->TaskHandle = Tasks::Submit(CliSyncWorker, CliSyncDone, g_cliJob);
            if (!Tasks::IsValid(g_cliJob->TaskHandle)) SAtomicStore(&g_cliJob->InFlight, 0);
        }
    }

    bool CliIsSyncInFlight()
    {
        return g_cliJob && SAtomicLoad(&g_cliJob->InFlight) != 0;
    }

    void CliStartOAuthLogin(EngineState* eng, OkxSite site)
    {
        if (!g_oauthJob || !eng) return;
        if (UI::IsAutomated())
        {
            eng->RealOkx.OAuthLoginPending = true;
            SStr_Copy(eng->RealOkx.OAuthUrl, S("https://www.okx.com/account/oauth/verify"));
            SStr_Copy(eng->RealOkx.OAuthCode, S("EFHD-8421"));
            eng->RealOkx.OAuthExpiresSec = 600;
            SStr_Copy(eng->RealOkx.StatusNote, OAuthPendingStatusNote(eng->Language == UiLang::EnUS));
            return;
        }
        if (SAtomicCompareExchange(&g_oauthJob->InFlight, 0, 1))
        {
            SAtomicStore(&g_oauthJob->Proc.CancelRequested, 0);
            g_oauthJob->Engine = eng;
            g_oauthJob->Site = site;
            g_oauthJob->TaskHandle = Tasks::Submit(CliOAuthWorker, CliOAuthDone, g_oauthJob);
            if (!Tasks::IsValid(g_oauthJob->TaskHandle)) SAtomicStore(&g_oauthJob->InFlight, 0);
        }
    }

    bool CliIsOAuthInFlight()
    {
        return g_oauthJob && SAtomicLoad(&g_oauthJob->InFlight) != 0;
    }

    void PlatformOpenUrlInBrowser(const SChar* url)
    {
        if (UI::IsAutomated() || !url || !StartsWithAscii(url, "https://")) return;
#if defined(_WIN32)
        ::ShellExecuteW(nullptr, L"open", (const wchar_t*)url, nullptr, nullptr, SW_SHOWNORMAL);
#endif
    }
} // namespace Trade::Bridge::Detail
