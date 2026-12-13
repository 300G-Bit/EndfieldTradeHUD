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
#include <winhttp.h>
#include <bcrypt.h>
#include <wincrypt.h>
#endif

#include <stdio.h>
#include <string.h>
#include <type_traits>

namespace Trade::Bridge::Detail
{
    namespace
    {
        struct ApiCredentials
        {
            char ApiKey[128];
            char SecretKey[128];
            char Passphrase[128];
            bool Valid;
        };

        struct ApiSyncJob
        {
            EngineState* Engine;
            u32 InFlight;
            u32 CancelRequested;
            OkxSite Site;
            SChar AppDataDir[FileSystem::MaxPathLength];
#if defined(_WIN32)
            SLock HttpLock;
            HINTERNET ActiveSession;
#endif
            OkxRealSnapshot Result;
            SChar ErrorDetail[128];
            Tasks::Handle TaskHandle;
        };

        static_assert(std::is_trivially_destructible_v<ApiCredentials>, "ApiCredentials must remain POD");
        static_assert(std::is_trivially_destructible_v<ApiSyncJob>, "ApiSyncJob must remain POD");

        ApiSyncJob* g_apiJob = nullptr;

        // Hard safety invariant: strictly read-only GET paths ONLY (zero trade/order/transfer endpoints).
        bool IsStrictlyReadOnlyApiPath(const char* path)
        {
            if (!path || !path[0]) return false;
            return strcmp(path, "/api/v5/asset/asset-valuation?ccy=USDT") == 0 || strcmp(path, "/api/v5/account/balance") == 0 ||
                   strcmp(path, "/api/v5/asset/balances") == 0 || strcmp(path, "/api/v5/account/positions") == 0 ||
                   strcmp(path, "/api/v5/account/trade-fee?instType=SWAP") == 0 ||
                   strcmp(path, "/api/v5/account/trade-fee?instType=SPOT") == 0;
        }

        const wchar_t* OkxSiteHostW(OkxSite site)
        {
            switch (site)
            {
            case OkxSite::Eea:
                return L"my.okx.com";
            case OkxSite::Us:
                return L"app.okx.com";
            case OkxSite::Tr:
                return L"tr.okx.com";
            case OkxSite::Global:
            default:
                return L"www.okx.com";
            }
        }

        void BuildMaskedKeyHint(const char* apiKey, SChar* outHint, u32 cap)
        {
            if (!outHint || cap == 0) return;
            outHint[0] = u'\0';
            if (!apiKey || !apiKey[0]) return;
            const u32 len = (u32)strlen(apiKey);
            char masked[28] = {};
            if (len <= 8)
            {
                snprintf(masked, sizeof(masked), "****%s", len > 2 ? apiKey + (len - 2) : "");
            }
            else
            {
                snprintf(masked, sizeof(masked), "%.4s****%.4s", apiKey, apiKey + (len - 4));
            }
            SStr_FromUtf8(masked, (u32)strlen(masked), outHint, cap);
        }

        void BuildCredFilePath(const SChar* appDataDir, SChar* outPath, u32 cap)
        {
            if (!outPath || cap == 0) return;
            outPath[0] = u'\0';
            if (!appDataDir || !appDataDir[0]) return;
            FileSystem::JoinPath(appDataDir, S("okx_api_cred.bin"), outPath, cap);
        }

        bool TrimAndCopyAscii(const SChar* src, char* dst, u32 cap)
        {
            if (!dst || cap == 0) return false;
            dst[0] = '\0';
            if (!src) return false;

            u32 start = 0;
            while (src[start] == u' ' || src[start] == u'\t' || src[start] == u'\r' || src[start] == u'\n')
                start++;
            u32 end = SStr_Length(src);
            while (end > start && (src[end - 1] == u' ' || src[end - 1] == u'\t' || src[end - 1] == u'\r' || src[end - 1] == u'\n'))
                end--;

            u32 outLen = 0;
            for (u32 i = start; i < end && outLen + 1 < cap; i++)
            {
                const SChar ch = src[i];
                if (ch < 32 || ch >= 127) return false;
                dst[outLen++] = (char)ch;
            }
            dst[outLen] = '\0';
            return outLen > 0;
        }

