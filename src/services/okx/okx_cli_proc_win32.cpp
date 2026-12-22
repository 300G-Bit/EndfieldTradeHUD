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

#include <stdint.h>
#include <string.h>

namespace Trade::Bridge::Detail
{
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

    bool IsCliProcCanceled(const CliProcControl* proc)
    {
        return Tasks::IsCanceled() || (proc && SAtomicLoad(&proc->CancelRequested) != 0);
    }

    void TerminateActiveCliJobTree(CliProcControl* proc)
    {
        if (!proc) return;
#if defined(_WIN32)
        SLockAcquire(&proc->ProcLock);
        if (proc->ActiveJobObj)
            ::TerminateJobObject((HANDLE)proc->ActiveJobObj, 1);
        else if (proc->ActiveProcHandle)
            ::TerminateProcess((HANDLE)proc->ActiveProcHandle, 1);
        SLockRelease(&proc->ProcLock);
#endif
    }

#if defined(_WIN32)
    namespace
    {
        static_assert(sizeof(SChar) == sizeof(wchar_t), "SChar must match wchar_t on Win32");

        bool RegisterOrClearProc(CliProcControl* proc, HANDLE hJob, HANDLE hProcess, bool clear)
        {
            if (!proc) return false;
            SLockAcquire(&proc->ProcLock);
            const bool canceled = !clear && IsCliProcCanceled(proc);
            if (clear)
            {
                if (proc->ActiveJobObj == (void*)hJob) proc->ActiveJobObj = nullptr;
                if (proc->ActiveProcHandle == (void*)hProcess) proc->ActiveProcHandle = nullptr;
            }
            else if (!canceled)
            {
                proc->ActiveJobObj = (void*)hJob;
                proc->ActiveProcHandle = (void*)hProcess;
            }
            SLockRelease(&proc->ProcLock);
            return canceled;
        }

