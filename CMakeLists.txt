cmake_minimum_required(VERSION 3.25)

project(EndfieldTradeHUD LANGUAGES CXX)

find_package(LoopUI REQUIRED)

loopui_add_app(EndfieldTradeHUD
    HARNESS
    TESTS
    SOURCES
        src/app.cpp
        src/endfield_theme.cpp
        src/paper_engine.cpp
        src/okx_bridge.cpp
        src/chart_canvas.cpp
        src/ai_copilot.cpp)
