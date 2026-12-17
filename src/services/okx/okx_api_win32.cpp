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
            u32 CredGeneration;
            u32 JobGeneration;
            bool SilentSuccess;
            OkxSite Site;
            SChar AppDataDir[FileSystem::MaxPathLength];
#if defined(_WIN32)
            SLock HttpLock;
            HINTERNET ActiveSession;
            HINTERNET ActiveConnect;
            HINTERNET ActiveRequest;
#endif
            OkxAccountParseMeta ParseMeta;
            OkxRealSnapshot Result;
            SChar ErrorDetail[128];
            Tasks::Handle TaskHandle;
        };

        static_assert(std::is_trivially_destructible_v<ApiCredentials>, "ApiCredentials must remain POD");
        static_assert(std::is_trivially_destructible_v<ApiSyncJob>, "ApiSyncJob must remain POD");

        ApiSyncJob* g_apiJob = nullptr;

        void ZeroSensitiveMemory(void* ptr, size_t bytes)
        {
            if (!ptr || bytes == 0) return;
#if defined(_WIN32)
            ::SecureZeroMemory(ptr, bytes);
#else
            volatile unsigned char* p = (volatile unsigned char*)ptr;
            for (size_t i = 0; i < bytes; i++)
                p[i] = 0;
#endif
        }

        void SetApiToast(EngineState* eng, u8 kind, const SChar* enTitle, const SChar* zhTitle, const SChar* enMsg, const SChar* zhMsg)
        {
            const bool isEn = (eng->Language == UiLang::EnUS);
            eng->PendingToastKind = kind;
            SStr_Copy(eng->LastToastTitle, isEn ? enTitle : zhTitle);
            SStr_Copy(eng->LastToastMsg, isEn ? enMsg : zhMsg);
        }

        // Hard safety invariant: strictly read-only GET paths ONLY (zero trade/order/transfer endpoints).
        bool IsStrictlyReadOnlyApiPath(const char* path)
        {
            if (!path || !path[0]) return false;
            return strcmp(path, "/api/v5/asset/asset-valuation?ccy=USDT") == 0 || strcmp(path, "/api/v5/account/balance") == 0 ||
                   strcmp(path, "/api/v5/asset/balances") == 0 || strcmp(path, "/api/v5/account/positions") == 0 ||
                   strcmp(path, "/api/v5/account/trade-fee?instType=SWAP") == 0 ||
                   strcmp(path, "/api/v5/account/trade-fee?instType=SPOT") == 0;
        }

#if defined(_WIN32)
        const wchar_t* OkxSiteHostW(OkxSite site)
        {
            static const wchar_t* const kHosts[4] = {L"www.okx.com", L"my.okx.com", L"app.okx.com", L"tr.okx.com"};
            return kHosts[(u32)site < 4 ? (u32)site : 0];
        }
#endif

        void BuildMaskedKeyHint(const char* apiKey, SChar* outHint, u32 cap)
        {
            if (!outHint || cap == 0) return;
            outHint[0] = u'\0';
            if (!apiKey || !apiKey[0]) return;
            const u32 len = (u32)strlen(apiKey);
            char masked[28] = {};
            if (len <= 8)
                snprintf(masked, sizeof(masked), "****%s", len > 2 ? apiKey + (len - 2) : "");
            else
                snprintf(masked, sizeof(masked), "%.4s****%.4s", apiKey, apiKey + (len - 4));
            const u32 written = cap > 1 ? SStr_FromUtf8(masked, (u32)strlen(masked), outHint, cap - 1) : 0;
            outHint[written] = u'\0';
        }

        void BuildCredFilePath(const SChar* appDataDir, SChar* outPath, u32 cap)
        {
            if (!outPath || cap == 0) return;
            outPath[0] = u'\0';
            if (appDataDir && appDataDir[0]) FileSystem::JoinPath(appDataDir, S("okx_api_cred.bin"), outPath, cap);
        }

        bool TrimAndCopyAscii(const SChar* src, char* dst, u32 cap)
        {
            if (!dst || cap == 0) return false;
            dst[0] = '\0';
            if (!src) return false;

            u32 start = 0, end = SStr_Length(src);
            while (SChar_IsSpaceAscii(src[start]))
                start++;
            while (end > start && SChar_IsSpaceAscii(src[end - 1]))
                end--;
            if (end <= start || (end - start) >= cap) return false;

            u32 outLen = 0;
            for (u32 i = start; i < end; i++)
            {
                if (src[i] < 32 || src[i] >= 127)
                {
                    ZeroSensitiveMemory(dst, cap);
                    return false;
                }
                dst[outLen++] = (char)src[i];
            }
            dst[outLen] = '\0';
            return outLen > 0;
        }

        bool IsApiSyncCanceled(const ApiSyncJob* job)
        {
            return Tasks::IsCanceled() || (job && SAtomicLoad(&job->CancelRequested) != 0);
        }