        bool IsApiSyncCanceled(const ApiSyncJob* job)
        {
            return Tasks::IsCanceled() || (job && SAtomicLoad(&job->CancelRequested) != 0);
        }

#if defined(_WIN32)
        bool ProtectAndWriteCreds(const SChar* credPath, const ApiCredentials& creds)
        {
            if (!credPath || !credPath[0] || !creds.Valid) return false;

            char plain[512] = {};
            const int n = snprintf(plain, sizeof(plain), "v1\n%s\n%s\n%s", creds.ApiKey, creds.SecretKey, creds.Passphrase);
            if (n <= 0 || n >= (int)sizeof(plain))
            {
                ::SecureZeroMemory(plain, sizeof(plain));
                return false;
            }

            DATA_BLOB inBlob = {};
            inBlob.pbData = (BYTE*)plain;
            inBlob.cbData = (DWORD)n;

            DATA_BLOB outBlob = {};
            const BOOL ok =
                ::CryptProtectData(&inBlob, L"EndfieldTradeHUD_OKX_RO", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
            ::SecureZeroMemory(plain, sizeof(plain));
            if (!ok || !outBlob.pbData || outBlob.cbData == 0) return false;

            const bool written = FileSystem::WriteEntireFileAtomic(credPath, outBlob.pbData, outBlob.cbData);
            ::LocalFree(outBlob.pbData);
            return written;
        }

        bool ReadAndUnprotectCreds(const SChar* credPath, ApiCredentials* outCreds)
        {
            if (!outCreds) return false;
            ::SecureZeroMemory(outCreds, sizeof(ApiCredentials));
            if (!credPath || !credPath[0] || !FileSystem::Exists(credPath)) return false;

            SArenaTemp scratch = SArena_BeginScratch();
            u8* cipher = nullptr;
            u64 cipherSize = 0;
            if (!FileSystem::ReadEntireFile(credPath, scratch.Arena, &cipher, &cipherSize, 65536) || !cipher || cipherSize == 0)
            {
                SArena_EndScratch(scratch);
                return false;
            }

            DATA_BLOB inBlob = {};
            inBlob.pbData = cipher;
            inBlob.cbData = (DWORD)cipherSize;

            DATA_BLOB outBlob = {};
            const BOOL ok = ::CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
            SArena_EndScratch(scratch);
            if (!ok || !outBlob.pbData || outBlob.cbData == 0) return false;

            char plain[512] = {};
            const u32 copyLen = outBlob.cbData < (DWORD)(sizeof(plain) - 1) ? (u32)outBlob.cbData : (u32)(sizeof(plain) - 1);
            memcpy(plain, outBlob.pbData, copyLen);
            plain[copyLen] = '\0';
            ::SecureZeroMemory(outBlob.pbData, outBlob.cbData);
            ::LocalFree(outBlob.pbData);

            // Parse "v1\n<key>\n<secret>\n<passphrase>"
            char* p1 = strchr(plain, '\n');
            char* p2 = p1 ? strchr(p1 + 1, '\n') : nullptr;
            char* p3 = p2 ? strchr(p2 + 1, '\n') : nullptr;
            bool parsed = false;
            if (p1 && p2 && p3 && (p1 - plain) == 2 && plain[0] == 'v' && plain[1] == '1')
            {
                *p1 = '\0';
                *p2 = '\0';
                *p3 = '\0';
                const char* key = p1 + 1;
                const char* sec = p2 + 1;
                const char* pass = p3 + 1;
                if (key[0] && sec[0] && pass[0])
                {
                    snprintf(outCreds->ApiKey, sizeof(outCreds->ApiKey), "%s", key);
                    snprintf(outCreds->SecretKey, sizeof(outCreds->SecretKey), "%s", sec);
                    snprintf(outCreds->Passphrase, sizeof(outCreds->Passphrase), "%s", pass);
                    outCreds->Valid = true;
                    parsed = true;
                }
            }

            ::SecureZeroMemory(plain, sizeof(plain));
            return parsed;
        }

        bool ComputeOkxHmacBase64(const char* secret, const char* prehash, char* outB64, u32 outCap)
        {
            if (!secret || !prehash || !outB64 || outCap < 48) return false;
            outB64[0] = '\0';

            BCRYPT_ALG_HANDLE hAlg = nullptr;
            BCRYPT_HASH_HANDLE hHash = nullptr;
            BYTE digest[32] = {};
            bool ok = false;

            if (::BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) == 0)
            {
                if (::BCryptCreateHash(hAlg, &hHash, nullptr, 0, (PUCHAR)secret, (ULONG)strlen(secret), 0) == 0)
                {
                    if (::BCryptHashData(hHash, (PUCHAR)prehash, (ULONG)strlen(prehash), 0) == 0 &&
                        ::BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0)
                    {
                        DWORD b64Len = (DWORD)outCap;
                        if (::CryptBinaryToStringA(digest, sizeof(digest), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, outB64, &b64Len))
                        {
                            ok = true;
                        }
                    }
                    ::BCryptDestroyHash(hHash);
                }
                ::BCryptCloseAlgorithmProvider(hAlg, 0);
            }

            ::SecureZeroMemory(digest, sizeof(digest));
            return ok;
        }

