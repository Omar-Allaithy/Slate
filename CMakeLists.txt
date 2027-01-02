cmake_minimum_required(VERSION 3.16)
project(Slate VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg Pdf)
find_package(Qt6 QUIET COMPONENTS Test)
find_package(ZLIB REQUIRED)

add_library(slate_core STATIC
    resources.qrc
    src/theme.h
    src/theme.cpp
    src/models.h
    src/models.cpp
    src/tablet_detector.h
    src/tablet_detector.cpp
    src/canvas.h
    src/canvas.cpp
    src/color_picker.h
    src/color_picker.cpp
    src/settings_dialog.h
    src/settings_dialog.cpp
    src/ui.h
    src/ui.cpp
)
target_include_directories(slate_core PUBLIC src)
target_compile_definitions(slate_core PUBLIC SLATE_VERSION="${PROJECT_VERSION}")
target_link_libraries(slate_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::Pdf
    ZLIB::ZLIB
)

add_executable(slate src/main.cpp)
target_link_libraries(slate PRIVATE slate_core)

if(Qt6Test_FOUND)
    enable_testing()
    add_executable(slate_tests tests/slate_tests.cpp)
    target_link_libraries(slate_tests PRIVATE slate_core Qt6::Test)
    add_test(NAME slate_tests COMMAND slate_tests)
endif()

install(TARGETS slate RUNTIME DESTINATION bin)
install(FILES packaging/slate-whiteboard.desktop DESTINATION share/applications)
install(FILES packaging/slate-whiteboard.svg DESTINATION share/icons/hicolor/scalable/apps)
install(FILES packaging/icons/48x48/apps/slate-whiteboard.png DESTINATION share/icons/hicolor/48x48/apps)
install(FILES packaging/icons/64x64/apps/slate-whiteboard.png DESTINATION share/icons/hicolor/64x64/apps)
install(FILES packaging/icons/128x128/apps/slate-whiteboard.png DESTINATION share/icons/hicolor/128x128/apps)
install(FILES packaging/icons/256x256/apps/slate-whiteboard.png DESTINATION share/icons/hicolor/256x256/apps)
install(FILES packaging/application-x-slate-board.svg DESTINATION share/icons/hicolor/scalable/mimetypes)
install(FILES packaging/slate-whiteboard.xml DESTINATION share/mime/packages)
install(FILES packaging/io.github.omar_allaithy.slate.metainfo.xml DESTINATION share/metainfo)

# Cross-distro CPack packaging (.deb, .rpm, portable .tar.gz)
set(CPACK_PACKAGE_NAME "slate-whiteboard")
set(CPACK_PACKAGE_VENDOR "qntrch")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Native C++20/Qt6 infinite whiteboard and PDF annotator")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/qntrch/Slate")
set(CPACK_PACKAGE_CONTACT "https://github.com/qntrch/Slate")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "qpdf")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "ghostscript")
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Productivity")
set(CPACK_RPM_PACKAGE_REQUIRES "qt6-qtbase-gui, qt6-qtsvg, qt6-qtpdf, qpdf")
include(CPack)
