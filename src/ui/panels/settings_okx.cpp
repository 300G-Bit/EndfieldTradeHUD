#include "ui/panels/settings_internal.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/endfield_theme.h"

namespace Trade::Panels::SettingsDetail
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        const SChar* SiteLabel(Trade::OkxSite site)
        {
            switch (site)
            {
            case Trade::OkxSite::Eea:
                return S("EEA (my.okx.com)");
            case Trade::OkxSite::Us:
                return S("US (app.okx.com)");
            case Trade::OkxSite::Tr:
                return S("TR (tr.okx.com)");
            case Trade::OkxSite::Global:
            default:
                return S("Global (okx.com)");
            }
        }

        const SChar* SiteApiPortalUrl(Trade::OkxSite site)
        {
            switch (site)
            {
            case Trade::OkxSite::Eea:
                return S("https://my.okx.com/account/my-api");
            case Trade::OkxSite::Us:
                return S("https://app.okx.com/account/my-api");
            case Trade::OkxSite::Tr:
                return S("https://tr.okx.com/account/my-api");
            case Trade::OkxSite::Global:
            default:
                return S("https://www.okx.com/account/my-api");
            }
        }
    } // namespace

    // =========================================================================
    // Category 2: OKX Account Connection (Non-Expiring Read-Only API Key + In-App OAuth Login)
    // =========================================================================
    void BuildOkxAccountSettingsPane(AppState* state, Trade::UiLang lang)
    {
        const Trade::OkxRealSnapshot& live = state->Engine.RealOkx;
        const bool syncing = Trade::Bridge::IsOkxSyncInFlight();
        const bool oauthBusy = Trade::Bridge::IsOkxOAuthInFlight();
        const bool useApiKey = (state->Engine.Prefs.AuthMode == Trade::OkxAuthMode::ApiKey);

        BuildSettingSectionHeader(
            S("hdr_okx"), I18n::SettingsLiveStatusLabel(lang),
            Trade::Tr(lang, S("支持「只读 API Key（永不过期、Windows DPAPI 加密）」与「应用内浏览器 OAuth 登录」两种方式"),
                      S("Connect via non-expiring Read-Only API Key (Windows DPAPI encrypted) or in-app OKX CLI browser OAuth")));

        // 1. Live Connection Summary Banner
        UI::BeginContainer(S("live_status_card"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Padding(UI::Padding(12, 16))
                                                      .Column()
                                                      .Gap(8)
                                                      .BackgroundColor(Endfield::WellBg())
                                                      .Border(UI::Border(1, 1, 1, 3))
                                                      .BorderColor(live.Synced ? Endfield::PositiveBorder() : Endfield::CyanBorder()));
        {
            UI::BeginContainer(S("st_top"), UI::ElementOptions{}
                                                .Width(UI::SizeFill())
                                                .Row()
                                                .AlignItems(UI::AlignItems::Center)
                                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                .Gap(12));
            {
                UI::BeginContainer(S("st_txts"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(3));
                {
                    UI::Text(S("note"), FrameText(live.StatusNote),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(12)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(live.StatusNote, true))
                                 .FontColor(live.Synced ? Endfield::PositiveText() : Endfield::TitleText())
                                 .TextWrap(UI::TextWrap::Wrap));

                    SChar vals[128];
                    if (Trade::IsZh(lang))
                        SStr_Format(vals, S("总估值 %.2f USDT  ·  交易账户 %.2f  ·  资金账户 %.2f  ·  持仓 %u"), live.TotalValuationUsdt,
                                    live.TradingEquityUsdt, live.FundingTotalUsdt, live.PositionCount);
                    else
                        SStr_Format(vals, S("TOTAL %.2f USDT  ·  TRADING %.2f  ·  FUNDING %.2f  ·  POS %u"), live.TotalValuationUsdt,
                                    live.TradingEquityUsdt, live.FundingTotalUsdt, live.PositionCount);
                    UI::Text(S("vals"), FrameText(vals),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(11)
                                 .FontFamily(Endfield::FontForText(vals, true))
                                 .FontColor(Endfield::SteelText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                UI::EndContainer();

                if (UI::Button::Build(S("btn_live_check_okx"), FrameText(I18n::SettingsLiveCheckBtn(lang, syncing)),
                                      UI::Button::Options{}
                                          .FlexShrink(0)
                                          .Small()
                                          .Outline()
                                          .KeyboardFocusable(false)
                                          .Leading(UI::Button::Affix{}.Icon(Icons::Id::Sync))
                                          .Disabled(syncing))
                        .Activated())
                {
                    Trade::Bridge::RequestOkxAccountSync(&state->Engine);
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();

        // 2. Authentication Method Selector Card
        BeginSettingRowCard(S("card_auth_mode"), Icons::Id::Permissions, Trade::Tr(lang, S("认证方式"), S("Authentication Method")),
                            Trade::Tr(lang, S("只读 API Key 不会因久未登录过期；CLI OAuth 适合本机已有 okx 命令行环境"),
                                      S("Read-Only API Key never expires from inactivity; CLI OAuth uses local okx browser device flow")));
        {
            if (BuildToolbarPill(S("btn_auth_api"), Trade::Tr(lang, S("只读 API Key (推荐)"), S("API Key (Recommended)")), useApiKey, false,
                                 28, 11, 11))
            {
                if (!useApiKey)
                {
                    state->Engine.Prefs.AuthMode = Trade::OkxAuthMode::ApiKey;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
            if (BuildToolbarPill(S("btn_auth_oauth"), Trade::Tr(lang, S("CLI 浏览器登录"), S("CLI OAuth")), !useApiKey, false, 28, 11, 11))
            {
                if (useApiKey)
                {
                    state->Engine.Prefs.AuthMode = Trade::OkxAuthMode::CliOAuth;
                    Trade::SaveEngineState(&state->Engine);
                }
            }
        }
        EndSettingRowCard();

        // 3. Regional OKX Site Selector Card
        BeginSettingRowCard(S("card_okx_site"), Icons::Id::World, Trade::Tr(lang, S("OKX 服务站点"), S("OKX Region Endpoint")),
                            Trade::Tr(lang, S("与创建 API Key 或 OAuth 账号所属站点保持一致"),
                                      S("Match the regional OKX site where your account and API key are registered")));
        {
            for (u32 s = 0; s < 4; s++)
            {
                const auto site = (Trade::OkxSite)s;
                SChar sid[24];
                SStr_Format(sid, S("btn_okx_site_%u"), s);
                const SChar* shortLbl = s == 0 ? S("Global") : (s == 1 ? S("EEA") : (s == 2 ? S("US") : S("TR")));
                if (BuildToolbarPill(UI::CopyFrameText(sid), shortLbl, state->Engine.Prefs.Site == site, false, 26, 9, 10))
                {
                    if (state->Engine.Prefs.Site != site)
                    {
                        state->Engine.Prefs.Site = site;
                        state->Engine.RealOkx.Synced = false;
                        state->Engine.RealOkx.OAuthLoginPending = false;
                        state->Engine.RealOkx.OAuthCode[0] = u'\0';
                        Trade::SaveEngineState(&state->Engine);
                    }
                }
            }
        }
        EndSettingRowCard();

        // 4. Conditional Auth Credentials / Browser OAuth Panel
        if (useApiKey)
        {
            BeginSettingBlockCard(
                S("card_api_creds"), Icons::Id::Lock, Trade::Tr(lang, S("OKX 只读 API Key 配置"), S("OKX Read-Only API Key Credentials")),
                Trade::Tr(
                    lang, S("请在 OKX 官网 API 管理中仅勾选「读取」权限（勿勾选交易/提现）。凭证经 Windows DPAPI 加密后存储在本机。"),
                    S("Create an OKX API Key with Read permission only (never Trade/Withdraw). Encrypted locally via Windows DPAPI.")));
            {
                if (live.HasSavedApiCreds && live.ApiKeyHint[0])
                {
                    SChar savedInfo[128];
                    if (Trade::IsZh(lang))
                        SStr_Format(savedInfo, S("当前已保存加密凭证：%s   ·   站点：%s"), live.ApiKeyHint,
                                    SiteLabel(state->Engine.Prefs.Site));
                    else
                        SStr_Format(savedInfo, S("Saved encrypted key: %s   ·   Site: %s"), live.ApiKeyHint,
                                    SiteLabel(state->Engine.Prefs.Site));

                    UI::BeginContainer(S("saved_key_bar"), UI::ElementOptions{}
                                                               .Width(UI::SizeFill())
                                                               .Padding(UI::Padding(7, 10))
                                                               .Row()
                                                               .AlignItems(UI::AlignItems::Center)
                                                               .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                               .Gap(8)
                                                               .BackgroundColor(Endfield::WellBg())
                                                               .Border(UI::Border(1))
                                                               .BorderColor(Endfield::SubtleRingColor()));
                    {
                        UI::Text(S("hint"), FrameText(savedInfo),
                                 UI::TextOptions{}
                                     .FlexShrink(1)
                                     .MinWidth(UI::SizePixels(0))
                                     .FontSize(11)
                                     .FontFamily(Endfield::FontForText(savedInfo, true))
                                     .FontColor(Endfield::PositiveText())
                                     .TextWrap(UI::TextWrap::Wrap));

                        if (UI::Button::Build(S("btn_api_clear"), FrameText(Trade::Tr(lang, S("清除本地凭证"), S("Clear Saved Key"))),
                                              UI::Button::Options{}.FlexShrink(0).Small().Ghost().KeyboardFocusable(false).Leading(
                                                  UI::Button::Affix{}.Icon(Icons::Id::Delete)))
                                .Activated())
                        {
                            Trade::Bridge::ClearOkxApiCredentials(&state->Engine);
                        }
                    }
                    UI::EndContainer();
                }

                // API Key / Secret / Passphrase Inputs
                bool apiSubmitRequested = false;
                UI::BeginContainer(S("api_fields"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(8));
                {
                    const UI::TextInput::Result keyRes = UI::TextInput::Build(
                        S("input_api_key"), state->ApiKeyInput,
                        UI::TextInput::Options{}
                            .Width(UI::SizeFill())
                            .MaxLength(127)
                            .Placeholder(Trade::Tr(lang, S("输入 OKX API Key（支持直接粘贴）"), S("Enter OKX API Key")))
                            .Clearable());
                    if (keyRes.Cancelled) UI::ClearKeyboardFocus();
                    if (keyRes.Submitted) apiSubmitRequested = true;

                    UI::BeginContainer(S("api_sec_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(8));
                    {
                        const UI::TextInput::Result secRes =
                            UI::TextInput::Build(S("input_api_secret"), state->ApiSecretInput,
                                                 UI::TextInput::Options{}
                                                     .FlexGrow(1)
                                                     .MinWidth(UI::SizePixels(0))
                                                     .MaxLength(127)
                                                     .Password(true)
                                                     .Revealable(true)
                                                     .Placeholder(Trade::Tr(lang, S("输入 Secret Key"), S("Enter Secret Key"))));
                        if (secRes.Cancelled) UI::ClearKeyboardFocus();
                        if (secRes.Submitted) apiSubmitRequested = true;

                        const UI::TextInput::Result passRes =
                            UI::TextInput::Build(S("input_api_pass"), state->ApiPassphraseInput,
                                                 UI::TextInput::Options{}
                                                     .FlexGrow(1)
                                                     .MinWidth(UI::SizePixels(0))
                                                     .MaxLength(127)
                                                     .Password(true)
                                                     .Revealable(true)
                                                     .Placeholder(Trade::Tr(lang, S("输入 Passphrase"), S("Enter Passphrase"))));
                        if (passRes.Cancelled) UI::ClearKeyboardFocus();
                        if (passRes.Submitted) apiSubmitRequested = true;
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                UI::BeginContainer(S("api_actions"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(8));
                {
                    UI::Button::Begin(S("btn_api_save_sync"), UI::Button::Options{}
                                                                  .Height(UI::SizePixels(32))
                                                                  .Padding(UI::Padding(0, 16))
                                                                  .Border(UI::Border(0))
                                                                  .JustifyContent(UI::JustifyContent::Center)
                                                                  .AlignItems(UI::AlignItems::Center)
                                                                  .KeyboardFocusable(false)
                                                                  .PixelSnapping(false)
                                                                  .SuppressInteractionOverlays()
                                                                  .RenderBackground(Endfield::RenderPrimaryYellowBtnBg));
                    {
                        const SChar* saveTxt = Trade::Tr(lang, S("加密保存并连接测试"), S("Save Encrypted & Connect"));
                        UI::Text(S("lbl"), FrameText(saveTxt),
                                 UI::TextOptions{}
                                     .FontSize(12)
                                     .Bold()
                                     .FontFamily(Endfield::FontForText(saveTxt, false))
                                     .FontColor(Endfield::Tokens::NearBlack));
                    }
                    if (UI::Button::End().Activated() || apiSubmitRequested)
                    {
                        const SString k = UI::TextInput::Text(state->ApiKeyInput);
                        const SString sec = UI::TextInput::Text(state->ApiSecretInput);
                        const SString pass = UI::TextInput::Text(state->ApiPassphraseInput);
                        const SChar* kStr = k.Data ? k.Data->Base : S("");
                        const SChar* sStr = sec.Data ? sec.Data->Base : S("");
                        const SChar* pStr = pass.Data ? pass.Data->Base : S("");
                        if (Trade::Bridge::SaveOkxApiCredentials(&state->Engine, kStr, sStr, pStr))
                        {
                            ClearApiCredentialInputs(state);
                            UI::ClearKeyboardFocus();
                            Trade::Bridge::RequestOkxAccountSync(&state->Engine);
                        }
                    }

                    if (UI::Button::Build(S("btn_open_okx_api_portal"),
                                          FrameText(Trade::Tr(lang, S("打开 OKX API 管理页"), S("Open OKX API Portal"))),
                                          UI::Button::Options{}.Small().Outline().KeyboardFocusable(false).Leading(
                                              UI::Button::Affix{}.Icon(Icons::Id::OpenInNewWindow)))
                            .Activated())
                    {
                        Trade::Bridge::OpenUrlInBrowser(SiteApiPortalUrl(state->Engine.Prefs.Site));
                    }
                }
                UI::EndContainer();
            }
            EndSettingBlockCard();
        }
        else
        {
            BeginSettingBlockCard(S("card_cli_oauth"), Icons::Id::Connect,
                                  Trade::Tr(lang, S("应用内 OKX CLI 浏览器登录 (OAuth)"), S("In-App OKX CLI Browser Login (OAuth)")),
                                  Trade::Tr(lang, S("当 okx CLI 会话过期时，无需切出命令行；直接在此发起授权并自动打开浏览器确认设备码。"),
                                            S("Re-authenticate an expired okx CLI session directly in-app without opening a terminal.")));
            {
                UI::BeginContainer(
                    S("oauth_actions"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(8));
                {
                    UI::Button::Begin(S("btn_oauth_login"), UI::Button::Options{}
                                                                .Height(UI::SizePixels(32))
                                                                .Padding(UI::Padding(0, 16))
                                                                .Border(UI::Border(0))
                                                                .JustifyContent(UI::JustifyContent::Center)
                                                                .AlignItems(UI::AlignItems::Center)
                                                                .KeyboardFocusable(false)
                                                                .PixelSnapping(false)
                                                                .Disabled(oauthBusy)
                                                                .SuppressInteractionOverlays()
                                                                .RenderBackground(Endfield::RenderPrimaryYellowBtnBg));
                    {
                        const SChar* loginTxt = oauthBusy ? Trade::Tr(lang, S("正在请求设备码..."), S("Requesting Code..."))
                                                          : Trade::Tr(lang, S("发起浏览器一键登录"), S("Start Browser Login"));
                        UI::Text(S("lbl"), FrameText(loginTxt),
                                 UI::TextOptions{}
                                     .FontSize(12)
                                     .Bold()
                                     .FontFamily(Endfield::FontForText(loginTxt, false))
                                     .FontColor(Endfield::Tokens::NearBlack));
                    }
                    if (UI::Button::End().Activated())
                    {
                        Trade::Bridge::StartOkxOAuthLogin(&state->Engine, state->Engine.Prefs.Site);
                    }

                    if (UI::Button::Build(S("btn_oauth_verify"),
                                          FrameText(Trade::Tr(lang, S("我已完成浏览器授权，验证并同步"), S("Verify & Sync"))),
                                          UI::Button::Options{}
                                              .Small()
                                              .Outline()
                                              .KeyboardFocusable(false)
                                              .Leading(UI::Button::Affix{}.Icon(Icons::Id::Checkmark))
                                              .Disabled(syncing))
                            .Activated())
                    {
                        Trade::Bridge::RequestOkxCliReadOnlySync(&state->Engine);
                    }
                }
                UI::EndContainer();

                if (live.OAuthLoginPending && live.OAuthCode[0])
                {
                    UI::BeginContainer(S("oauth_code_box"), UI::ElementOptions{}
                                                                .Width(UI::SizeFill())
                                                                .Padding(UI::Padding(10, 12))
                                                                .Row()
                                                                .AlignItems(UI::AlignItems::Center)
                                                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                .Gap(10)
                                                                .BackgroundColor(Endfield::WellBg())
                                                                .Border(UI::Border(1, 1, 1, 3))
                                                                .BorderColor(Endfield::AccentBorder()));
                    {
                        UI::BeginContainer(S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(2));
                        {
                            SChar codeLine[96];
                            if (Trade::IsZh(lang))
                            {
                                if (live.OAuthExpiresSec > 0)
                                    SStr_Format(codeLine, S("设备确认码：%s  （有效约 %u 秒）"), live.OAuthCode, live.OAuthExpiresSec);
                                else
                                    SStr_Format(codeLine, S("设备确认码：%s"), live.OAuthCode);
                            }
                            else
                            {
                                if (live.OAuthExpiresSec > 0)
                                    SStr_Format(codeLine, S("DEVICE CODE: %s  (~%us TTL)"), live.OAuthCode, live.OAuthExpiresSec);
                                else
                                    SStr_Format(codeLine, S("DEVICE CODE: %s"), live.OAuthCode);
                            }
                            UI::Text(S("code"), FrameText(codeLine),
                                     UI::TextOptions{}
                                         .FontSize(14)
                                         .Bold()
                                         .FontFamily(Endfield::FontForText(codeLine, true))
                                         .FontColor(Endfield::AccentText()));
                            UI::Text(S("url"), FrameText(live.OAuthUrl),
                                     UI::TextOptions{}
                                         .Width(UI::SizeFill())
                                         .FontSize(10)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::SteelText())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                        }
                        UI::EndContainer();

                        UI::BeginContainer(S("rhs"), UI::ElementOptions{}.FlexShrink(0).Row().Gap(6));
                        {
                            if (UI::Button::Build(S("btn_oauth_copy_code"), FrameText(Trade::Tr(lang, S("复制码"), S("Copy"))),
                                                  UI::Button::Options{}.Small().Outline().KeyboardFocusable(false).Leading(
                                                      UI::Button::Affix{}.Icon(Icons::Id::Copy)))
                                    .Activated())
                            {
                                Clipboard::SetText(live.OAuthCode, SStr_Length(live.OAuthCode));
                                UI::Toast::Clear(state->Toasts);
                                UI::Toast::Show(state->Toasts,
                                                {.Title = FrameText(Trade::Tr(lang, S("已复制设备确认码"), S("DEVICE CODE COPIED"))),
                                                 .Message = FrameText(live.OAuthCode),
                                                 .Kind = UI::Toast::Kind::Success,
                                                 .DurationMs = 1800});
                            }
                            if (UI::Button::Build(S("btn_oauth_open_url"), FrameText(Trade::Tr(lang, S("打开页面"), S("Open"))),
                                                  UI::Button::Options{}.Small().Outline().KeyboardFocusable(false).Leading(
                                                      UI::Button::Affix{}.Icon(Icons::Id::OpenInNewWindow)))
                                    .Activated())
                            {
                                Trade::Bridge::OpenUrlInBrowser(live.OAuthUrl);
                            }
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }
            }
            EndSettingBlockCard();
        }

        // 5. Read-Only Safety Boundary Card
        UI::BeginContainer(S("live_notice_box"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Padding(UI::Padding(10, 14))
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .Gap(10)
                                                     .BackgroundColor(Endfield::WellBg())
                                                     .Border(UI::Border(1))
                                                     .BorderColor(Endfield::SubtleRingColor()));
        {
            UI::Icon(S("ico"), Icons::Id::Info, UI::IconOptions{}.FlexShrink(0).FontSize(14).FontColor(Endfield::CyanText()));
            const SChar* notice = I18n::SettingsLiveNotice(lang);
            UI::Text(S("n"), FrameText(notice),
                     UI::TextOptions{}
                         .FlexShrink(1)
                         .MinWidth(UI::SizePixels(0))
                         .FontSize(11)
                         .FontFamily(Endfield::FontForText(notice, false))
                         .FontColor(Endfield::SteelText())
                         .TextWrap(UI::TextWrap::Wrap));
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels::SettingsDetail