        bool RunOkxSignedGetJson(ApiSyncJob* job, HINTERNET hConnect, SArena* arena, const ApiCredentials& creds, const char* pathAscii,
                                 Json::Value* outRoot, SChar* outErrMsg, u32 errCap)
        {
            if (IsApiSyncCanceled(job) || !hConnect || !IsStrictlyReadOnlyApiPath(pathAscii)) return false;

            SYSTEMTIME st = {};
            ::GetSystemTime(&st);
            char tsAscii[40] = {};
            snprintf(tsAscii, sizeof(tsAscii), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", (unsigned)st.wYear, (unsigned)st.wMonth,
                     (unsigned)st.wDay, (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond, (unsigned)st.wMilliseconds);

            char prehash[256] = {};
            snprintf(prehash, sizeof(prehash), "%sGET%s", tsAscii, pathAscii);

            char signB64[96] = {};
            if (!ComputeOkxHmacBase64(creds.SecretKey, prehash, signB64, sizeof(signB64))) return false;

            wchar_t pathW[160] = {};
            ::MultiByteToWideChar(CP_UTF8, 0, pathAscii, -1, pathW, 160);

            HINTERNET hReq = ::WinHttpOpenRequest(hConnect, L"GET", pathW, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                  WINHTTP_FLAG_SECURE);
            if (!hReq) return false;

            char headersUtf8[640] = {};
            snprintf(headersUtf8, sizeof(headersUtf8),
                     "OK-ACCESS-KEY: %s\r\nOK-ACCESS-SIGN: %s\r\nOK-ACCESS-TIMESTAMP: %s\r\nOK-ACCESS-PASSPHRASE: %s\r\nAccept: "
                     "application/json\r\n",
                     creds.ApiKey, signB64, tsAscii, creds.Passphrase);

            wchar_t headersW[640] = {};
            ::MultiByteToWideChar(CP_UTF8, 0, headersUtf8, -1, headersW, 640);
            ::SecureZeroMemory(headersUtf8, sizeof(headersUtf8));

            const BOOL sent = ::WinHttpSendRequest(hReq, headersW, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
            ::SecureZeroMemory(headersW, sizeof(headersW));

            bool parsedOk = false;
            if (sent && !IsApiSyncCanceled(job) && ::WinHttpReceiveResponse(hReq, nullptr))
            {
                constexpr u32 maxBytes = 512 * 1024;
                char* body = SArena_PushArrayRaw<char>(arena, maxBytes);
                u32 total = 0;

                for (;;)
                {
                    if (IsApiSyncCanceled(job) || total + 4096 >= maxBytes) break;
                    DWORD avail = 0;
                    if (!::WinHttpQueryDataAvailable(hReq, &avail) || avail == 0) break;
                    const DWORD toRead = avail < 4096 ? avail : 4096;
                    DWORD got = 0;
                    if (!::WinHttpReadData(hReq, body + total, toRead, &got) || got == 0) break;
                    total += (u32)got;
                }

                if (!IsApiSyncCanceled(job) && total > 0)
                {
                    SChar* u16 = SArena_PushArrayRaw<SChar>(arena, total + 2);
                    const u32 len16 = SStr_FromUtf8(body, total, u16, total + 2);
                    *outRoot = Json::Parse(arena, u16, len16, &parsedOk);
                    if (parsedOk && Json::IsObject(outRoot))
                    {
                        const SChar* code = Json::AsString(Json::Get(outRoot, S("code")), S("0"));
                        if (code && SStr_Compare(code, S("0")) != 0)
                        {
                            const SChar* msg = Json::AsString(Json::Get(outRoot, S("msg")), S(""));
                            if (outErrMsg && errCap > 0 && !outErrMsg[0])
                            {
                                SStr_Format(outErrMsg, errCap, S("OKX [%s] %s"), code, msg ? msg : S("API error"));
                            }
                            parsedOk = false;
                        }
                    }
                }
            }

            ::WinHttpCloseHandle(hReq);
            return parsedOk;
        }
#endif

        void ApiSyncWorker(void* ctx)
        {
            ApiSyncJob* job = (ApiSyncJob*)ctx;
            SArenaTemp scratch = SArena_BeginScratch();
            SArena* a = scratch.Arena;

            OkxRealSnapshot* snap = SArena_Push<OkxRealSnapshot>(a);
            snap->SpotMakerFee = 0.0008;
            snap->SpotTakerFee = 0.0010;
            snap->SwapMakerFee = 0.0002;
            snap->SwapTakerFee = 0.0005;
            job->ErrorDetail[0] = u'\0';

#if defined(_WIN32)
            SChar credPath[FileSystem::MaxPathLength] = {};
            BuildCredFilePath(job->AppDataDir, credPath, FileSystem::MaxPathLength);

            ApiCredentials creds = {};
            if (!ReadAndUnprotectCreds(credPath, &creds))
            {
                SStr_Copy(job->ErrorDetail, S("No saved API credentials"));
                job->Result = *snap;
                SArena_EndScratch(scratch);
                return;
            }

            snap->HasSavedApiCreds = true;
            BuildMaskedKeyHint(creds.ApiKey, snap->ApiKeyHint, 28);

            HINTERNET hSession = ::WinHttpOpen(L"EndfieldTradeHUD/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                               WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession)
            {
                ::SecureZeroMemory(&creds, sizeof(creds));
                job->Result = *snap;
                SArena_EndScratch(scratch);
                return;
            }
            ::WinHttpSetTimeouts(hSession, 6000, 6000, 8000, 8000);

            SLockAcquire(&job->HttpLock);
            if (IsApiSyncCanceled(job))
            {
                SLockRelease(&job->HttpLock);
                ::WinHttpCloseHandle(hSession);
                ::SecureZeroMemory(&creds, sizeof(creds));
                SArena_EndScratch(scratch);
                return;
            }
            job->ActiveSession = hSession;
            SLockRelease(&job->HttpLock);

            HINTERNET hConnect = ::WinHttpConnect(hSession, OkxSiteHostW(job->Site), INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (hConnect)
            {
                Json::Value valJson = {};
                if (RunOkxSignedGetJson(job, hConnect, a, creds, "/api/v5/asset/asset-valuation?ccy=USDT", &valJson, job->ErrorDetail, 128))
                    ParseOkxRestAssetValuationJson(&valJson, snap);

                if (!IsApiSyncCanceled(job))
                {
                    Json::Value trJson = {};
                    if (RunOkxSignedGetJson(job, hConnect, a, creds, "/api/v5/account/balance", &trJson, job->ErrorDetail, 128))
                        ParseOkxRestTradingBalanceJson(&trJson, snap);
                }

                if (!IsApiSyncCanceled(job))
                {
                    Json::Value fdJson = {};
                    if (RunOkxSignedGetJson(job, hConnect, a, creds, "/api/v5/asset/balances", &fdJson, job->ErrorDetail, 128))
                        ParseOkxRestFundingBalancesJson(&fdJson, snap);
                }

                if (!IsApiSyncCanceled(job))
                {
                    Json::Value posJson = {};
                    if (RunOkxSignedGetJson(job, hConnect, a, creds, "/api/v5/account/positions", &posJson, job->ErrorDetail, 128))
                        ParseOkxPositionsJson(&posJson, snap);
                }

                if (!IsApiSyncCanceled(job))
                {
                    Json::Value feeSwapJson = {};
                    if (RunOkxSignedGetJson(job, hConnect, a, creds, "/api/v5/account/trade-fee?instType=SWAP", &feeSwapJson,
                                            job->ErrorDetail, 128))
                        ParseOkxSwapFeesJson(&feeSwapJson, snap);
                }

                if (!IsApiSyncCanceled(job))
                {
                    Json::Value feeSpotJson = {};
                    if (RunOkxSignedGetJson(job, hConnect, a, creds, "/api/v5/account/trade-fee?instType=SPOT", &feeSpotJson,
                                            job->ErrorDetail, 128))
                        ParseOkxSpotFeesJson(&feeSpotJson, snap);
                }

                ::WinHttpCloseHandle(hConnect);
            }

            SLockAcquire(&job->HttpLock);
            if (job->ActiveSession == hSession) job->ActiveSession = nullptr;
            SLockRelease(&job->HttpLock);
            ::WinHttpCloseHandle(hSession);
            ::SecureZeroMemory(&creds, sizeof(creds));

            if (snap->Synced) snap->ApiConnected = true;
            FinalizeOkxSnapshotStatus(snap);
            if (!snap->Synced && job->ErrorDetail[0]) SStr_Copy(snap->StatusNote, job->ErrorDetail);
#endif
            job->Result = *snap;
            SArena_EndScratch(scratch);
        }

        void ApiSyncDone(void* ctx)
        {
            ApiSyncJob* job = (ApiSyncJob*)ctx;
            EngineState* eng = job->Engine;
            const bool prevHasCreds = eng->RealOkx.HasSavedApiCreds;
            SChar prevHint[28] = {};
            SStr_Copy(prevHint, eng->RealOkx.ApiKeyHint);

            eng->RealOkx = job->Result;
            if (!eng->RealOkx.HasSavedApiCreds && prevHasCreds) eng->RealOkx.HasSavedApiCreds = true;
            if (!eng->RealOkx.ApiKeyHint[0] && prevHint[0]) SStr_Copy(eng->RealOkx.ApiKeyHint, prevHint);
            eng->RealOkx.LastSyncEpochSec = UI::GetFrameTimeUs() / 1000000ull;

            if (eng->RealOkx.Synced)
            {
                eng->PendingToastKind = 2;
                SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("OKX API CONNECTED") : S("OKX API 已连接"));
                SStr_Copy(eng->LastToastMsg, eng->RealOkx.StatusNote);
            }
            else
            {
                eng->PendingToastKind = 3;
                SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("OKX API SYNC FAILED") : S("OKX API 同步失败"));
                SStr_Copy(eng->LastToastMsg,
                          job->ErrorDetail[0]
                              ? job->ErrorDetail
                              : (eng->Language == UiLang::EnUS ? S("Check API Key, Secret, Passphrase, IP whitelist, and selected site.")
                                                               : S("请检查 API Key、Secret、Passphrase、IP 白名单与所选站点。")));
            }

            job->TaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&job->InFlight, 0);
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }
    } // namespace

