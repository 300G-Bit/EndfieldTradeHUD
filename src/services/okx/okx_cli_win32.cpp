#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <type_traits>

namespace Trade::Bridge::Detail
{
    namespace
    {
        struct CliSyncJob
        {
            EngineState* Engine;
            u32 InFlight;
            CliProcControl Proc;
            CliExecResult Exec;
            u8 AuthState; // 0=other/logged_in, 1=pending, 2=not_logged_in
            bool IsAutoRefresh;
            OkxAccountParseMeta ParseMeta;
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

        static_assert(std::is_trivially_destructible_v<CliSyncJob>, "CliSyncJob must remain POD");
        static_assert(std::is_trivially_destructible_v<CliOAuthJob>, "CliOAuthJob must remain POD");

        CliSyncJob* g_cliJob = nullptr;
        CliOAuthJob* g_oauthJob = nullptr;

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

        void CliSyncWorker(void* ctx)
        {
            CliSyncJob* job = (CliSyncJob*)ctx;
            job->Exec = {};
            job->AuthState = 0;
            job->ParseMeta = {};
            SArenaTemp scratch = SArena_BeginScratch();
            SArena* a = scratch.Arena;
            OkxRealSnapshot* snap = SArena_Push<OkxRealSnapshot>(a);
            snap->SpotMakerFee = 0.0008;
            snap->SpotTakerFee = 0.0010;
            snap->SwapMakerFee = 0.0002;
            snap->SwapTakerFee = 0.0005;

            CliExecResult ex = {};
            bool stopEarly = false;
            {
                SArenaTemp stepTmp = SArena_BeginTemp(a);
                Json::Value v = {};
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
                    {
                        job->AuthState = 2;
                    }
                }
                else
                {
                    job->Exec = ex;
                    stopEarly = (ex.Status == CliExecStatus::Canceled || ex.Status == CliExecStatus::NotInstalled);
                }
                SArena_EndTemp(stepTmp);
            }

            if (!stopEarly && !IsCliProcCanceled(&job->Proc))
            {
                SArenaTemp stepTmp = SArena_BeginTemp(a);
                Json::Value v = {};
                if (RunOkxReadOnlyJson(&job->Proc, a, S("account balance-all --json"), &v, &ex, 15000u) && Json::IsObject(&v) &&
                    ex.ExitCode == 0 && !Json::Get(&v, S("error")))
                {
                    ParseOkxBalanceAllJson(&v, snap, &job->ParseMeta);
                    if (snap->Synced) job->Exec.Status = CliExecStatus::Ok;
                }
                else if (ex.Status == CliExecStatus::NotInstalled || job->Exec.Status == CliExecStatus::Ok)
                {
                    job->Exec = ex;
                }
                else if (!job->Exec.ErrorSummary[0] && ex.ErrorSummary[0])
                {
                    SStr_Copy(job->Exec.ErrorSummary, ex.ErrorSummary);
                }
                SArena_EndTemp(stepTmp);
            }

            if (!stopEarly && (snap->Synced || snap->CliLoggedIn) && !IsCliProcCanceled(&job->Proc))
            {
                {
                    SArenaTemp stepTmp = SArena_BeginTemp(a);
                    Json::Value v = {};
                    if (RunOkxReadOnlyJson(&job->Proc, a, S("account positions --json"), &v, &ex, 15000u) && ex.ExitCode == 0)
                        ParseOkxPositionsJson(&v, snap, &job->ParseMeta);
                    SArena_EndTemp(stepTmp);
                }
                if (!IsCliProcCanceled(&job->Proc))
                {
                    SArenaTemp stepTmp = SArena_BeginTemp(a);
                    Json::Value v = {};
                    if (RunOkxReadOnlyJson(&job->Proc, a, S("account fees --instType SWAP --json"), &v, &ex, 15000u) && ex.ExitCode == 0)
                        ParseOkxSwapFeesJson(&v, snap);
                    SArena_EndTemp(stepTmp);
                }
                if (!IsCliProcCanceled(&job->Proc))
                {
                    SArenaTemp stepTmp = SArena_BeginTemp(a);
                    Json::Value v = {};
                    if (RunOkxReadOnlyJson(&job->Proc, a, S("account fees --instType SPOT --json"), &v, &ex, 15000u) && ex.ExitCode == 0)
                        ParseOkxSpotFeesJson(&v, snap);
                    SArena_EndTemp(stepTmp);
                }
            }

