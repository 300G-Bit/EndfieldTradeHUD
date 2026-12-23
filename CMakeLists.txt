cmake_minimum_required(VERSION 3.25)

project(EndfieldTradeHUD VERSION 0.2.0 LANGUAGES CXX)

enable_testing()
find_package(LoopUI REQUIRED)

set(_endfield_font_resources
    HarmonyOS_Sans_Light.ttf
    HarmonyOS_Sans_Regular.ttf
    HarmonyOS_Sans_Medium.ttf
    HarmonyOS_Sans_Bold.ttf
    NotoSansSC.ttf
    HarmonyOS-Sans-LICENSE.txt
    NotoSansSC-OFL.txt)

set(_endfield_fonts_dir "")
set(_endfield_font_candidates "")
if(DEFINED ENDFIELD_FONTS_DIR AND NOT "${ENDFIELD_FONTS_DIR}" STREQUAL "")
    list(APPEND _endfield_font_candidates "${ENDFIELD_FONTS_DIR}")
endif()
if(DEFINED ENV{ENDFIELD_FONTS_DIR} AND NOT "$ENV{ENDFIELD_FONTS_DIR}" STREQUAL "")
    list(APPEND _endfield_font_candidates "$ENV{ENDFIELD_FONTS_DIR}")
endif()
list(APPEND _endfield_font_candidates
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts"
    "D:/github/EndfieldHUD/Resources/Fonts")

foreach(_cand_dir IN LISTS _endfield_font_candidates)
    if(IS_DIRECTORY "${_cand_dir}")
        set(_all_present TRUE)
        foreach(_res_file IN LISTS _endfield_font_resources)
            if(NOT EXISTS "${_cand_dir}/${_res_file}")
                set(_all_present FALSE)
                break()
            endif()
        endforeach()
        if(_all_present)
            set(_endfield_fonts_dir "${_cand_dir}")
            break()
        endif()
    endif()
endforeach()

set(ENDFIELD_APP_SOURCES
    # App orchestrator
    src/app.cpp

    # Core layer
    src/core/i18n.cpp
    src/core/i18n_en.cpp
    src/core/i18n_format.cpp
    src/core/i18n_zh.cpp

    # Engine layer
    src/engine/paper_engine.cpp
    src/engine/paper_ledger.cpp
    src/engine/paper_matching.cpp
    src/engine/paper_risk.cpp
    src/engine/paper_storage.cpp
    src/engine/paper_technicals.cpp

    # Services layer
    src/services/indicator_satellite_client_win32.cpp
    src/services/indicator_satellite_deck_win32.cpp
    src/services/indicator_satellite_snap_win32.cpp
    src/services/indicator_satellite_win32.cpp
    src/services/okx/okx_api_win32.cpp
    src/services/okx/okx_bridge.cpp
    src/services/okx/okx_cli_proc_win32.cpp
    src/services/okx/okx_cli_win32.cpp
    src/services/okx/okx_parser.cpp
    src/services/okx/okx_parser_account.cpp
    src/services/okx/okx_rest_candles.cpp
    src/services/okx/okx_rest_market.cpp
    src/services/okx/okx_ws_win32.cpp
    src/services/window_placement_win32.cpp

    # UI layer — Theme
    src/ui/theme/theme_definitions.cpp
    src/ui/theme/theme_geometry.cpp
    src/ui/theme/theme_widgets.cpp

    # UI layer — Chart & Market Depth
    src/ui/chart/chart_canvas.cpp
    src/ui/chart/chart_hud.cpp
    src/ui/chart/chart_indicators.cpp
    src/ui/chart/chart_interaction.cpp
    src/ui/chart/chart_order_lines.cpp
    src/ui/chart/chart_render.cpp
    src/ui/chart/chart_ruler_fills.cpp
    src/ui/chart/chart_series.cpp
    src/ui/chart/chart_subpanes.cpp
    src/ui/chart/chart_subpanes_ext.cpp
    src/ui/chart/chart_tactical.cpp
    src/ui/chart/equity_sparkline.cpp
    src/ui/chart/orderbook_panel.cpp

    # UI layer — Panels
    src/ui/panels/app_bar.cpp
    src/ui/panels/blotter_analytics.cpp
    src/ui/panels/blotter_panel.cpp
    src/ui/panels/chart_order_card.cpp
    src/ui/panels/chart_stage.cpp
    src/ui/panels/command_palette.cpp
    src/ui/panels/deck_float_panel.cpp
    src/ui/panels/kpi_strip.cpp
    src/ui/panels/order_ticket.cpp
    src/ui/panels/overlays.cpp
    src/ui/panels/panel_helpers.cpp
    src/ui/panels/settings_okx.cpp
    src/ui/panels/settings_page.cpp
    src/ui/panels/watchlist_panel.cpp)

if(NOT "${_endfield_fonts_dir}" STREQUAL "")
    message(STATUS "EndfieldTradeHUD: embedding 5 typography fonts as native RCDATA resources from ${_endfield_fonts_dir}")
    loopui_add_app(EndfieldTradeHUD
        TESTS
        RESOURCE_ROOT "${_endfield_fonts_dir}"
        RESOURCES ${_endfield_font_resources}
        SOURCES ${ENDFIELD_APP_SOURCES})
    target_compile_definitions(EndfieldTradeHUD PRIVATE ENDFIELD_EMBEDDED_FONTS=1)
else()
    message(STATUS "EndfieldTradeHUD: bundled font directory not found; building with system/disk font fallback")
    loopui_add_app(EndfieldTradeHUD
        TESTS
        SOURCES ${ENDFIELD_APP_SOURCES})
endif()

target_include_directories(EndfieldTradeHUD PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

if(WIN32)
    target_sources(EndfieldTradeHUD PRIVATE src/version.rc)
    target_link_libraries(EndfieldTradeHUD PRIVATE bcrypt crypt32 dwmapi shell32 winhttp)
endif()

loopui_add_test(EndfieldEngineTests
    SOURCES
        tests/engine_tests.cpp
        src/core/i18n.cpp
        src/core/i18n_en.cpp
        src/core/i18n_format.cpp
        src/core/i18n_zh.cpp
        src/engine/paper_engine.cpp
        src/engine/paper_ledger.cpp
        src/engine/paper_matching.cpp
        src/engine/paper_risk.cpp
        src/engine/paper_storage.cpp
        src/engine/paper_technicals.cpp)

target_include_directories(EndfieldEngineTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