    void ApiInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_apiJob = SArena_Push<ApiSyncJob>(permanentArena);
        g_apiJob->Engine = eng;
        g_apiJob->TaskHandle = Tasks::InvalidHandle;

        if (!eng || UI::IsAutomated()) return;
#if defined(_WIN32)
        SChar credPath[FileSystem::MaxPathLength] = {};
        BuildCredFilePath(eng->AppDataDir, credPath, FileSystem::MaxPathLength);
        ApiCredentials creds = {};
        if (ReadAndUnprotectCreds(credPath, &creds))
        {
            eng->RealOkx.HasSavedApiCreds = true;
            BuildMaskedKeyHint(creds.ApiKey, eng->RealOkx.ApiKeyHint, 28);
            ::SecureZeroMemory(&creds, sizeof(creds));
        }
#endif
    }

    void ApiBeginShutdownCancel()
    {
        if (!g_apiJob) return;
        SAtomicStore(&g_apiJob->CancelRequested, 1);
#if defined(_WIN32)
        SLockAcquire(&g_apiJob->HttpLock);
        if (g_apiJob->ActiveSession)
        {
            ::WinHttpCloseHandle(g_apiJob->ActiveSession);
            g_apiJob->ActiveSession = nullptr;
        }
        SLockRelease(&g_apiJob->HttpLock);
#endif
    }

