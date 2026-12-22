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
        constexpr u32 kApiSyncSlotCount = 4;

        struct ApiCredentials
        {
            char ApiKey[128];
            char SecretKey[128];
            char Passphrase[128];
            bool Valid;
        };

        struct ApiSyncSlot
        {
            u32 Busy;
            u32 CancelRequested;
            u32 JobGeneration;
            bool IsAutoRefresh;
            OkxSite Site;
            SChar AppDataDir[FileSystem::MaxPathLength];
#if defined(_WIN32)
            SLock HttpLock;
            HINTERNET ActiveRequest;
            bool RequestAborted;
#endif
            OkxAccountParseMeta ParseMeta;
            OkxRealSnapshot Result;
            SChar ErrorDetail[128];
            Tasks::Handle SlotTaskHandle;
        };

        struct ApiSyncState
        {
            EngineState* Engine;
            u32 InFlight;
            u32 CredGeneration;
            Tasks::Handle TaskHandle;
            ApiSyncSlot Slots[kApiSyncSlotCount];
        };

        static_assert(std::is_trivially_destructible_v<ApiCredentials>, "ApiCredentials must remain POD");
        static_assert(std::is_trivially_destructible_v<ApiSyncSlot>, "ApiSyncSlot must remain POD");
        static_assert(std::is_trivially_destructible_v<ApiSyncState>, "ApiSyncState must remain POD");

        ApiSyncState* g_api = nullptr;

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

        bool IsApiSyncCanceled(const ApiSyncSlot* slot)
        {
            return Tasks::IsCanceled() || !slot || SAtomicLoad(&slot->CancelRequested) != 0;
        }

#if defined(_WIN32)
        void CloseSlotRequest(ApiSyncSlot* slot, HINTERNET expected, bool markAborted)
        {
            if (!slot) return;
            SLockAcquire(&slot->HttpLock);
            if (markAborted) slot->RequestAborted = true;
            HINTERNET req = (!expected || slot->ActiveRequest == expected) ? slot->ActiveRequest : nullptr;
            if (req) slot->ActiveRequest = nullptr;
            SLockRelease(&slot->HttpLock);
            if (req) ::WinHttpCloseHandle(req);
        }

        bool AttachSlotRequestOrClose(ApiSyncSlot* slot, HINTERNET hReq)
        {
            SLockAcquire(&slot->HttpLock);
            const bool ok = !IsApiSyncCanceled(slot);
            if (ok)
            {
                slot->RequestAborted = false;
                slot->ActiveRequest = hReq;
            }
            SLockRelease(&slot->HttpLock);
            if (!ok) ::WinHttpCloseHandle(hReq);
            return ok;
        }

        bool IsSlotRequestActive(ApiSyncSlot* slot, HINTERNET expected)
        {
            SLockAcquire(&slot->HttpLock);
            const bool ok = !slot->RequestAborted && !IsApiSyncCanceled(slot) && slot->ActiveRequest == expected;
            SLockRelease(&slot->HttpLock);
            return ok;
        }
