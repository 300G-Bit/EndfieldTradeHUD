cmake_minimum_required(VERSION 3.25)

project(EndfieldTradeHUD VERSION 0.1.0 LANGUAGES CXX)

enable_testing()
find_package(LoopUI REQUIRED)

loopui_add_app(EndfieldTradeHUD
    TESTS
    SOURCES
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