    void ApiFinishShutdown()
    {
        if (g_apiJob && Tasks::IsValid(g_apiJob->TaskHandle))
        {
            Tasks::Cancel(g_apiJob->TaskHandle);
            g_apiJob->TaskHandle = Tasks::InvalidHandle;
        }
    }

    bool ApiSaveCredentials(EngineState* eng, const SChar* apiKey, const SChar* secretKey, const SChar* passphrase)
    {
        if (!eng) return false;

        ApiCredentials creds = {};
        if (!TrimAndCopyAscii(apiKey, creds.ApiKey, sizeof(creds.ApiKey)) ||
            !TrimAndCopyAscii(secretKey, creds.SecretKey, sizeof(creds.SecretKey)) ||
            !TrimAndCopyAscii(passphrase, creds.Passphrase, sizeof(creds.Passphrase)))
        {
            eng->PendingToastKind = 3;
            SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("INCOMPLETE API CREDENTIALS") : S("API 凭证不完整"));
            SStr_Copy(eng->LastToastMsg, eng->Language == UiLang::EnUS ? S("Enter ASCII API Key, Secret Key, and Passphrase.")
                                                                       : S("请完整输入 ASCII 格式的 API Key、Secret Key 与 Passphrase。"));
            return false;
        }
        creds.Valid = true;