#if defined(_WIN32)
        void CloseActiveApiHandles(ApiSyncJob* job)
        {
            if (!job) return;
            SLockAcquire(&job->HttpLock);
            HINTERNET req = job->ActiveRequest;
            job->ActiveRequest = nullptr;
            HINTERNET conn = job->ActiveConnect;
            job->ActiveConnect = nullptr;
            HINTERNET sess = job->ActiveSession;
            job->ActiveSession = nullptr;
            SLockRelease(&job->HttpLock);

            if (req) ::WinHttpCloseHandle(req);
            if (conn) ::WinHttpCloseHandle(conn);
            if (sess) ::WinHttpCloseHandle(sess);
        }

        bool AttachJobHandleOrClose(ApiSyncJob* job, HINTERNET* slot, const HINTERNET* parentSlot, HINTERNET expectedParent, HINTERNET h)
        {
            SLockAcquire(&job->HttpLock);
            const bool ok = !IsApiSyncCanceled(job) && (!parentSlot || *parentSlot == expectedParent);
            if (ok) *slot = h;
            SLockRelease(&job->HttpLock);
            if (!ok) ::WinHttpCloseHandle(h);
            return ok;
        }
#endif

        void CancelAndInvalidateInFlightApiSync()
        {
            if (!g_apiJob) return;
            SAtomicFetchAdd(&g_apiJob->CredGeneration, 1u);
            SAtomicStore(&g_apiJob->CancelRequested, 1u);
#if defined(_WIN32)
            CloseActiveApiHandles(g_apiJob);
#endif
            if (Tasks::IsValid(g_apiJob->TaskHandle))
            {
                Tasks::Cancel(g_apiJob->TaskHandle);
                g_apiJob->TaskHandle = Tasks::InvalidHandle;
            }
            SAtomicStore(&g_apiJob->InFlight, 0u);
        }

