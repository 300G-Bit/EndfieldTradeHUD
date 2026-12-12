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
#endif

#include <string.h>
#include <type_traits>

namespace Trade::Bridge::Detail
{
#if defined(_WIN32)
    struct WsEndpointState
    {
        WsBridgeState* Bridge;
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

    struct WsPlatformState
    {
        HANDLE ControlThreadHandle;
        WsEndpointState PublicEp;
        WsEndpointState BusinessEp;
    };

    static_assert(std::is_trivially_destructible_v<WsEndpointState>, "WsEndpointState must remain POD");
    static_assert(std::is_trivially_destructible_v<WsPlatformState>, "WsPlatformState must remain POD");

    namespace
    {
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
            WsBridgeState* bridge = ep->Bridge;
            HINTERNET ws = nullptr;
            SLockAcquire(&ep->HandleLock);
            if (SAtomicLoad(&bridge->StopRequested) == 0) ws = ep->WsHandle;
            SLockRelease(&ep->HandleLock);

            if (!ws) return false;
            const DWORD err = ::WinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)data, (DWORD)len);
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
                if (!SendWsUtf8Locked(ep, payload, len)) return false;
            }
            return true;
        }

        bool SyncEndpointSubscriptions(WsEndpointState* ep)
        {
            WsBridgeState* bridge = ep->Bridge;
            WsSubSet desired = {};
            u32 targetGen = 0;
            SLockAcquire(&bridge->SubLock);
            desired = ep->IsBusiness ? bridge->DesiredBiz : bridge->DesiredPub;
            targetGen = bridge->DesiredGen;
            SLockRelease(&bridge->SubLock);

            SLockAcquire(&ep->SendLock);
            WsSubSet toUnsub = {};
            for (u32 i = 0; i < ep->ActiveSubs.Count; i++)
            {
                if (!SubSetContains(desired, ep->ActiveSubs.Args[i])) toUnsub.Args[toUnsub.Count++] = ep->ActiveSubs.Args[i];
            }

            WsSubSet toSub = {};
            for (u32 i = 0; i < desired.Count; i++)
            {
                if (!SubSetContains(ep->ActiveSubs, desired.Args[i])) toSub.Args[toSub.Count++] = desired.Args[i];
            }

            bool ok = true;
            if (toUnsub.Count > 0) ok = SendSubBatchLocked(ep, "unsubscribe", toUnsub.Args, toUnsub.Count);
            if (ok && toSub.Count > 0) ok = SendSubBatchLocked(ep, "subscribe", toSub.Args, toSub.Count);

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
            WsBridgeState* bridge = ep->Bridge;
            if (SAtomicLoad(&ep->Connected) == 0 || SAtomicLoad(&bridge->StopRequested) != 0) return;

            u32 desiredGen = 0;
            SLockAcquire(&bridge->SubLock);
            desiredGen = bridge->DesiredGen;
            SLockRelease(&bridge->SubLock);

            if (ep->AppliedGen != desiredGen)
            {
                if (!SyncEndpointSubscriptions(ep)) return;
            }

            const u64 nowMs = ::GetTickCount64();
            SLockAcquire(&ep->SendLock);
            if (nowMs > ep->LastActivityMs && (nowMs - ep->LastActivityMs) >= 19000ull)
            {
                SendWsUtf8Locked(ep, "ping", 4);
            }
            SLockRelease(&ep->SendLock);
        }

        DWORD WINAPI WsControlThreadProc(LPVOID param)
        {
            WsBridgeState* bridge = (WsBridgeState*)param;
            while (SAtomicLoad(&bridge->StopRequested) == 0)
            {
                SEventWaitFor(&bridge->ControlWakeEvent, 1000);
                if (SAtomicLoad(&bridge->StopRequested) != 0) break;
                MaybeSendPingAndResubscribe(&bridge->Platform->PublicEp);
                MaybeSendPingAndResubscribe(&bridge->Platform->BusinessEp);
            }
            return 0;
        }

        DWORD WINAPI WsEndpointThreadProc(LPVOID param)
        {
            WsEndpointState* ep = (WsEndpointState*)param;
            WsBridgeState* bridge = ep->Bridge;
            SArena* wsArena = SArena_Create({.Name = ep->IsBusiness ? "okx_ws_biz" : "okx_ws_pub", .Reserve = 8 * 1024 * 1024});

            constexpr u32 maxMsgBytes = 256 * 1024;
            constexpr u32 chunkBytes = 16 * 1024;
            char* msgBuf = SArena_PushArrayRaw<char>(wsArena, maxMsgBytes);
            char* chunkBuf = SArena_PushArrayRaw<char>(wsArena, chunkBytes);

            u32 backoffMs = 1500;

            while (SAtomicLoad(&bridge->StopRequested) == 0)
            {
                ep->ActiveSubs = {};
                ep->AppliedGen = 0;

                HINTERNET hSession = ::WinHttpOpen(L"EndfieldTradeHUD/3.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                                   WINHTTP_NO_PROXY_BYPASS, 0);

                if (hSession)
                {
                    ::WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 35000);
                    BOOL fastIpv6 = TRUE;
                    ::WinHttpSetOption(hSession, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fastIpv6, sizeof(fastIpv6));

                    SLockAcquire(&ep->HandleLock);
                    if (SAtomicLoad(&bridge->StopRequested) != 0)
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
                        if (SAtomicLoad(&bridge->StopRequested) != 0)
                        {
                            SLockRelease(&ep->HandleLock);
                            ::WinHttpCloseHandle(hConn);
                            CloseEndpointHandles(ep);
                            break;
                        }
                        ep->ConnHandle = hConn;
                        SLockRelease(&ep->HandleLock);

                        HINTERNET hReq = ::WinHttpOpenRequest(hConn, L"GET", ep->PathWide, nullptr, WINHTTP_NO_REFERER,
                                                              WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);

                        if (hReq)
                        {
                            DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM;
                            ::WinHttpSetOption(hReq, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon));

                            SLockAcquire(&ep->HandleLock);
                            if (SAtomicLoad(&bridge->StopRequested) != 0)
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
                            if (upgraded) upgraded = ::WinHttpReceiveResponse(hReq, nullptr);

                            if (upgraded && SAtomicLoad(&bridge->StopRequested) == 0)
                            {
                                HINTERNET hWs = ::WinHttpWebSocketCompleteUpgrade(hReq, 0);
                                if (hWs)
                                {
                                    HINTERNET oldReq = nullptr;
                                    SLockAcquire(&ep->HandleLock);
                                    if (SAtomicLoad(&bridge->StopRequested) != 0)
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
                                        SAtomicStore(&bridge->StatusChanged, 1);
                                        NotifyWsUiThread(bridge);

                                        u32 assembledLen = 0;
                                        bool overflowDrop = false;

                                        while (SAtomicLoad(&bridge->StopRequested) == 0)
                                        {
                                            DWORD bytesRead = 0;
                                            WINHTTP_WEB_SOCKET_BUFFER_TYPE bufType = WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
                                            const DWORD err = ::WinHttpWebSocketReceive(hWs, chunkBuf, chunkBytes, &bytesRead, &bufType);
                                            if (err != NO_ERROR) break;

                                            ep->LastActivityMs = ::GetTickCount64();
                                            if (bufType == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;

                                            if (bufType == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE ||
                                                bufType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                                            {
                                                if (!overflowDrop && assembledLen + bytesRead < maxMsgBytes)
                                                {
                                                    if (bytesRead > 0) memcpy(msgBuf + assembledLen, chunkBuf, bytesRead);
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
                if (SAtomicLoad(&bridge->StopRequested) == 0)
                {
                    SLockAcquire(&ep->SendLock);
                    CloseEndpointHandles(ep);
                    SLockRelease(&ep->SendLock);
                    if (wasConnected)
                    {
                        SAtomicStore(&bridge->StatusChanged, 1);
                        NotifyWsUiThread(bridge);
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
    } // namespace

    void WsPlatformInitialize(SArena* permanentArena, WsBridgeState* ws)
    {
        WsPlatformState* plat = SArena_Push<WsPlatformState>(permanentArena);
        ws->Platform = plat;

        plat->PublicEp.Bridge = ws;
        plat->PublicEp.PathWide = L"/ws/v5/public";
        plat->PublicEp.IsBusiness = false;

        plat->BusinessEp.Bridge = ws;
        plat->BusinessEp.PathWide = L"/ws/v5/business";
        plat->BusinessEp.IsBusiness = true;

        plat->PublicEp.ThreadHandle = ::CreateThread(nullptr, 128 * 1024, WsEndpointThreadProc, &plat->PublicEp, 0, nullptr);
        plat->BusinessEp.ThreadHandle = ::CreateThread(nullptr, 128 * 1024, WsEndpointThreadProc, &plat->BusinessEp, 0, nullptr);
        plat->ControlThreadHandle = ::CreateThread(nullptr, 64 * 1024, WsControlThreadProc, ws, 0, nullptr);
    }

    void WsPlatformShutdown(WsBridgeState* ws)
    {
        if (!ws || !ws->Platform) return;
        WsPlatformState* plat = ws->Platform;

        SEventSignal(&plat->PublicEp.StopEvent);
        SEventSignal(&plat->BusinessEp.StopEvent);
        CloseEndpointHandles(&plat->PublicEp);
        CloseEndpointHandles(&plat->BusinessEp);

        HANDLE threads[3] = {};
        u32 threadCount = 0;
        if (plat->PublicEp.ThreadHandle) threads[threadCount++] = plat->PublicEp.ThreadHandle;
        if (plat->BusinessEp.ThreadHandle) threads[threadCount++] = plat->BusinessEp.ThreadHandle;
        if (plat->ControlThreadHandle) threads[threadCount++] = plat->ControlThreadHandle;

        if (threadCount > 0) ::WaitForMultipleObjects(threadCount, threads, TRUE, 300);

        if (plat->PublicEp.ThreadHandle)
        {
            ::CloseHandle(plat->PublicEp.ThreadHandle);
            plat->PublicEp.ThreadHandle = nullptr;
        }
        if (plat->BusinessEp.ThreadHandle)
        {
            ::CloseHandle(plat->BusinessEp.ThreadHandle);
            plat->BusinessEp.ThreadHandle = nullptr;
        }
        if (plat->ControlThreadHandle)
        {
            ::CloseHandle(plat->ControlThreadHandle);
            plat->ControlThreadHandle = nullptr;
        }
    }

    bool WsPlatformIsPublicConnected(const WsBridgeState* ws)
    {
        return ws && ws->Platform && SAtomicLoad(&ws->Platform->PublicEp.Connected) != 0;
    }

    bool WsPlatformIsBusinessConnected(const WsBridgeState* ws)
    {
        return ws && ws->Platform && SAtomicLoad(&ws->Platform->BusinessEp.Connected) != 0;
    }
#else
    struct WsPlatformState
    {
        u8 Unused;
    };

    void WsPlatformInitialize(SArena*, WsBridgeState*)
    {
    }
    void WsPlatformShutdown(WsBridgeState*)
    {
    }
    bool WsPlatformIsPublicConnected(const WsBridgeState*)
    {
        return false;
    }
    bool WsPlatformIsBusinessConnected(const WsBridgeState*)
    {
        return false;
    }
#endif
} // namespace Trade::Bridge::Detail