        bool IsRegularFileW(const wchar_t* path)
        {
            const DWORD a = (path && path[0]) ? ::GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
            return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) == 0);
        }

        void TryProbeNpmrcPrefix(SArena* arena, wchar_t* outDir, u32 outCap)
        {
            outDir[0] = L'\0';
            wchar_t npmrcPath[512] = {};
            const DWORD n = ::ExpandEnvironmentStringsW(L"%USERPROFILE%\\.npmrc", npmrcPath, 512);
            if (n == 0 || n >= 512 || !IsRegularFileW(npmrcPath)) return;

            u8* raw = nullptr;
            u64 rawSize = 0;
            if (!FileSystem::ReadEntireFile((const SChar*)npmrcPath, arena, &raw, &rawSize, 32768) || !raw || rawSize == 0) return;

            const char* text = (const char*)raw;
            const u32 len = (u32)rawSize;
            for (u32 i = 0; i < len;)
            {
                const char* nl = (const char*)memchr(text + i, '\n', len - i);
                u32 ls = i, le = nl ? (u32)(nl - text) : len;
                i = nl ? le + 1 : len;
                while (ls < le && (u8)text[ls] <= ' ')
                    ls++;
                if (le - ls < 7 || text[ls] == '#' || text[ls] == ';') continue;
                if (memcmp(text + ls, "prefix", 6) != 0) continue;
                u32 p = ls + 6;
                while (p < le && (text[p] == ' ' || text[p] == '\t'))
                    p++;
                if (p >= le || text[p] != '=') continue;
                p++;
                while (p < le && (text[p] == ' ' || text[p] == '\t' || text[p] == '"'))
                    p++;
                while (le > p && ((u8)text[le - 1] <= ' ' || text[le - 1] == '"'))
                    le--;
                if (le <= p) continue;
                wchar_t rawPrefix[512] = {};
                const int wLen = ::MultiByteToWideChar(CP_UTF8, 0, text + p, (int)(le - p), rawPrefix, 511);
                if (wLen > 0)
                {
                    rawPrefix[wLen] = L'\0';
                    const DWORD expLen = ::ExpandEnvironmentStringsW(rawPrefix, outDir, outCap);
                    if (expLen == 0 || expLen >= outCap) outDir[0] = L'\0';
                }
                return;
            }
        }

        // Dynamic executable discovery: explicit PATH environment variable first (never searching untrusted CWD),
        // then standard Windows %APPDATA%\npm, %LOCALAPPDATA%\pnpm, custom .npmrc prefix, and node version managers.
        bool ResolveOkxExecutable(SChar* outPath, u32 cap, bool* outIsBatch)
        {
            static const wchar_t* const kNames[] = {L"okx.exe", L"okx.cmd", L"okx.bat"};
            static const bool kBatch[] = {false, true, true};
            static const wchar_t kFallbackDirs[] =
                L"%APPDATA%\\npm;%LOCALAPPDATA%\\pnpm;%PNPM_HOME%;%NPM_CONFIG_PREFIX%;%LOCALAPPDATA%\\Yarn\\bin;"
                L"%USERPROFILE%\\.volta\\bin;%USERPROFILE%\\scoop\\shims;%USERPROFILE%\\.bun\\bin;"
                L"%APPDATA%\\fnm\\aliases\\default;%USERPROFILE%\\.fnm\\aliases\\default;%NVM_SYMLINK%;"
                L"%LOCALAPPDATA%\\okx;%USERPROFILE%\\.okx\\bin;%ProgramFiles%\\nodejs";

            SArenaTemp scratch = SArena_BeginScratch();
            const wchar_t* searchPaths[3] = {};
            u32 pathCount = 0;

            const DWORD envNeed = ::GetEnvironmentVariableW(L"PATH", nullptr, 0);
            if (envNeed > 1 && envNeed < 65536)
            {
                wchar_t* envPath = SArena_PushArrayRaw<wchar_t>(scratch.Arena, (size_t)envNeed + 1);
                const DWORD envGot = ::GetEnvironmentVariableW(L"PATH", envPath, envNeed + 1);
                if (envGot > 0 && envGot <= envNeed)
                {
                    envPath[envGot] = L'\0';
                    searchPaths[pathCount++] = envPath;
                }
            }

            wchar_t* expanded = SArena_PushArrayRaw<wchar_t>(scratch.Arena, 2048);
            const DWORD expN = ::ExpandEnvironmentStringsW(kFallbackDirs, expanded, 2048);
            if (expN > 0 && expN < 2048)
            {
                searchPaths[pathCount++] = expanded;
            }

            wchar_t* npmrcPrefix = SArena_PushArrayRaw<wchar_t>(scratch.Arena, 512);
            TryProbeNpmrcPrefix(scratch.Arena, npmrcPrefix, 512);
            if (npmrcPrefix[0]) searchPaths[pathCount++] = npmrcPrefix;

            for (u32 s = 0; s < pathCount; s++)
            {
                for (u32 i = 0; i < 3; i++)
                {
                    wchar_t found[512] = {};
                    const DWORD n = ::SearchPathW(searchPaths[s], kNames[i], nullptr, 512, found, nullptr);
                    if (n > 0 && n < 512 && IsRegularFileW(found) && (u32)n + 1 <= cap)
                    {
                        memcpy(outPath, found, (size_t)(n + 1) * sizeof(SChar));
                        *outIsBatch = kBatch[i];
                        SArena_EndScratch(scratch);
                        return true;
                    }
                }
            }

            SArena_EndScratch(scratch);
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

        u32 FindBalancedJsonEnd(const char* raw, u32 start, u32 limit)
        {
            if (start >= limit || (raw[start] != '{' && raw[start] != '[')) return 0;
            u32 depth = 0;
            bool inString = false;
            for (u32 i = start; i < limit; i++)
            {
                const char ch = raw[i];
                if (inString)
                {
                    if (ch == '\\' && i + 1 < limit)
                    {
                        i++;
                    }
                    else if (ch == '"')
                    {
                        inString = false;
                    }
                    continue;
                }

                if (ch == '"')
                {
                    inString = true;
                }
                else if (ch == '{' || ch == '[')
                {
                    depth++;
                }
                else if (ch == '}' || ch == ']')
                {
                    if (depth == 0) return 0;
                    depth--;
                    if (depth == 0) return i + 1;
                }
            }
            return 0;
        }

        bool TryParseJsonSlice(SArena* arena, const char* utf8, u32 len, Json::Value* outVal)
        {
            if (!len) return false;
            SArenaTemp tmp = SArena_BeginTemp(arena);
            SChar* u16 = SArena_PushArrayRaw<SChar>(arena, (size_t)len + 2);
            const u32 u16Len = SStr_FromUtf8(utf8, len, u16, len + 1);
            u16[u16Len] = u'\0';
            bool ok = false;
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
            while (s < totalRead && (u8)raw[s] <= ' ')
                s++;

            for (u32 pass = 0; pass < 2; pass++)
            {
                for (u32 i = s, n = 0; i < totalRead && n < 24; i++)
                {
                    if (raw[i] != '{' && raw[i] != '[') continue;
                    if (pass == 0 && i > s && raw[i - 1] != '\n' && raw[i - 1] != '\r') continue;
                    n++;

                    const u32 endPos = FindBalancedJsonEnd(raw, i, totalRead);
                    if (endPos > i && TryParseJsonSlice(arena, raw + i, endPos - i, outVal))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        bool DrainPipeNonBlocking(HANDLE pipe, char* buf, u32 cap, u32* ioLen, bool* ioEof)
        {
            bool readAny = false;
            for (u32 chunk = 0; !*ioEof && chunk < 16; chunk++)
            {
                DWORD avail = 0, got = 0;
                if (!::PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr))
                {
                    *ioEof = true;
                    break;
                }
                if (!avail) return readAny;
                char discard[1024];
                const bool space = (*ioLen < cap);
                const DWORD room = space ? (DWORD)(cap - *ioLen) : (DWORD)sizeof(discard);
                if (!::ReadFile(pipe, space ? (buf + *ioLen) : discard, avail < room ? avail : room, &got, nullptr) || !got)
                {
                    *ioEof = true;
                    break;
                }
                if (space) *ioLen += (u32)got;
                readAny = true;
            }
            return readAny;
        }
    } // namespace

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
        {
            SStr_Format(cmdLine, S("\"%s\" %s"), okxPath, subArgs);
        }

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
            bool jobAssigned = false;
            if (hJob)
            {
                if (::AssignProcessToJobObject(hJob, pi.hProcess) != 0)
                {
                    jobAssigned = true;
                }
                else
                {
                    ::CloseHandle(hJob);
                    hJob = nullptr;
                }
            }
            canceled = RegisterOrClearProc(proc, hJob, pi.hProcess, false);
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
                    if (outEof && errEof) break;
                    timedOut = (::GetTickCount64() - t0 >= (ULONGLONG)timeoutMs);
                    if (timedOut) break;
                    if (gOut || gErr) continue;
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
            if (canceled || timedOut)
            {
                if (jobAssigned && hJob)
                    (void)::TerminateJobObject(hJob, 1);
                else
                    (void)::TerminateProcess(pi.hProcess, 1);
            }
            if (pi.hThread) ::CloseHandle(pi.hThread);
            if (!procExited) ::WaitForSingleObject(pi.hProcess, (canceled || timedOut) ? 50u : 2000u);
            ::GetExitCodeProcess(pi.hProcess, &exitCode);
            RegisterOrClearProc(proc, hJob, pi.hProcess, true);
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

    void PlatformOpenUrlInBrowser(const SChar* url)
    {
        if (UI::IsAutomated() || !url || !StartsWithAscii(url, "https://")) return;
#if defined(_WIN32)
        ::ShellExecuteW(nullptr, L"open", (const wchar_t*)url, nullptr, nullptr, SW_SHOWNORMAL);
#endif
    }
} // namespace Trade::Bridge::Detail

namespace Trade::Bridge
{
    bool GetExecutableDirectory(SChar* outDir, u32 cap)
    {
        if (!outDir || cap < 2)
        {
            if (outDir && cap > 0) outDir[0] = u'\0';
            return false;
        }
        outDir[0] = u'\0';
#if defined(_WIN32)
        const DWORD len = ::GetModuleFileNameW(nullptr, (wchar_t*)outDir, (DWORD)cap);
        if (len == 0 || len >= (DWORD)cap)
        {
            outDir[0] = u'\0';
            return false;
        }
        outDir[len] = u'\0';

        u32 slashPos = UINT32_MAX;
        for (u32 i = (u32)len; i > 0; i--)
        {
            const SChar ch = outDir[i - 1];
            if (ch == u'\\' || ch == u'/')
            {
                slashPos = i - 1;
                break;
            }
        }
        if (slashPos == UINT32_MAX)
        {
            outDir[0] = u'\0';
            return false;
        }

        const u32 dirLen = (slashPos == 2 && outDir[1] == u':') ? 3u : (slashPos == 0 ? 1u : slashPos);
        outDir[dirLen] = u'\0';
        return outDir[0] != u'\0';
#else
        return false;
#endif
    }
} // namespace Trade::Bridge