#if defined(_WIN32)
        bool ProtectAndWriteCreds(const SChar* credPath, const ApiCredentials& creds)
        {
            if (!credPath || !credPath[0] || !creds.Valid) return false;

            char plain[512] = {};
            const int n = snprintf(plain, sizeof(plain), "v1\n%s\n%s\n%s", creds.ApiKey, creds.SecretKey, creds.Passphrase);
            if (n <= 0 || n >= (int)sizeof(plain))
            {
                ZeroSensitiveMemory(plain, sizeof(plain));
                return false;
            }

            DATA_BLOB inBlob = {.cbData = (DWORD)n, .pbData = (BYTE*)plain};
            DATA_BLOB outBlob = {};
            const BOOL ok =
                ::CryptProtectData(&inBlob, L"EndfieldTradeHUD_OKX_RO", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
            ZeroSensitiveMemory(plain, sizeof(plain));
            if (!ok || !outBlob.pbData || outBlob.cbData == 0) return false;

            const bool written = FileSystem::WriteEntireFileAtomic(credPath, outBlob.pbData, outBlob.cbData);
            ::LocalFree(outBlob.pbData);
            return written;
        }

        bool ReadAndUnprotectCreds(const SChar* credPath, ApiCredentials* outCreds)
        {
            if (!outCreds) return false;
            ZeroSensitiveMemory(outCreds, sizeof(ApiCredentials));
            if (!credPath || !credPath[0] || !FileSystem::Exists(credPath)) return false;

            SArenaTemp scratch = SArena_BeginScratch();
            u8* cipher = nullptr;
            u64 cipherSize = 0;
            if (!FileSystem::ReadEntireFile(credPath, scratch.Arena, &cipher, &cipherSize, 65536) || !cipher || cipherSize == 0)
            {
                SArena_EndScratch(scratch);
                return false;
            }

            DATA_BLOB inBlob = {.cbData = (DWORD)cipherSize, .pbData = cipher};
            DATA_BLOB outBlob = {};
            const BOOL ok = ::CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
            SArena_EndScratch(scratch);
            if (!ok || !outBlob.pbData || outBlob.cbData == 0) return false;

            char plain[512] = {};
            const u32 copyLen = outBlob.cbData < (DWORD)(sizeof(plain) - 1) ? (u32)outBlob.cbData : (u32)(sizeof(plain) - 1);
            memcpy(plain, outBlob.pbData, copyLen);
            plain[copyLen] = '\0';
            ZeroSensitiveMemory(outBlob.pbData, outBlob.cbData);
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
                if (p1[1] && p2[1] && p3[1])
                {
                    snprintf(outCreds->ApiKey, sizeof(outCreds->ApiKey), "%s", p1 + 1);
                    snprintf(outCreds->SecretKey, sizeof(outCreds->SecretKey), "%s", p2 + 1);
                    snprintf(outCreds->Passphrase, sizeof(outCreds->Passphrase), "%s", p3 + 1);
                    outCreds->Valid = parsed = true;
                }
            }

            ZeroSensitiveMemory(plain, sizeof(plain));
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
                        ok =
                            ::CryptBinaryToStringA(digest, sizeof(digest), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, outB64, &b64Len) != 0;
                    }
                    ::BCryptDestroyHash(hHash);
                }
                ::BCryptCloseAlgorithmProvider(hAlg, 0);
            }

            ZeroSensitiveMemory(digest, sizeof(digest));
            return ok;
        }

        bool RunOkxSignedGetJson(ApiSyncJob* job, HINTERNET hConnect, SArena* arena, const ApiCredentials& creds, const char* pathAscii,
                                 Json::Value* outRoot, SChar* outErrMsg, u32 errCap)
        {
            if (IsApiSyncCanceled(job) || !hConnect || !IsStrictlyReadOnlyApiPath(pathAscii)) return false;

            SYSTEMTIME st = {};
            ::GetSystemTime(&st);
            char tsAscii[40] = {}, prehash[256] = {}, signB64[96] = {};
            snprintf(tsAscii, sizeof(tsAscii), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", (unsigned)st.wYear, (unsigned)st.wMonth,
                     (unsigned)st.wDay, (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond, (unsigned)st.wMilliseconds);
            snprintf(prehash, sizeof(prehash), "%sGET%s", tsAscii, pathAscii);
            if (!ComputeOkxHmacBase64(creds.SecretKey, prehash, signB64, sizeof(signB64))) return false;

            wchar_t pathW[160] = {};
            ::MultiByteToWideChar(CP_UTF8, 0, pathAscii, -1, pathW, 160);
            HINTERNET hReq = ::WinHttpOpenRequest(hConnect, L"GET", pathW, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                  WINHTTP_FLAG_SECURE);
            if (!hReq) return false;

            DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM;
            ::WinHttpSetOption(hReq, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon));
            if (!AttachJobHandleOrClose(job, &job->ActiveRequest, &job->ActiveConnect, hConnect, hReq)) return false;

            char headersUtf8[640] = {};
            snprintf(headersUtf8, sizeof(headersUtf8),
                     "OK-ACCESS-KEY: %s\r\nOK-ACCESS-SIGN: %s\r\nOK-ACCESS-TIMESTAMP: %s\r\nOK-ACCESS-PASSPHRASE: %s\r\nAccept: "
                     "application/json\r\n",
                     creds.ApiKey, signB64, tsAscii, creds.Passphrase);
            ZeroSensitiveMemory(signB64, sizeof(signB64));

            wchar_t headersW[640] = {};
            ::MultiByteToWideChar(CP_UTF8, 0, headersUtf8, -1, headersW, 640);
            ZeroSensitiveMemory(headersUtf8, sizeof(headersUtf8));

            const BOOL sent = ::WinHttpSendRequest(hReq, headersW, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
            ZeroSensitiveMemory(headersW, sizeof(headersW));

            bool parsedOk = false;
            if (sent && !IsApiSyncCanceled(job) && ::WinHttpReceiveResponse(hReq, nullptr))
            {
                DWORD statusCode = 0, statusSize = sizeof(statusCode);
                ::WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                      &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

                constexpr u32 maxBytes = 512 * 1024;
                char* body = SArena_PushArrayRaw<char>(arena, maxBytes);
                u32 total = 0;
                for (DWORD avail = 0, got = 0; !IsApiSyncCanceled(job) && total + 4096 < maxBytes;)
                {
                    if (!::WinHttpQueryDataAvailable(hReq, &avail) || avail == 0) break;
                    if (!::WinHttpReadData(hReq, body + total, avail < 4096 ? avail : 4096, &got) || got == 0) break;
                    total += (u32)got;
                }

                if (!IsApiSyncCanceled(job) && total > 0)
                {
                    SChar* u16 = SArena_PushArrayRaw<SChar>(arena, total + 2);
                    const u32 len16 = SStr_FromUtf8(body, total, u16, total + 1);
                    u16[len16] = u'\0';
                    *outRoot = Json::Parse(arena, u16, len16, &parsedOk);
                    if (parsedOk && Json::IsObject(outRoot))
                    {
                        const SChar* code = Json::AsString(Json::Get(outRoot, S("code")), S("0"));
                        if (code && SStr_Compare(code, S("0")) != 0)
                        {
                            const SChar* msg = Json::AsString(Json::Get(outRoot, S("msg")), S(""));
                            if (outErrMsg && errCap > 0 && !outErrMsg[0])
                                SStr_Format(outErrMsg, errCap, S("OKX [%s] %s"), code, msg ? msg : S("API error"));
                            parsedOk = false;
                        }
                    }
                }

                if (!IsApiSyncCanceled(job) && (statusCode < 200 || statusCode >= 300))
                {
                    if (outErrMsg && errCap > 0 && !outErrMsg[0]) SStr_Format(outErrMsg, errCap, S("OKX HTTP %u"), (u32)statusCode);
                    parsedOk = false;
                }
                else if (!IsApiSyncCanceled(job) && !parsedOk && outErrMsg && errCap > 0 && !outErrMsg[0])
                {
                    SStr_Format(outErrMsg, errCap, S("OKX endpoint returned invalid JSON (HTTP %u)"), (u32)statusCode);
                }
            }
            else if (!IsApiSyncCanceled(job) && outErrMsg && errCap > 0 && !outErrMsg[0])
            {
                SStr_Copy(outErrMsg, errCap, S("Network connection to OKX endpoint failed"));
            }

            HINTERNET toClose = nullptr;
            SLockAcquire(&job->HttpLock);
            if (job->ActiveRequest == hReq)
            {
                toClose = job->ActiveRequest;
                job->ActiveRequest = nullptr;
            }
            SLockRelease(&job->HttpLock);
            if (toClose) ::WinHttpCloseHandle(toClose);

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
            job->ParseMeta = {};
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

            HINTERNET hSession = ::WinHttpOpen(L"EndfieldTradeHUD/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                               WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession)
            {
                ZeroSensitiveMemory(&creds, sizeof(creds));
                job->Result = *snap;
                SArena_EndScratch(scratch);
                return;
            }
            ::WinHttpSetTimeouts(hSession, 6000, 6000, 8000, 8000);
            if (!AttachJobHandleOrClose(job, &job->ActiveSession, nullptr, nullptr, hSession))
            {
                ZeroSensitiveMemory(&creds, sizeof(creds));
                SArena_EndScratch(scratch);
                return;
            }

            HINTERNET hConnect = ::WinHttpConnect(hSession, OkxSiteHostW(job->Site), INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (hConnect && AttachJobHandleOrClose(job, &job->ActiveConnect, &job->ActiveSession, hSession, hConnect))
            {
                Json::Value doc = {};
                auto fetch = [&](const char* path) -> bool
                {
                    doc = {};
                    return !IsApiSyncCanceled(job) && RunOkxSignedGetJson(job, hConnect, a, creds, path, &doc, job->ErrorDetail, 128);
                };

                if (fetch("/api/v5/account/balance")) ParseOkxRestTradingBalanceJson(&doc, snap, &job->ParseMeta);
                if (fetch("/api/v5/asset/asset-valuation?ccy=USDT")) ParseOkxRestAssetValuationJson(&doc, snap, &job->ParseMeta);
                if (fetch("/api/v5/asset/balances")) ParseOkxRestFundingBalancesJson(&doc, snap, &job->ParseMeta);

                const bool hasAuthAccess = job->ParseMeta.GotTradingBalance || job->ParseMeta.GotFundingBalance;
                if (hasAuthAccess && fetch("/api/v5/account/positions")) ParseOkxPositionsJson(&doc, snap, &job->ParseMeta);
                if (hasAuthAccess && fetch("/api/v5/account/trade-fee?instType=SWAP")) ParseOkxSwapFeesJson(&doc, snap);
                if (hasAuthAccess && fetch("/api/v5/account/trade-fee?instType=SPOT")) ParseOkxSpotFeesJson(&doc, snap);
            }

            CloseActiveApiHandles(job);
            ZeroSensitiveMemory(&creds, sizeof(creds));

            snap->Synced = job->ParseMeta.GotTradingBalance || (job->ParseMeta.GotValuationTotal && job->ParseMeta.GotFundingBalance);
            if (snap->Synced) snap->ApiConnected = true;
#endif
            job->Result = *snap;
            SArena_EndScratch(scratch);
        }

        void ApiSyncDone(void* ctx)
        {
            ApiSyncJob* job = (ApiSyncJob*)ctx;
            if (!IsApiSyncCanceled(job) && (job->JobGeneration == SAtomicLoad(&job->CredGeneration)) && job->Engine != nullptr)
            {
                EngineState* eng = job->Engine;
                const bool prevHasCreds = eng->RealOkx.HasSavedApiCreds;
                SChar prevHint[28] = {};
                SStr_Copy(prevHint, eng->RealOkx.ApiKeyHint);

                EnrichOkxSnapshotFromMarket(eng, &job->Result, job->ParseMeta);
                FinalizeOkxSnapshotStatus(&job->Result, eng->Language);
                if (!job->Result.Synced && job->ErrorDetail[0]) SStr_Copy(job->Result.StatusNote, job->ErrorDetail);

                eng->RealOkx = job->Result;
                if (!eng->RealOkx.HasSavedApiCreds && prevHasCreds) eng->RealOkx.HasSavedApiCreds = true;
                if (!eng->RealOkx.ApiKeyHint[0] && prevHint[0]) SStr_Copy(eng->RealOkx.ApiKeyHint, prevHint);
                const u64 syncSec = UI::GetFrameTimeUs() / 1000000ull;
                eng->RealOkx.LastSyncEpochSec = syncSec > 0 ? syncSec : 1ull;

                if (eng->RealOkx.Synced)
                {
                    if (!job->SilentSuccess)
                        SetApiToast(eng, 2, S("OKX API CONNECTED"), S("OKX API 已连接"), eng->RealOkx.StatusNote, eng->RealOkx.StatusNote);
                }
                else
                {
                    const SChar* fallbackEn = S("Check API Key, Secret, Passphrase, IP whitelist, and selected site.");
                    const SChar* fallbackZh = S("请检查 API Key、Secret、Passphrase、IP 白名单与所选站点。");
                    SetApiToast(eng, 3, S("OKX API SYNC FAILED"), S("OKX API 同步失败"),
                                job->ErrorDetail[0] ? job->ErrorDetail : fallbackEn, job->ErrorDetail[0] ? job->ErrorDetail : fallbackZh);
                }
            }

            job->TaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&job->InFlight, 0);
        }
    } // namespace

    void ApiInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_apiJob = SArena_Push<ApiSyncJob>(permanentArena);
        g_apiJob->Engine = eng;
        g_apiJob->CredGeneration = 1;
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
            ZeroSensitiveMemory(&creds, sizeof(creds));
        }
