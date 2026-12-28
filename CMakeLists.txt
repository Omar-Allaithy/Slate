cmake_minimum_required(VERSION 3.16)
project(Slate VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg Pdf)
find_package(ZLIB REQUIRED)

add_executable(slate
    src/main.cpp
    src/theme.h
    src/theme.cpp
    src/models.h
    src/models.cpp
    src/canvas.h
    src/canvas.cpp
    src/settings_dialog.h
    src/settings_dialog.cpp
    src/ui.h
    src/ui.cpp
)

target_include_directories(slate PRIVATE src)
target_compile_definitions(slate PRIVATE SLATE_VERSION="${PROJECT_VERSION}")
target_link_libraries(slate PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::Pdf
    ZLIB::ZLIB
)

install(TARGETS slate RUNTIME DESTINATION bin)
install(FILES packaging/slate-whiteboard.desktop DESTINATION share/applications)
install(FILES packaging/slate-whiteboard.svg DESTINATION share/icons/hicolor/scalable/apps)
install(FILES packaging/application-x-slate-board.svg DESTINATION share/icons/hicolor/scalable/mimetypes)
install(FILES packaging/slate-whiteboard.xml DESTINATION share/mime/packages)