#endif

        // Non-blocking invalidation: increments CredGeneration and aborts active WinHTTP requests without blocking on Tasks::Cancel.
        void InvalidateInFlightApiSync()
        {
            if (!g_api) return;
            SAtomicFetchAdd(&g_api->CredGeneration, 1u);
            for (u32 i = 0; i < kApiSyncSlotCount; i++)
            {
                ApiSyncSlot& slot = g_api->Slots[i];
                if (SAtomicLoad(&slot.Busy) == 0) continue;
                SAtomicStore(&slot.CancelRequested, 1u);
#if defined(_WIN32)
                CloseSlotRequest(&slot, nullptr, true);
#endif
            }
            g_api->TaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&g_api->InFlight, 0u);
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

        bool RunOkxSignedGetJson(ApiSyncSlot* slot, HINTERNET hConnect, SArena* arena, const ApiCredentials& creds, const char* pathAscii,
                                 Json::Value* outRoot, SChar* outErrMsg, u32 errCap, bool* outAuthError)
        {
            if (outAuthError) *outAuthError = false;
            if (IsApiSyncCanceled(slot) || !hConnect || !IsStrictlyReadOnlyApiPath(pathAscii)) return false;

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
            DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM;
            if (hReq) ::WinHttpSetOption(hReq, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon));
            if (!hReq || !AttachSlotRequestOrClose(slot, hReq))
            {
                ZeroSensitiveMemory(signB64, sizeof(signB64));
                return false;
            }

            char headersUtf8[640] = {};
            snprintf(headersUtf8, sizeof(headersUtf8),
                     "OK-ACCESS-KEY: %s\r\nOK-ACCESS-SIGN: %s\r\nOK-ACCESS-TIMESTAMP: %s\r\nOK-ACCESS-PASSPHRASE: %s\r\nAccept: "
                     "application/json\r\n",
                     creds.ApiKey, signB64, tsAscii, creds.Passphrase);
            ZeroSensitiveMemory(signB64, sizeof(signB64));

            wchar_t headersW[640] = {};
            ::MultiByteToWideChar(CP_UTF8, 0, headersUtf8, -1, headersW, 640);
            ZeroSensitiveMemory(headersUtf8, sizeof(headersUtf8));

            const BOOL sent = IsSlotRequestActive(slot, hReq)
                                  ? ::WinHttpSendRequest(hReq, headersW, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
                                  : FALSE;
            ZeroSensitiveMemory(headersW, sizeof(headersW));

            bool parsedOk = false;
            if (sent && IsSlotRequestActive(slot, hReq) && ::WinHttpReceiveResponse(hReq, nullptr))
            {
                DWORD statusCode = 0, statusSize = sizeof(statusCode);
                SLockAcquire(&slot->HttpLock);
                if (!slot->RequestAborted && slot->ActiveRequest == hReq)
                    ::WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                          &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
                SLockRelease(&slot->HttpLock);
                if ((statusCode == 401 || statusCode == 403) && outAuthError) *outAuthError = true;

                constexpr u32 maxBytes = 512 * 1024;
                char* body = SArena_PushArrayRaw<char>(arena, maxBytes);
                u32 total = 0;
                for (DWORD avail = 0, got = 0; IsSlotRequestActive(slot, hReq) && total + 4096 < maxBytes;)
                {
                    if (!::WinHttpQueryDataAvailable(hReq, &avail) || avail == 0) break;
                    if (!IsSlotRequestActive(slot, hReq)) break;
                    if (!::WinHttpReadData(hReq, body + total, avail < 4096 ? avail : 4096, &got) || got == 0) break;
                    total += (u32)got;
                }

                if (!IsApiSyncCanceled(slot) && total > 0)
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
                            if (StartsWithAscii(code, "501") && outAuthError) *outAuthError = true;
                            const SChar* msg = Json::AsString(Json::Get(outRoot, S("msg")), S(""));
                            if (outErrMsg && errCap > 0 && !outErrMsg[0])
                                SStr_Format(outErrMsg, errCap, S("OKX [%s] %s"), code, msg ? msg : S("API error"));
                            parsedOk = false;
                        }
                    }
                }

                if (!IsApiSyncCanceled(slot) && (statusCode < 200 || statusCode >= 300))
                {
                    if (outErrMsg && errCap > 0 && !outErrMsg[0]) SStr_Format(outErrMsg, errCap, S("OKX HTTP %u"), (u32)statusCode);
                    parsedOk = false;
                }
                else if (!IsApiSyncCanceled(slot) && !parsedOk && outErrMsg && errCap > 0 && !outErrMsg[0])
                {
                    SStr_Format(outErrMsg, errCap, S("OKX endpoint returned invalid JSON (HTTP %u)"), (u32)statusCode);
                }
            }
            else if (!IsApiSyncCanceled(slot) && outErrMsg && errCap > 0 && !outErrMsg[0])
            {
                SStr_Copy(outErrMsg, errCap, S("Network connection to OKX endpoint failed"));
            }

            CloseSlotRequest(slot, hReq, false);
            return parsedOk;
        }