#endif
    }

    void ApiBeginShutdownCancel()
    {
        if (!g_apiJob) return;
        SAtomicStore(&g_apiJob->CancelRequested, 1);
#if defined(_WIN32)
        CloseActiveApiHandles(g_apiJob);
#endif
    }

    void ApiFinishShutdown()
    {
        if (g_apiJob && Tasks::IsValid(g_apiJob->TaskHandle))
        {
            Tasks::Cancel(g_apiJob->TaskHandle);
            g_apiJob->TaskHandle = Tasks::InvalidHandle;
        }
        if (g_apiJob) SAtomicStore(&g_apiJob->InFlight, 0);
    }

    bool ApiSaveCredentials(EngineState* eng, const SChar* apiKey, const SChar* secretKey, const SChar* passphrase)
    {
        if (!eng) return false;

        ApiCredentials creds = {};
        if (!TrimAndCopyAscii(apiKey, creds.ApiKey, sizeof(creds.ApiKey)) ||
            !TrimAndCopyAscii(secretKey, creds.SecretKey, sizeof(creds.SecretKey)) ||
            !TrimAndCopyAscii(passphrase, creds.Passphrase, sizeof(creds.Passphrase)))
        {
            ZeroSensitiveMemory(&creds, sizeof(creds));
            SetApiToast(eng, 3, S("INVALID API CREDENTIALS"), S("API 凭证无效或不完整"),
                        S("Enter valid ASCII API Key, Secret Key, and Passphrase (< 128 chars)."),
                        S("请输入有效的 ASCII 格式 API Key、Secret Key 与 Passphrase（< 128 字符）。"));
            return false;
        }
        creds.Valid = true;
        CancelAndInvalidateInFlightApiSync();

        if (UI::IsAutomated())
        {
            eng->RealOkx.HasSavedApiCreds = true;
            BuildMaskedKeyHint(creds.ApiKey, eng->RealOkx.ApiKeyHint, 28);
            ZeroSensitiveMemory(&creds, sizeof(creds));
            eng->Prefs.AuthMode = OkxAuthMode::ApiKey;
            SetApiToast(eng, 2, S("API KEY SAVED"), S("API Key 已保存"), eng->RealOkx.ApiKeyHint, eng->RealOkx.ApiKeyHint);
            return true;
        }

#if defined(_WIN32)
        SChar credPath[FileSystem::MaxPathLength] = {};
        BuildCredFilePath(eng->AppDataDir, credPath, FileSystem::MaxPathLength);
        const bool ok = ProtectAndWriteCreds(credPath, creds);
        if (ok)
        {
            eng->RealOkx.HasSavedApiCreds = true;
            eng->RealOkx.LastSyncEpochSec = 0;
            BuildMaskedKeyHint(creds.ApiKey, eng->RealOkx.ApiKeyHint, 28);
            eng->Prefs.AuthMode = OkxAuthMode::ApiKey;
            SaveEngineState(eng);
            SetApiToast(eng, 2, S("API KEY ENCRYPTED & SAVED"), S("API Key 已加密保存"),
                        S("Protected with Windows DPAPI (read-only endpoints only)."),
                        S("已通过 Windows DPAPI 加密落盘，仅允许只读查询接口。"));
        }
        else
        {
            SetApiToast(eng, 4, S("SAVE FAILED"), S("保存失败"), S("Could not encrypt credentials with Windows DPAPI."),
                        S("Windows DPAPI 加密写入失败。"));
        }
        ZeroSensitiveMemory(&creds, sizeof(creds));
        return ok;
#else
        ZeroSensitiveMemory(&creds, sizeof(creds));
        return false;
#endif
    }

    void ApiClearCredentials(EngineState* eng)
    {
        if (!eng) return;
        CancelAndInvalidateInFlightApiSync();

        eng->RealOkx.HasSavedApiCreds = false;
        eng->RealOkx.ApiConnected = false;
        eng->RealOkx.ApiKeyHint[0] = u'\0';
        if (eng->Prefs.AuthMode == OkxAuthMode::ApiKey)
        {
            eng->RealOkx.Synced = false;
            FinalizeOkxSnapshotStatus(&eng->RealOkx, eng->Language);
        }

        if (!UI::IsAutomated())
        {
#if defined(_WIN32)
            SChar credPath[FileSystem::MaxPathLength] = {};
            BuildCredFilePath(eng->AppDataDir, credPath, FileSystem::MaxPathLength);
            if (credPath[0]) ::DeleteFileW((const wchar_t*)credPath);
#endif
        }

        SetApiToast(eng, 1, S("API KEY CLEARED"), S("已清除 API Key"), S("Local encrypted OKX API credentials have been deleted."),
                    S("本地加密保存的 OKX API 凭证已删除。"));
    }

    void ApiRequestAccountSync(EngineState* eng, bool silentIfAlreadySynced)
    {
        if (!g_apiJob || !eng) return;
        if (UI::IsAutomated())
        {
            OkxRealSnapshot& rx = eng->RealOkx;
            rx.ApiConnected = rx.Synced = rx.HasSavedApiCreds = true;
            const u64 syncSec = UI::GetFrameTimeUs() / 1000000ull;
            rx.LastSyncEpochSec = syncSec > 0 ? syncSec : 1ull;
            if (!rx.ApiKeyHint[0]) SStr_Copy(rx.ApiKeyHint, S("demo****9901"));
            rx.SpotMakerFee = 0.0008;
            rx.SpotTakerFee = 0.0010;
            rx.SwapMakerFee = 0.0002;
            rx.SwapTakerFee = 0.0005;
            rx.TotalValuationUsdt = 58420.0;
            rx.TradingEquityUsdt = 43420.0;
            rx.FundingTotalUsdt = 15000.0;
            rx.BalanceCount = 3;
            rx.Balances[0] = {{u'U', u'S', u'D', u'T', 0}, 32000.0, 32000.0, 0.0, 32000.0};
            rx.Balances[1] = {{u'B', u'T', u'C', 0}, 0.18, 0.18, 0.0, 0.18 * 96815.0};
            rx.Balances[2] = {{u'S', u'O', u'L', 0}, 41.2, 41.2, 0.0, 41.2 * 218.2};
            rx.PositionCount = 1;
            rx.Positions[0] = {{}, InstType::Swap, PosSide::Long, 25.0, 135.20, 138.40, 80.0, 3.0, 1126.67};
            SStr_Copy(rx.Positions[0].InstId, S("NVDA-USDT-SWAP"));
            SStr_Copy(rx.StatusNote, eng->Language == UiLang::EnUS ? S("OKX CONNECTED (API KEY READ-ONLY) // AUTOMATED SNAPSHOT")
                                                                   : S("OKX 已连接（API Key 只读） // 自动化测试快照"));
            return;
        }

        if (!eng->RealOkx.HasSavedApiCreds)
        {
            SetApiToast(eng, 3, S("NO API KEY CONFIGURED"), S("尚未配置 API Key"), S("Save a read-only OKX API Key in Settings first."),
                        S("请先在「设置 → OKX 账户」输入并保存只读 API Key。"));
            return;
        }

        if (SAtomicCompareExchange(&g_apiJob->InFlight, 0, 1))
        {
            SAtomicStore(&g_apiJob->CancelRequested, 0);
            g_apiJob->JobGeneration = SAtomicLoad(&g_apiJob->CredGeneration);
            g_apiJob->SilentSuccess = silentIfAlreadySynced && eng->RealOkx.Synced;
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