        if (UI::IsAutomated())
        {
            eng->RealOkx.HasSavedApiCreds = true;
            BuildMaskedKeyHint(creds.ApiKey, eng->RealOkx.ApiKeyHint, 28);
            eng->Prefs.AuthMode = OkxAuthMode::ApiKey;
            eng->PendingToastKind = 2;
            SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("API KEY SAVED") : S("API Key 已保存"));
            SStr_Copy(eng->LastToastMsg, eng->RealOkx.ApiKeyHint);
            return true;
        }

#if defined(_WIN32)
        SChar credPath[FileSystem::MaxPathLength] = {};
        BuildCredFilePath(eng->AppDataDir, credPath, FileSystem::MaxPathLength);
        const bool ok = ProtectAndWriteCreds(credPath, creds);
        if (ok)
        {
            eng->RealOkx.HasSavedApiCreds = true;
            BuildMaskedKeyHint(creds.ApiKey, eng->RealOkx.ApiKeyHint, 28);
            eng->Prefs.AuthMode = OkxAuthMode::ApiKey;
            SaveEngineState(eng);
            eng->PendingToastKind = 2;
            SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("API KEY ENCRYPTED & SAVED") : S("API Key 已加密保存"));
            SStr_Copy(eng->LastToastMsg, eng->Language == UiLang::EnUS ? S("Protected with Windows DPAPI (read-only endpoints only).")
                                                                       : S("已通过 Windows DPAPI 加密落盘，仅允许只读查询接口。"));
        }
        else
        {
            eng->PendingToastKind = 4;
            SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("SAVE FAILED") : S("保存失败"));
            SStr_Copy(eng->LastToastMsg, eng->Language == UiLang::EnUS ? S("Could not encrypt credentials with Windows DPAPI.")
                                                                       : S("Windows DPAPI 加密写入失败。"));
        }
        ::SecureZeroMemory(&creds, sizeof(creds));
        return ok;
#else
        return false;
