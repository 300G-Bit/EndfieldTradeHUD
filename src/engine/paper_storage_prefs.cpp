#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    namespace
    {
        bool TryParseWindowPlacement(const Json::Value* win, i32 minW, i32 minH, WindowPlacementState* outState)
        {
            if (!outState || !Json::IsObject(win)) return false;
            const Json::Value* jx = Json::Get(win, S("x"));
            const Json::Value* jy = Json::Get(win, S("y"));
            const Json::Value* jw = Json::Get(win, S("width"));
            const Json::Value* jh = Json::Get(win, S("height"));
            if (!Json::IsNumber(jx) || !Json::IsNumber(jy) || !Json::IsNumber(jw) || !Json::IsNumber(jh)) return false;

            const f64 x = Json::AsNumber(jx, 0.0);
            const f64 y = Json::AsNumber(jy, 0.0);
            const f64 w = Json::AsNumber(jw, 0.0);
            const f64 h = Json::AsNumber(jh, 0.0);
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) || w < (f64)minW || w > 32768.0 ||
                h < (f64)minH || h > 32768.0 || x <= -30000.0 || x > 32768.0 || y <= -30000.0 || y > 32768.0)
                return false;

            const i32 ix = (i32)std::llround(x);
            const i32 iy = (i32)std::llround(y);
            const i32 iw = (i32)std::llround(w);
            const i32 ih = (i32)std::llround(h);
            if (iw < minW || iw > 32768 || ih < minH || ih > 32768 || ix <= -30000 || ix > 32768 || iy <= -30000 || iy > 32768)
                return false;

            *outState = {true, Json::AsBool(Json::Get(win, S("maximized")), false), ix, iy, iw, ih};
            return true;
        }

        Json::Value SerializeWindowPlacement(SArena* a, const WindowPlacementState& wp, i32 optId = -1)
        {
            Json::Value jw = Json::MakeObject(a, optId >= 0 ? 6 : 5);
            if (optId >= 0) Json::ObjectSet(a, &jw, S("id"), Json::MakeNumber((f64)optId));
            Json::ObjectSet(a, &jw, S("x"), Json::MakeNumber((f64)wp.X));
            Json::ObjectSet(a, &jw, S("y"), Json::MakeNumber((f64)wp.Y));
            Json::ObjectSet(a, &jw, S("width"), Json::MakeNumber((f64)wp.Width));
            Json::ObjectSet(a, &jw, S("height"), Json::MakeNumber((f64)wp.Height));
            Json::ObjectSet(a, &jw, S("maximized"), Json::MakeBool(wp.Maximized));
            return jw;
        }

        void WriteWindowPlacementArray(SArena* a, Json::Value* root, const SChar* key, const WindowPlacementState* items, u32 count,
                                       i32 minW, i32 minH)
        {
            u32 saved = 0;
            for (u32 i = 0; i < count; i++)
            {
                const WindowPlacementState& w = items[i];
                if (w.HasSaved && w.Width >= minW && w.Height >= minH && w.X > -30000 && w.Y > -30000) saved++;
            }
            if (saved == 0) return;
            Json::Value arr = Json::MakeArray(a, saved);
            for (u32 i = 0; i < count; i++)
            {
                const WindowPlacementState& w = items[i];
                if (w.HasSaved && w.Width >= minW && w.Height >= minH && w.X > -30000 && w.Y > -30000)
                    Json::ArrayPush(a, &arr, SerializeWindowPlacement(a, w, (i32)i));
            }
            Json::ObjectSet(a, root, key, arr);
        }

        void ReadWindowPlacementArray(const Json::Value* root, const Json::Value* prefs, const SChar* key, WindowPlacementState* outItems,
                                      u32 count, i32 minW, i32 minH)
        {
            const Json::Value* arr = Json::Get(root, key);
            if (!Json::IsArray(arr) && Json::IsObject(prefs)) arr = Json::Get(prefs, key);
            if (!Json::IsArray(arr)) return;
            for (u32 i = 0; i < arr->ArrayValue.Count; i++)
            {
                const Json::Value* jw = &arr->ArrayValue.Items[i];
                const Json::Value* jid = Json::IsObject(jw) ? Json::Get(jw, S("id")) : nullptr;
                if (!Json::IsNumber(jid)) continue;
                const f64 idNum = Json::AsNumber(jid, -1.0);
                if (!std::isfinite(idNum) || idNum < 0.0 || idNum >= (f64)count) continue;
                const u32 idx = (u32)std::llround(idNum);
                if (idx < count) TryParseWindowPlacement(jw, minW, minH, &outItems[idx]);
            }
        }

        const Json::Value* LookupPrefOrRootNumber(const Json::Value* prefs, const Json::Value* root, const SChar* key)
        {
            if (Json::IsObject(prefs))
                if (const Json::Value* v = Json::Get(prefs, key); Json::IsNumber(v)) return v;
            if (Json::IsObject(root))
                if (const Json::Value* v = Json::Get(root, key); Json::IsNumber(v)) return v;
            return nullptr;
        }
    } // namespace

    namespace EngineDetail
    {
        f64 StorageSanitizeFinite(f64 v, f64 fallback, f64 minVal) noexcept
        {
            if (!std::isfinite(v) || v < minVal) return fallback;
            return v;
        }

        f32 StorageClampF32(f32 v, f32 minVal, f32 maxVal, f32 fallback) noexcept
        {
            if (!std::isfinite(v)) return fallback;
            if (v < minVal) return minVal;
            if (v > maxVal) return maxVal;
            return v;
        }

        void SerializeUiPreferences(SArena* a, Json::Value* root, const EngineState* eng)
        {
            const WindowPlacementState& wp = eng->Prefs.Window;
            if (wp.HasSaved && wp.Width >= 640 && wp.Height >= 480 && wp.X > -30000 && wp.Y > -30000)
                Json::ObjectSet(a, root, S("window"), SerializeWindowPlacement(a, wp));
            WriteWindowPlacementArray(a, root, S("indicatorWindows"), eng->Prefs.IndicatorWindows, MaxSubIndicators, 360, 160);
            WriteWindowPlacementArray(a, root, S("deckWindows"), eng->Prefs.DeckWindows, MaxDeckModules, 260, 180);

            u32 effSubMask = eng->Prefs.SubIndicatorActiveMask & AllSubIndicatorsMask;
            const u32 legLow5 = eng->Prefs.LegacyLow5SubMask();
            if ((effSubMask & 0x1Fu) != legLow5 && effSubMask == DefaultSubIndicatorMask) effSubMask = (effSubMask & ~0x1Fu) | legLow5;
            const u32 effDetachedMask = eng->Prefs.DetachedIndicatorMask & effSubMask;
            const u32 effDeckMask = (u32)(eng->Prefs.DetachedDeckMask & AllDeckModulesMask);

            Json::Value prefs = Json::MakeObject(a, 32);
            Json::ObjectSet(a, &prefs, S("showRightOrderRail"), Json::MakeBool(eng->Prefs.ShowRightOrderRail));
            Json::ObjectSet(a, &prefs, S("useConfirmBand"), Json::MakeBool(eng->Prefs.UseConfirmBand));
            Json::ObjectSet(a, &prefs, S("useChartOrderConfirm"), Json::MakeBool(eng->Prefs.UseChartOrderConfirm));
            Json::ObjectSet(a, &prefs, S("showExtremes"), Json::MakeBool(eng->Prefs.ShowExtremes));
            Json::ObjectSet(a, &prefs, S("showPositionLines"), Json::MakeBool(eng->Prefs.ShowPositionLines));
            Json::ObjectSet(a, &prefs, S("showCrosshair"), Json::MakeBool(eng->Prefs.ShowCrosshair));
            Json::ObjectSet(a, &prefs, S("showFillMarkers"), Json::MakeBool(eng->Prefs.ShowFillMarkers));
            Json::ObjectSet(a, &prefs, S("showEma"), Json::MakeBool(eng->Prefs.ShowEma));
            Json::ObjectSet(a, &prefs, S("showMa"), Json::MakeBool(eng->Prefs.ShowMa));
            Json::ObjectSet(a, &prefs, S("showBoll"), Json::MakeBool(eng->Prefs.ShowBoll));
            Json::ObjectSet(a, &prefs, S("showVwap"), Json::MakeBool(eng->Prefs.ShowVwap));
            Json::ObjectSet(a, &prefs, S("showSar"), Json::MakeBool(eng->Prefs.ShowSar));
            Json::ObjectSet(a, &prefs, S("showSubVol"), Json::MakeBool((effSubMask & (1u << 0)) != 0));
            Json::ObjectSet(a, &prefs, S("showSubMacd"), Json::MakeBool((effSubMask & (1u << 1)) != 0));
            Json::ObjectSet(a, &prefs, S("showSubRsi"), Json::MakeBool((effSubMask & (1u << 2)) != 0));
            Json::ObjectSet(a, &prefs, S("showSubKdj"), Json::MakeBool((effSubMask & (1u << 3)) != 0));
            Json::ObjectSet(a, &prefs, S("showSubAtr"), Json::MakeBool((effSubMask & (1u << 4)) != 0));
            Json::ObjectSet(a, &prefs, S("subIndicatorActiveMask"), Json::MakeNumber((f64)effSubMask));
            Json::ObjectSet(a, &prefs, S("detachedIndicatorMask"), Json::MakeNumber((f64)effDetachedMask));
            Json::Value weightsArr = Json::MakeArray(a, MaxSubIndicators);
            for (u32 i = 0; i < MaxSubIndicators; i++)
                Json::ArrayPush(a, &weightsArr, Json::MakeNumber((f64)StorageClampF32(eng->Prefs.SubPaneWeights[i], 0.35f, 3.0f, 1.0f)));
            Json::ObjectSet(a, &prefs, S("subPaneWeights"), weightsArr);
            Json::ObjectSet(a, &prefs, S("chartDeckRatio"),
                            Json::MakeNumber((f64)StorageClampF32(eng->Prefs.ChartDeckRatio, 0.42f, 0.80f, 0.60f)));
            Json::ObjectSet(a, &prefs, S("lightChartPaperWell"), Json::MakeBool(eng->Prefs.LightChartPaperWell));
            Json::ObjectSet(a, &prefs, S("magneticWindowSnap"), Json::MakeBool(eng->Prefs.MagneticWindowSnap));
            Json::ObjectSet(a, &prefs, S("showPopoutButtons"), Json::MakeBool(eng->Prefs.ShowPopoutButtons));
            Json::ObjectSet(a, &prefs, S("useBundledFonts"), Json::MakeBool(eng->Prefs.UseBundledFonts));
            Json::ObjectSet(a, &prefs, S("detachedDeckMask"), Json::MakeNumber((f64)effDeckMask));
            Json::ObjectSet(a, &prefs, S("primaryChartMode"),
                            Json::MakeNumber((f64)(eng->Prefs.PrimaryChartMode < 6 ? eng->Prefs.PrimaryChartMode : 1)));
            Json::ObjectSet(a, &prefs, S("simInitialUsdt"), Json::MakeNumber(eng->Prefs.SimInitialUsdt));
            Json::ObjectSet(a, &prefs, S("authMode"), Json::MakeNumber((f64)(u8)eng->Prefs.AuthMode));
            Json::ObjectSet(a, &prefs, S("okxSite"), Json::MakeNumber((f64)(u8)eng->Prefs.Site));
            Json::ObjectSet(a, &prefs, S("defaultTpSlBasis"), Json::MakeNumber((f64)(u8)eng->Prefs.DefaultTpSlBasis));
            Json::ObjectSet(a, root, S("prefs"), prefs);
        }

        void DeserializeUiPreferences(EngineState* eng, const Json::Value* root)
        {
            const Json::Value* prefs = Json::Get(root, S("prefs"));
            if (Json::IsObject(prefs))
            {
                eng->Prefs.ShowRightOrderRail = Json::AsBool(Json::Get(prefs, S("showRightOrderRail")), false);
                eng->Prefs.UseConfirmBand = Json::AsBool(Json::Get(prefs, S("useConfirmBand")), true);
                eng->Prefs.UseChartOrderConfirm = Json::AsBool(Json::Get(prefs, S("useChartOrderConfirm")), false);
                eng->Prefs.ShowExtremes = Json::AsBool(Json::Get(prefs, S("showExtremes")), true);
                eng->Prefs.ShowPositionLines = Json::AsBool(Json::Get(prefs, S("showPositionLines")), true);
                eng->Prefs.ShowCrosshair = Json::AsBool(Json::Get(prefs, S("showCrosshair")), true);
                eng->Prefs.ShowFillMarkers = Json::AsBool(Json::Get(prefs, S("showFillMarkers")), true);
                eng->Prefs.ShowEma = Json::AsBool(Json::Get(prefs, S("showEma")), eng->Prefs.ShowEma);
                eng->Prefs.ShowMa = Json::AsBool(Json::Get(prefs, S("showMa")), eng->Prefs.ShowMa);
                eng->Prefs.ShowBoll = Json::AsBool(Json::Get(prefs, S("showBoll")), eng->Prefs.ShowBoll);
                eng->Prefs.ShowVwap = Json::AsBool(Json::Get(prefs, S("showVwap")), eng->Prefs.ShowVwap);
                eng->Prefs.ShowSar = Json::AsBool(Json::Get(prefs, S("showSar")), eng->Prefs.ShowSar);
                eng->Prefs.ShowSubVol = Json::AsBool(Json::Get(prefs, S("showSubVol")), eng->Prefs.ShowSubVol);
                eng->Prefs.ShowSubMacd = Json::AsBool(Json::Get(prefs, S("showSubMacd")), eng->Prefs.ShowSubMacd);
                eng->Prefs.ShowSubRsi = Json::AsBool(Json::Get(prefs, S("showSubRsi")), eng->Prefs.ShowSubRsi);
                eng->Prefs.ShowSubKdj = Json::AsBool(Json::Get(prefs, S("showSubKdj")), eng->Prefs.ShowSubKdj);
                eng->Prefs.ShowSubAtr = Json::AsBool(Json::Get(prefs, S("showSubAtr")), eng->Prefs.ShowSubAtr);
                eng->Prefs.SyncSubMaskFromLegacyBools();

                if (const Json::Value* wArr = Json::Get(prefs, S("subPaneWeights")); Json::IsArray(wArr))
                {
                    const u32 n = wArr->ArrayValue.Count < MaxSubIndicators ? wArr->ArrayValue.Count : MaxSubIndicators;
                    for (u32 i = 0; i < n; i++)
                    {
                        if (const Json::Value* jv = &wArr->ArrayValue.Items[i]; Json::IsNumber(jv))
                        {
                            const f64 raw = Json::AsNumber(jv, 1.0);
                            if (std::isfinite(raw)) eng->Prefs.SubPaneWeights[i] = StorageClampF32((f32)raw, 0.35f, 3.0f, 1.0f);
                        }
                    }
                }
                if (const Json::Value* jRatio = Json::Get(prefs, S("chartDeckRatio")); Json::IsNumber(jRatio))
                {
                    const f64 ratio = Json::AsNumber(jRatio, (f64)eng->Prefs.ChartDeckRatio);
                    if (std::isfinite(ratio)) eng->Prefs.ChartDeckRatio = StorageClampF32((f32)ratio, 0.42f, 0.80f, 0.60f);
                }
                eng->Prefs.LightChartPaperWell = Json::AsBool(Json::Get(prefs, S("lightChartPaperWell")), eng->Prefs.LightChartPaperWell);
                eng->Prefs.MagneticWindowSnap = Json::AsBool(Json::Get(prefs, S("magneticWindowSnap")), true);
                eng->Prefs.ShowPopoutButtons = Json::AsBool(Json::Get(prefs, S("showPopoutButtons")), false);
                eng->Prefs.UseBundledFonts = Json::AsBool(Json::Get(prefs, S("useBundledFonts")), false);

                const u32 chartModeVal = Json::AsUInt(Json::Get(prefs, S("primaryChartMode")), (u32)eng->Prefs.PrimaryChartMode);
                eng->Prefs.PrimaryChartMode = chartModeVal < 6 ? (u8)chartModeVal : 1;
                const f64 initCap = Json::AsNumber(Json::Get(prefs, S("simInitialUsdt")), eng->Prefs.SimInitialUsdt);
                if (std::isfinite(initCap) && initCap >= 1.0) eng->Prefs.SimInitialUsdt = initCap;
                const u32 authVal = Json::AsUInt(Json::Get(prefs, S("authMode")), (u32)eng->Prefs.AuthMode);
                eng->Prefs.AuthMode = (authVal == 1) ? OkxAuthMode::CliOAuth : OkxAuthMode::ApiKey;
                const u32 siteVal = Json::AsUInt(Json::Get(prefs, S("okxSite")), (u32)eng->Prefs.Site);
                eng->Prefs.Site = siteVal <= 3 ? (OkxSite)siteVal : OkxSite::Global;
                const u32 basisVal = Json::AsUInt(Json::Get(prefs, S("defaultTpSlBasis")), (u32)eng->Prefs.DefaultTpSlBasis);
                eng->Prefs.DefaultTpSlBasis = basisVal == 1 ? TriggerPriceBasis::Mark : TriggerPriceBasis::Last;
            }

            if (!Json::IsObject(prefs) || !Json::Get(prefs, S("showPopoutButtons")))
                eng->Prefs.ShowPopoutButtons = Json::AsBool(Json::Get(root, S("showPopoutButtons")), false);

            if (const Json::Value* jSubMask = LookupPrefOrRootNumber(prefs, root, S("subIndicatorActiveMask")))
            {
                const f64 maskNum = Json::AsNumber(jSubMask, (f64)eng->Prefs.SubIndicatorActiveMask);
                if (std::isfinite(maskNum) && maskNum >= 0.0 && maskNum <= 65535.0)
                {
                    eng->Prefs.SubIndicatorActiveMask = ((u32)maskNum) & AllSubIndicatorsMask;
                    eng->Prefs.SyncLegacySubBoolsFromMask();
                }
            }
            if (const Json::Value* jDetMask = LookupPrefOrRootNumber(prefs, root, S("detachedIndicatorMask")))
            {
                const f64 detNum = Json::AsNumber(jDetMask, 0.0);
                if (std::isfinite(detNum) && detNum >= 0.0 && detNum <= 65535.0)
                {
                    eng->Prefs.DetachedIndicatorMask = ((u32)detNum) & AllSubIndicatorsMask;
                    eng->Prefs.SubIndicatorActiveMask |= eng->Prefs.DetachedIndicatorMask;
                    eng->Prefs.SyncLegacySubBoolsFromMask();
                }
            }
            eng->Prefs.DetachedDeckMask = 0u;
            if (const Json::Value* jDeckMask = LookupPrefOrRootNumber(prefs, root, S("detachedDeckMask")))
            {
                const f64 deckNum = Json::AsNumber(jDeckMask, 0.0);
                if (std::isfinite(deckNum) && deckNum >= 0.0 && deckNum <= 65535.0)
                    eng->Prefs.DetachedDeckMask = (u8)(((u32)deckNum) & AllDeckModulesMask);
            }

            TryParseWindowPlacement(Json::Get(root, S("window")), 640, 480, &eng->Prefs.Window);
            ReadWindowPlacementArray(root, prefs, S("indicatorWindows"), eng->Prefs.IndicatorWindows, MaxSubIndicators, 360, 160);
            ReadWindowPlacementArray(root, prefs, S("deckWindows"), eng->Prefs.DeckWindows, MaxDeckModules, 260, 180);
        }
    } // namespace EngineDetail

    void MigrateLegacyAppData(const SChar* appDataDir)
    {
        if (!appDataDir || !appDataDir[0]) return;
        u32 end = SStr_Length(appDataDir);
        while (end > 1 && !(end == 3 && appDataDir[1] == u':') && (appDataDir[end - 1] == u'/' || appDataDir[end - 1] == u'\\'))
            end--;
        u32 sep = end;
        while (sep > 0 && appDataDir[sep - 1] != u'/' && appDataDir[sep - 1] != u'\\')
            sep--;
        if (sep == 0 || sep >= FileSystem::MaxPathLength) return;

        SChar parentDir[FileSystem::MaxPathLength] = {}, legacyDir[FileSystem::MaxPathLength] = {};
        const u32 parentLen = (sep == 1 || (sep == 3 && appDataDir[1] == u':')) ? sep : (sep - 1);
        for (u32 i = 0; i < parentLen; i++)
            parentDir[i] = appDataDir[i];
        parentDir[parentLen] = u'\0';
        if (!FileSystem::JoinPath(parentDir, S("EndfieldTradeHUD"), legacyDir, FileSystem::MaxPathLength) || !FileSystem::Exists(legacyDir))
            return;

        SArenaTemp scratch = SArena_BeginScratch();
        auto copyIfMissing = [&](const SChar* srcLeaf, const SChar* dstLeaf)
        {
            SChar srcPath[FileSystem::MaxPathLength] = {}, dstPath[FileSystem::MaxPathLength] = {};
            if (!FileSystem::JoinPath(legacyDir, srcLeaf, srcPath, FileSystem::MaxPathLength) ||
                !FileSystem::JoinPath(appDataDir, dstLeaf, dstPath, FileSystem::MaxPathLength) || FileSystem::Exists(dstPath) ||
                !FileSystem::Exists(srcPath))
                return;
            u8* bytes = nullptr;
            u64 size = 0;
            if (FileSystem::ReadEntireFile(srcPath, scratch.Arena, &bytes, &size, 8ull * 1024ull * 1024ull) && bytes && size > 0)
            {
                FileSystem::MakeDirectory(appDataDir);
                FileSystem::WriteEntireFileAtomic(dstPath, bytes, size);
            }
        };
        copyIfMissing(S("endfield_paper_state.json"), S("obsidian_paper_state.json"));
        copyIfMissing(S("okx_api_cred.bin"), S("okx_api_cred.bin"));
        SArena_EndScratch(scratch);
    }
} // namespace Trade