            if (!IsCliProcCanceled(&job->Proc)) job->Result = *snap;
            SArena_EndScratch(scratch);
        }

        void CliSyncDone(void* ctx)
        {
            CliSyncJob* job = (CliSyncJob*)ctx;
            if (!IsCliProcCanceled(&job->Proc) && job->Exec.Status != CliExecStatus::Canceled && job->Engine != nullptr)
            {
                EngineState* eng = job->Engine;
                OkxRealSnapshot& rx = eng->RealOkx;
                const bool isEn = (eng->Language == UiLang::EnUS);
                const bool wasSynced = rx.Synced;
                const u64 nowUs = UI::GetFrameTimeUs();
                NoteLiveAccountSyncAttempt(nowUs);

                if (job->IsAutoRefresh && !job->Result.Synced && wasSynced)
                {
                    // Transient 30s background refresh failure: keep existing synced snapshot intact and retry cleanly in 30s.
                    job->TaskHandle = Tasks::InvalidHandle;
                    SAtomicStore(&job->InFlight, 0);
                    return;
                }

                EnrichOkxSnapshotFromMarket(eng, &job->Result, job->ParseMeta);
                FinalizeOkxSnapshotStatus(&job->Result, eng->Language);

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
                {
                    job->Result.OAuthLoginPending = false;
                }
                rx = job->Result;
                const u64 syncSec = nowUs / 1000000ull;
                rx.LastSyncEpochSec = syncSec > 0 ? syncSec : 1ull;
                if (rx.Synced)
                {
                    if (!(job->IsAutoRefresh && wasSynced))
                    {
                        eng->PendingToastKind = 2;
                        SStr_Copy(eng->LastToastTitle, isEn ? S("OKX ACCOUNT CONNECTED") : S("OKX 账户已连接"));
                        SStr_Copy(eng->LastToastMsg, rx.StatusNote);
                    }
                }
                else
                {
                    SChar failTitle[80] = {};
                    FormatCliFailure(job->Exec, job->AuthState, isEn, failTitle, 80, rx.StatusNote, 160);
                    if (!job->IsAutoRefresh)
                    {
                        eng->PendingToastKind = 3;
                        SStr_Copy(eng->LastToastTitle, failTitle);
                        SStr_Copy(eng->LastToastMsg, rx.StatusNote);
                    }
                }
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
            if (!IsCliProcCanceled(&ojob->Proc) && ojob->Exec.Status != CliExecStatus::Canceled && ojob->Engine != nullptr)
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
        if (g_oauthJob) TerminateActiveCliJobTree(&g_oauthJob->Proc);
        if (g_cliJob) TerminateActiveCliJobTree(&g_cliJob->Proc);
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
        if (g_oauthJob) SAtomicStore(&g_oauthJob->InFlight, 0);
        if (g_cliJob) SAtomicStore(&g_cliJob->InFlight, 0);
    }

    void CliRequestReadOnlySync(EngineState* eng, bool isAutoRefresh)
    {
        if (!g_cliJob || !eng) return;
        const u64 nowUs = UI::GetFrameTimeUs();
        NoteLiveAccountSyncAttempt(nowUs);
        if (UI::IsAutomated())
        {
            OkxRealSnapshot& rx = eng->RealOkx;
            rx.CliLoggedIn = rx.Synced = true;
            const u64 syncSec = nowUs / 1000000ull;
            rx.LastSyncEpochSec = syncSec > 0 ? syncSec : 1ull;
            rx.SpotMakerFee = 0.0008;
            rx.SpotTakerFee = 0.0010;
            rx.SwapMakerFee = 0.0002;
            rx.SwapTakerFee = 0.0005;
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
            g_cliJob->IsAutoRefresh = isAutoRefresh;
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
} // namespace Trade::Bridge::Detail