#endif
    }

    void ApiClearCredentials(EngineState* eng)
    {
        if (!eng) return;
        eng->RealOkx.HasSavedApiCreds = false;
        eng->RealOkx.ApiConnected = false;
        eng->RealOkx.ApiKeyHint[0] = u'\0';
        if (eng->Prefs.AuthMode == OkxAuthMode::ApiKey) eng->RealOkx.Synced = false;

        if (!UI::IsAutomated())
        {
#if defined(_WIN32)
            SChar credPath[FileSystem::MaxPathLength] = {};
            BuildCredFilePath(eng->AppDataDir, credPath, FileSystem::MaxPathLength);
            if (credPath[0]) ::DeleteFileW((const wchar_t*)credPath);
#endif
        }

        eng->PendingToastKind = 1;
        SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("API KEY CLEARED") : S("已清除 API Key"));
        SStr_Copy(eng->LastToastMsg, eng->Language == UiLang::EnUS ? S("Local encrypted OKX API credentials have been deleted.")
                                                                   : S("本地加密保存的 OKX API 凭证已删除。"));
    }

    void ApiRequestAccountSync(EngineState* eng)
    {
        if (!g_apiJob || !eng) return;
        if (UI::IsAutomated())
        {
            eng->RealOkx.ApiConnected = true;
            eng->RealOkx.Synced = true;
            eng->RealOkx.HasSavedApiCreds = true;
            if (!eng->RealOkx.ApiKeyHint[0]) SStr_Copy(eng->RealOkx.ApiKeyHint, S("demo****9901"));
            eng->RealOkx.TotalValuationUsdt = 58420.0;
            eng->RealOkx.TradingEquityUsdt = 43420.0;
            eng->RealOkx.FundingTotalUsdt = 15000.0;
            eng->RealOkx.BalanceCount = 3;
            eng->RealOkx.Balances[0] = {{u'U', u'S', u'D', u'T', 0}, 32000.0, 32000.0, 0.0, 32000.0};
            SStr_Copy(eng->RealOkx.Balances[1].Ccy, S("BTC"));
            eng->RealOkx.Balances[1].TotalBal = 0.18;
            eng->RealOkx.Balances[1].AvailBal = 0.18;
            eng->RealOkx.Balances[1].UsdValue = 0.18 * 96815.0;
            SStr_Copy(eng->RealOkx.Balances[2].Ccy, S("SOL"));
            eng->RealOkx.Balances[2].TotalBal = 41.2;
            eng->RealOkx.Balances[2].AvailBal = 41.2;
            eng->RealOkx.Balances[2].UsdValue = 41.2 * 218.2;
            eng->RealOkx.PositionCount = 1;
            SStr_Copy(eng->RealOkx.Positions[0].InstId, S("NVDA-USDT-SWAP"));
            eng->RealOkx.Positions[0].Type = InstType::Swap;
            eng->RealOkx.Positions[0].Side = PosSide::Long;
            eng->RealOkx.Positions[0].Quantity = 25.0;
            eng->RealOkx.Positions[0].AvgEntry = 135.20;
            eng->RealOkx.Positions[0].MarkPrice = 138.40;
            eng->RealOkx.Positions[0].UnrealizedPnl = 80.0;
            eng->RealOkx.Positions[0].Leverage = 3.0;
            eng->RealOkx.Positions[0].MarginUsed = 1126.67;
            SStr_Copy(eng->RealOkx.StatusNote, eng->Language == UiLang::EnUS ? S("OKX CONNECTED (API KEY READ-ONLY) // AUTOMATED SNAPSHOT")
                                                                             : S("OKX 已连接（API Key 只读） // 自动化测试快照"));
            return;
        }

        if (!eng->RealOkx.HasSavedApiCreds)
        {
            eng->PendingToastKind = 3;
            SStr_Copy(eng->LastToastTitle, eng->Language == UiLang::EnUS ? S("NO API KEY CONFIGURED") : S("尚未配置 API Key"));
            SStr_Copy(eng->LastToastMsg, eng->Language == UiLang::EnUS ? S("Save a read-only OKX API Key in Settings first.")
                                                                       : S("请先在「设置 → OKX 账户」输入并保存只读 API Key。"));
            return;
        }

        if (SAtomicCompareExchange(&g_apiJob->InFlight, 0, 1))
        {
            SAtomicStore(&g_apiJob->CancelRequested, 0);
            g_apiJob->Engine = eng;
            g_apiJob->Site = eng->Prefs.Site;
            SStr_Copy(g_apiJob->AppDataDir, eng->AppDataDir);
            g_apiJob->TaskHandle = Tasks::Submit(ApiSyncWorker, ApiSyncDone, g_apiJob);
            if (!Tasks::IsValid(g_apiJob->TaskHandle)) SAtomicStore(&g_apiJob->InFlight, 0);
        }
    }

    bool ApiIsSyncInFlight()
    {
        return g_apiJob && SAtomicLoad(&g_apiJob->InFlight) != 0;
    }
} // namespace Trade::Bridge::Detail
