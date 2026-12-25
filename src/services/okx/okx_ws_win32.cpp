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
        HINTERNET ReqHandle;
        HINTERNET WsHandle;
        bool Closing;
        HANDLE ThreadHandle;
        SEvent StopEvent;
        u32 Connected;
        u32 AppliedGen;
        u32 LastRecvTickMs;
        u32 LastPingTickMs;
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
        void AbortEndpointHandles(WsEndpointState* ep)
        {
            HINTERNET ws = nullptr;
            HINTERNET req = nullptr;

            SLockAcquire(&ep->HandleLock);
            ep->Closing = true;
            ws = ep->WsHandle;
            ep->WsHandle = nullptr;
            req = ep->ReqHandle;
            ep->ReqHandle = nullptr;
            SLockRelease(&ep->HandleLock);

            if (ws) ::WinHttpCloseHandle(ws);
            if (req) ::WinHttpCloseHandle(req);
        }

        bool InstallReqHandleOrClose(WsEndpointState* ep, HINTERNET hReq)
        {
            SLockAcquire(&ep->HandleLock);
            if (SAtomicLoad(&ep->Bridge->StopRequested) != 0)
            {
                SLockRelease(&ep->HandleLock);
                ::WinHttpCloseHandle(hReq);
                return false;
            }
            ep->Closing = false;
            ep->ReqHandle = hReq;
            SLockRelease(&ep->HandleLock);
            return true;
        }

        bool IsReqHandleActive(WsEndpointState* ep, HINTERNET expected)
        {
            SLockAcquire(&ep->HandleLock);
            const bool active = !ep->Closing && SAtomicLoad(&ep->Bridge->StopRequested) == 0 && ep->ReqHandle == expected;
            SLockRelease(&ep->HandleLock);
            return active;
        }

        bool PromoteReqToWsHandleOrClose(WsEndpointState* ep, HINTERNET expectedReq, HINTERNET hWs)
        {
            HINTERNET oldReq = nullptr;
            SLockAcquire(&ep->HandleLock);
            if (ep->Closing || SAtomicLoad(&ep->Bridge->StopRequested) != 0 || ep->ReqHandle != expectedReq)
            {
                SLockRelease(&ep->HandleLock);
                ::WinHttpCloseHandle(hWs);
                return false;
            }
            oldReq = ep->ReqHandle;
            ep->ReqHandle = nullptr;
            ep->WsHandle = hWs;
            SLockRelease(&ep->HandleLock);

            if (oldReq) ::WinHttpCloseHandle(oldReq);
            return true;
        }

        bool IsWsHandleActive(WsEndpointState* ep, HINTERNET expected)
        {
            SLockAcquire(&ep->HandleLock);
            const bool active = !ep->Closing && SAtomicLoad(&ep->Bridge->StopRequested) == 0 && ep->WsHandle == expected;
            SLockRelease(&ep->HandleLock);
            return active;
        }

        bool SendWsUtf8Locked(WsEndpointState* ep, const char* data, u32 len)
        {
            WsBridgeState* bridge = ep->Bridge;
            HINTERNET ws = nullptr;
            SLockAcquire(&ep->HandleLock);
            if (!ep->Closing && SAtomicLoad(&bridge->StopRequested) == 0) ws = ep->WsHandle;
            SLockRelease(&ep->HandleLock);

            if (!ws) return false;
            const DWORD err = ::WinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)data, (DWORD)len);
            return err == NO_ERROR;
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
            if (ep->AppliedGen == targetGen)
            {
                SLockRelease(&ep->SendLock);
                return true;
            }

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

        bool ResubscribeActiveBooksIfRequested(WsEndpointState* ep)
        {
            if (ep->IsBusiness || SAtomicExchange(&ep->Bridge->BookResyncRequested, 0u) == 0) return true;
            SLockAcquire(&ep->SendLock);
            WsSubSet bookSubs = {};
            for (u32 i = 0; i < ep->ActiveSubs.Count; i++)
            {
                if (strcmp(ep->ActiveSubs.Args[i].Channel, "books") == 0) bookSubs.Args[bookSubs.Count++] = ep->ActiveSubs.Args[i];
            }
            bool ok = true;
            if (bookSubs.Count > 0)
            {
                ResetWsL2Book(ep->Bridge);
                ok = SendSubBatchLocked(ep, "unsubscribe", bookSubs.Args, bookSubs.Count) &&
                     SendSubBatchLocked(ep, "subscribe", bookSubs.Args, bookSubs.Count);
            }
            SLockRelease(&ep->SendLock);
            return ok;
        }

        void MaybeSendPingAndResubscribe(WsEndpointState* ep)
        {
            WsBridgeState* bridge = ep->Bridge;
            if (SAtomicLoad(&ep->Connected) == 0 || SAtomicLoad(&bridge->StopRequested) != 0) return;

            if (!SyncEndpointSubscriptions(ep) || !ResubscribeActiveBooksIfRequested(ep))
            {
                SLockAcquire(&ep->SendLock);
                AbortEndpointHandles(ep);
                SLockRelease(&ep->SendLock);
                return;
            }

            // Sample atomic timestamps BEFORE GetTickCount64() and clamp signed modular delta so concurrent WS receives never underflow.
            const u32 lastRecv = SAtomicLoad(&ep->LastRecvTickMs);
            const u32 lastPing = SAtomicLoad(&ep->LastPingTickMs);
            const u32 nowTick32 = (u32)::GetTickCount64();
            const i32 rawIdleMs = (i32)(nowTick32 - lastRecv);
            const u32 idleRecvMs = rawIdleMs > 0 ? (u32)rawIdleMs : 0u;
            if (idleRecvMs >= 22000u)
            {
                // Inbound silence persisted 7s past our 15s ping: force reconnect & immediate REST fallback
                SLockAcquire(&ep->SendLock);
                AbortEndpointHandles(ep);
                SLockRelease(&ep->SendLock);
                return;
            }

            if (idleRecvMs >= 15000u)
            {
                const i32 rawPingMs = (i32)(nowTick32 - lastPing);
                const u32 sincePingMs = rawPingMs > 0 ? (u32)rawPingMs : 0u;
                if (sincePingMs >= 7000u)
                {
                    SLockAcquire(&ep->SendLock);
                    if (SendWsUtf8Locked(ep, "ping", 4))
                    {
                        SAtomicStore(&ep->LastPingTickMs, (u32)::GetTickCount64());
                    }
                    else
                    {
                        AbortEndpointHandles(ep);
                    }
                    SLockRelease(&ep->SendLock);
                }
            }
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
            ReleaseWsBridgeState(bridge);
            return 0;
        }

        DWORD WINAPI WsEndpointThreadProc(LPVOID param)
        {
            WsEndpointState* ep = (WsEndpointState*)param;
            WsBridgeState* bridge = ep->Bridge;
            SArena* wsArena = SArena_Create({
                .Name = ep->IsBusiness ? "okx_ws_biz" : "okx_ws_pub",
                .Reserve = 8 * 1024 * 1024,
                .Flags = SArenaFlag::Untracked,
            });

            constexpr u32 maxMsgBytes = 256 * 1024;
            constexpr u32 chunkBytes = 16 * 1024;
            char* msgBuf = SArena_PushArrayRaw<char>(wsArena, maxMsgBytes);
            char* chunkBuf = SArena_PushArrayRaw<char>(wsArena, chunkBytes);

            u32 backoffMs = 300;

            while (SAtomicLoad(&bridge->StopRequested) == 0)
            {
                SLockAcquire(&ep->SendLock);
                ep->ActiveSubs = {};
                ep->AppliedGen = 0;
                SLockRelease(&ep->SendLock);
                if (!ep->IsBusiness)
                {
                    SAtomicStore(&bridge->BookResyncRequested, 0u);
                    ResetWsL2Book(bridge);
                }

                HINTERNET hSession = ::WinHttpOpen(L"ObsidianDraft/3.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                                   WINHTTP_NO_PROXY_BYPASS, 0);
                HINTERNET hConn = nullptr;

                if (hSession)
                {
                    ::WinHttpSetTimeouts(hSession, 6000, 6000, 8000, 25000);
                    BOOL fastIpv6 = TRUE;
                    ::WinHttpSetOption(hSession, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fastIpv6, sizeof(fastIpv6));

                    if (SAtomicLoad(&bridge->StopRequested) == 0) hConn = ::WinHttpConnect(hSession, L"ws.okx.com", 8443, 0);
                    if (hConn && SAtomicLoad(&bridge->StopRequested) == 0)
                    {
                        HINTERNET hReq = ::WinHttpOpenRequest(hConn, L"GET", ep->PathWide, nullptr, WINHTTP_NO_REFERER,
                                                              WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                        if (hReq)
                        {
                            DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM;
                            ::WinHttpSetOption(hReq, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon));
                            BOOL upgraded = ::WinHttpSetOption(hReq, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0);
                            if (!upgraded || !InstallReqHandleOrClose(ep, hReq))
                            {
                                if (!upgraded) ::WinHttpCloseHandle(hReq);
                            }
                            else
                            {
                                if (IsReqHandleActive(ep, hReq))
                                    upgraded =
                                        ::WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
                                else
                                    upgraded = FALSE;

                                if (upgraded && IsReqHandleActive(ep, hReq))
                                    upgraded = ::WinHttpReceiveResponse(hReq, nullptr);
                                else
                                    upgraded = FALSE;

                                HINTERNET hWs = nullptr;
                                if (upgraded && IsReqHandleActive(ep, hReq)) hWs = ::WinHttpWebSocketCompleteUpgrade(hReq, 0);

                                if (hWs && PromoteReqToWsHandleOrClose(ep, hReq, hWs))
                                {
                                    const u32 initTick32 = (u32)::GetTickCount64();
                                    SAtomicStore(&ep->LastRecvTickMs, initTick32);
                                    SAtomicStore(&ep->LastPingTickMs, initTick32);

                                    if (SyncEndpointSubscriptions(ep))
                                    {
                                        backoffMs = 300;
                                        SAtomicStore(&ep->Connected, 1);
                                        SAtomicStore(&bridge->StatusChanged, 1);
                                        NotifyWsUiThread(bridge);

                                        u32 assembledLen = 0;
                                        bool overflowDrop = false;

                                        while (IsWsHandleActive(ep, hWs))
                                        {
                                            DWORD bytesRead = 0;
                                            WINHTTP_WEB_SOCKET_BUFFER_TYPE bufType = WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
                                            const DWORD err = ::WinHttpWebSocketReceive(hWs, chunkBuf, chunkBytes, &bytesRead, &bufType);
                                            if (err != NO_ERROR) break;

                                            SAtomicStore(&ep->LastRecvTickMs, (u32)::GetTickCount64());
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
                                                        ParseAndStageWsMessage(bridge, wsArena, msgBuf, assembledLen);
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
                SLockAcquire(&ep->SendLock);
                AbortEndpointHandles(ep);
                SLockRelease(&ep->SendLock);

                if (hConn) ::WinHttpCloseHandle(hConn);
                if (hSession) ::WinHttpCloseHandle(hSession);

                if (SAtomicLoad(&bridge->StopRequested) == 0)
                {
                    if (wasConnected)
                    {
                        SAtomicStore(&bridge->StatusChanged, 1);
                        NotifyWsUiThread(bridge);
                    }
                    SEventWaitFor(&ep->StopEvent, backoffMs);
                    if (backoffMs < 800)
                        backoffMs = 800;
                    else if (backoffMs < 1800)
                        backoffMs = 1800;
                    else if (backoffMs < 3500)
                        backoffMs = 3500;
                    else
                        backoffMs = 5000;
                }
                else
                {
                    break;
                }
            }

            SArena_Release(wsArena);
            ReleaseWsBridgeState(bridge);
            return 0;
        }
    } // namespace

    void WsPlatformInitialize(SArena* stateArena, WsBridgeState* ws)
    {
        WsPlatformState* plat = SArena_Push<WsPlatformState>(stateArena);
        ws->Platform = plat;

        plat->PublicEp.Bridge = ws;
        plat->PublicEp.PathWide = L"/ws/v5/public";
        plat->PublicEp.IsBusiness = false;

        plat->BusinessEp.Bridge = ws;
        plat->BusinessEp.PathWide = L"/ws/v5/business";
        plat->BusinessEp.IsBusiness = true;

        RetainWsBridgeState(ws);
        plat->PublicEp.ThreadHandle = ::CreateThread(nullptr, 128 * 1024, WsEndpointThreadProc, &plat->PublicEp, 0, nullptr);
        if (!plat->PublicEp.ThreadHandle) ReleaseWsBridgeState(ws);

        RetainWsBridgeState(ws);
        plat->BusinessEp.ThreadHandle = ::CreateThread(nullptr, 128 * 1024, WsEndpointThreadProc, &plat->BusinessEp, 0, nullptr);
        if (!plat->BusinessEp.ThreadHandle) ReleaseWsBridgeState(ws);

        RetainWsBridgeState(ws);
        plat->ControlThreadHandle = ::CreateThread(nullptr, 64 * 1024, WsControlThreadProc, ws, 0, nullptr);
        if (!plat->ControlThreadHandle) ReleaseWsBridgeState(ws);
    }

    void WsPlatformShutdown(WsBridgeState* ws)
    {
        if (!ws || !ws->Platform) return;
        WsPlatformState* plat = ws->Platform;

        SAtomicStore(&ws->StopRequested, 1u);
        SEventSignal(&ws->ControlWakeEvent);
        SEventSignal(&plat->PublicEp.StopEvent);
        SEventSignal(&plat->BusinessEp.StopEvent);

        // Let the control thread exit first in steady state (< 1 ms) so SendWsUtf8Locked never races with WinHttpCloseHandle;
        // if a send is blocked on a stalled TCP window beyond 25 ms, aborting endpoint handles below immediately unblocks it.
        if (plat->ControlThreadHandle) ::WaitForSingleObject(plat->ControlThreadHandle, 25);

        AbortEndpointHandles(&plat->PublicEp);
        AbortEndpointHandles(&plat->BusinessEp);

        HANDLE threads[3] = {};
        u32 threadCount = 0;
        if (plat->PublicEp.ThreadHandle) threads[threadCount++] = plat->PublicEp.ThreadHandle;
        if (plat->BusinessEp.ThreadHandle) threads[threadCount++] = plat->BusinessEp.ThreadHandle;
        if (plat->ControlThreadHandle) threads[threadCount++] = plat->ControlThreadHandle;

        if (threadCount > 0) ::WaitForMultipleObjects(threadCount, threads, TRUE, 450);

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