#endif

        void ApiSyncWorker(void* ctx)
        {
            ApiSyncSlot* slot = (ApiSyncSlot*)ctx;
            SArenaTemp scratch = SArena_BeginScratch();
            SArena* a = scratch.Arena;

            OkxRealSnapshot* snap = SArena_Push<OkxRealSnapshot>(a);
            snap->SpotMakerFee = 0.0008;
            snap->SpotTakerFee = 0.0010;
            snap->SwapMakerFee = 0.0002;
            snap->SwapTakerFee = 0.0005;
            slot->ParseMeta = {};
            slot->ErrorDetail[0] = u'\0';

#if defined(_WIN32)
            SChar credPath[FileSystem::MaxPathLength] = {};
            BuildCredFilePath(slot->AppDataDir, credPath, FileSystem::MaxPathLength);

            ApiCredentials creds = {};
            if (!ReadAndUnprotectCreds(credPath, &creds))
            {
                SStr_Copy(slot->ErrorDetail, S("No saved API credentials"));
                slot->Result = *snap;
                SArena_EndScratch(scratch);
                return;
            }

            snap->HasSavedApiCreds = true;
            BuildMaskedKeyHint(creds.ApiKey, snap->ApiKeyHint, 28);

            HINTERNET hSession = ::WinHttpOpen(L"EndfieldTradeHUD/3.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                               WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession)
            {
                ZeroSensitiveMemory(&creds, sizeof(creds));
                slot->Result = *snap;
                SArena_EndScratch(scratch);
                return;
            }
            ::WinHttpSetTimeouts(hSession, 6000, 6000, 8000, 8000);
            BOOL fastIpv6 = TRUE;
            ::WinHttpSetOption(hSession, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fastIpv6, sizeof(fastIpv6));

            HINTERNET hConnect =
                !IsApiSyncCanceled(slot) ? ::WinHttpConnect(hSession, OkxSiteHostW(slot->Site), INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
            if (hConnect)
            {
                bool authFailed = false;
                auto runStep = [&](const char* path, void (*fnMeta)(const Json::Value*, OkxRealSnapshot*, OkxAccountParseMeta*),
                                   void (*fnSnap)(const Json::Value*, OkxRealSnapshot*))
                {
                    if (authFailed || IsApiSyncCanceled(slot)) return;
                    SArenaTemp stepTmp = SArena_BeginTemp(a);
                    Json::Value doc = {};
                    bool stepAuthErr = false;
                    if (RunOkxSignedGetJson(slot, hConnect, a, creds, path, &doc, slot->ErrorDetail, 128, &stepAuthErr))
                    {
                        if (fnMeta) fnMeta(&doc, snap, &slot->ParseMeta);
                        if (fnSnap) fnSnap(&doc, snap);
                    }
                    else if (stepAuthErr)
                        authFailed = true;
                    SArena_EndTemp(stepTmp);
                };

                runStep("/api/v5/account/balance", ParseOkxRestTradingBalanceJson, nullptr);
                // Short-circuit remaining 5 endpoints immediately if /account/balance failed with an auth/credential error.
                if (!authFailed)
                {
                    runStep("/api/v5/asset/asset-valuation?ccy=USDT", ParseOkxRestAssetValuationJson, nullptr);
                    runStep("/api/v5/asset/balances", ParseOkxRestFundingBalancesJson, nullptr);
                    if (!authFailed && (slot->ParseMeta.GotTradingBalance || slot->ParseMeta.GotFundingBalance))
                    {
                        runStep("/api/v5/account/positions", ParseOkxPositionsJson, nullptr);
                        runStep("/api/v5/account/trade-fee?instType=SWAP", nullptr, ParseOkxSwapFeesJson);
                        runStep("/api/v5/account/trade-fee?instType=SPOT", nullptr, ParseOkxSpotFeesJson);
                    }
                }
                ::WinHttpCloseHandle(hConnect);
            }

            ::WinHttpCloseHandle(hSession);
            ZeroSensitiveMemory(&creds, sizeof(creds));

            snap->Synced = slot->ParseMeta.GotTradingBalance || (slot->ParseMeta.GotValuationTotal && slot->ParseMeta.GotFundingBalance);
            if (snap->Synced) snap->ApiConnected = true;
#endif
            slot->Result = *snap;
            SArena_EndScratch(scratch);
        }

        void ApiSyncDone(void* ctx)
        {
            ApiSyncSlot* slot = (ApiSyncSlot*)ctx;
            ApiSyncState* st = g_api;
            if (st && (slot->JobGeneration == SAtomicLoad(&st->CredGeneration)))
            {
                if (!IsApiSyncCanceled(slot) && st->Engine != nullptr)
                {
                    EngineState* eng = st->Engine;
                    const bool wasSynced = eng->RealOkx.Synced;
                    const u64 nowUs = UI::GetFrameTimeUs();
                    NoteLiveAccountSyncAttempt(nowUs);

                    if (!(slot->IsAutoRefresh && !slot->Result.Synced && wasSynced))
                    {
                        const bool prevHasCreds = eng->RealOkx.HasSavedApiCreds;
                        SChar prevHint[28] = {};
                        SStr_Copy(prevHint, eng->RealOkx.ApiKeyHint);

                        EnrichOkxSnapshotFromMarket(eng, &slot->Result, slot->ParseMeta);
                        FinalizeOkxSnapshotStatus(&slot->Result, eng->Language);
                        if (!slot->Result.Synced && slot->ErrorDetail[0]) SStr_Copy(slot->Result.StatusNote, slot->ErrorDetail);

                        eng->RealOkx = slot->Result;
                        if (!eng->RealOkx.HasSavedApiCreds && prevHasCreds) eng->RealOkx.HasSavedApiCreds = true;
                        if (!eng->RealOkx.ApiKeyHint[0] && prevHint[0]) SStr_Copy(eng->RealOkx.ApiKeyHint, prevHint);
                        const u64 syncSec = nowUs / 1000000ull;
                        eng->RealOkx.LastSyncEpochSec = syncSec > 0 ? syncSec : 1ull;

                        if (eng->RealOkx.Synced)
                        {
                            if (!(slot->IsAutoRefresh && wasSynced))
                                SetApiToast(eng, 2, S("OKX API CONNECTED"), S("OKX API 已连接"), eng->RealOkx.StatusNote,
                                            eng->RealOkx.StatusNote);
                        }
                        else if (!slot->IsAutoRefresh)
                        {
                            const SChar* fallbackEn = S("Check API Key, Secret, Passphrase, IP whitelist, and selected site.");
                            const SChar* fallbackZh = S("请检查 API Key、Secret、Passphrase、IP 白名单与所选站点。");
                            SetApiToast(eng, 3, S("OKX API SYNC FAILED"), S("OKX API 同步失败"),
                                        slot->ErrorDetail[0] ? slot->ErrorDetail : fallbackEn,
                                        slot->ErrorDetail[0] ? slot->ErrorDetail : fallbackZh);
                        }
                    }
                }
                st->TaskHandle = Tasks::InvalidHandle;
                SAtomicStore(&st->InFlight, 0u);
            }

            slot->SlotTaskHandle = Tasks::InvalidHandle;
            SAtomicStore(&slot->Busy, 0u);
        }
    } // namespace

    void ApiInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_api = SArena_Push<ApiSyncState>(permanentArena);
        g_api->Engine = eng;
        g_api->CredGeneration = 1;
        g_api->TaskHandle = Tasks::InvalidHandle;
        for (u32 i = 0; i < kApiSyncSlotCount; i++)
            g_api->Slots[i].SlotTaskHandle = Tasks::InvalidHandle;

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
        if (!g_api) return;
        for (u32 i = 0; i < kApiSyncSlotCount; i++)
        {
            ApiSyncSlot& slot = g_api->Slots[i];
            SAtomicStore(&slot.CancelRequested, 1u);
#if defined(_WIN32)
            CloseSlotRequest(&slot, nullptr, true);
#endif
        }
    }

    void ApiFinishShutdown()
    {
        if (!g_api) return;
        for (u32 i = 0; i < kApiSyncSlotCount; i++)
        {
            ApiSyncSlot& slot = g_api->Slots[i];
            if (Tasks::IsValid(slot.SlotTaskHandle))
            {
                Tasks::Cancel(slot.SlotTaskHandle);
                slot.SlotTaskHandle = Tasks::InvalidHandle;
            }
            SAtomicStore(&slot.Busy, 0u);
        }
        g_api->TaskHandle = Tasks::InvalidHandle;
        SAtomicStore(&g_api->InFlight, 0u);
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
        InvalidateInFlightApiSync();
        ResetLiveAutoSyncState();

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
            eng->RealOkx.Synced = false;
            eng->RealOkx.ApiConnected = false;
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
        InvalidateInFlightApiSync();
        ResetLiveAutoSyncState();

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

    void ApiRequestAccountSync(EngineState* eng, bool isAutoRefresh)
    {
        if (!g_api || !eng) return;
        const u64 nowUs = UI::GetFrameTimeUs();
        NoteLiveAccountSyncAttempt(nowUs);
        if (UI::IsAutomated())
        {
            OkxRealSnapshot& rx = eng->RealOkx;
            rx.ApiConnected = rx.Synced = rx.HasSavedApiCreds = true;
            const u64 syncSec = nowUs / 1000000ull;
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
            if (!isAutoRefresh)
                SetApiToast(eng, 3, S("NO API KEY CONFIGURED"), S("尚未配置 API Key"), S("Save a read-only OKX API Key in Settings first."),
                            S("请先在「设置 → OKX 账户」输入并保存只读 API Key。"));
            return;
        }

        if (!SAtomicCompareExchange(&g_api->InFlight, 0, 1)) return;

        ApiSyncSlot* slot = nullptr;
        for (u32 i = 0; i < kApiSyncSlotCount && !slot; i++)
            if (SAtomicCompareExchange(&g_api->Slots[i].Busy, 0, 1)) slot = &g_api->Slots[i];
        if (!slot)
        {
            SAtomicStore(&g_api->InFlight, 0u);
            return;
        }

        g_api->Engine = eng;
        SAtomicStore(&slot->CancelRequested, 0u);
        slot->JobGeneration = SAtomicLoad(&g_api->CredGeneration);
        slot->IsAutoRefresh = isAutoRefresh;
        slot->Site = eng->Prefs.Site;
        SStr_Copy(slot->AppDataDir, eng->AppDataDir);
        const Tasks::Handle h = Tasks::Submit(ApiSyncWorker, ApiSyncDone, slot);
        slot->SlotTaskHandle = g_api->TaskHandle = h;
        if (!Tasks::IsValid(h))
        {
            SAtomicStore(&slot->Busy, 0u);
            SAtomicStore(&g_api->InFlight, 0u);
        }
    }

    bool ApiIsSyncInFlight()
    {
        return g_api && SAtomicLoad(&g_api->InFlight) != 0;
    }
} // namespace Trade::Bridge::Detail
