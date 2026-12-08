cmake_minimum_required(VERSION 3.21)
project(omadrawr VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Svg DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omadrawr_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omadrawr_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(omadrawr_core STATIC ${omadrawr_sources})
target_include_directories(omadrawr_core PUBLIC src)
target_link_libraries(omadrawr_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg Qt6::DBus)
target_compile_options(omadrawr_core PUBLIC -Wall -Wextra)

add_executable(omadrawr src/main.cpp src/resources.qrc)
target_link_libraries(omadrawr PRIVATE omadrawr_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(omadrawr_tests tests/omadrawr_tests.cpp src/resources.qrc)
target_link_libraries(omadrawr_tests PRIVATE omadrawr_core Qt6::Test)
target_compile_definitions(omadrawr_tests PRIVATE
  TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME omadrawr_tests COMMAND omadrawr_tests)
set_tests_properties(omadrawr_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
add_test(NAME omadrawr_theme_hook
  COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/theme-hook-smoke.sh)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omadrawr RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omadrawr.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omadrawr.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES icon/OmaDrawr.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omadrawr)
install(FILES share/90-omadrawr-template-icons
  DESTINATION ${CMAKE_INSTALL_DATADIR}/omadrawr
  RENAME theme-set-hook)
install(FILES share/omadrawr-hyprland.lua
  DESTINATION ${CMAKE_INSTALL_DATADIR}/omadrawr)
