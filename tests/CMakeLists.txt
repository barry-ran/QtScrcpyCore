cmake_minimum_required(VERSION 3.19)
project(QtScrcpyCoreInputTests LANGUAGES CXX)

enable_testing()
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
set(QT_DESIRED_VERSION ${QT_VERSION_MAJOR})
set(QSC_DEPLOY_PATH "${CMAKE_CURRENT_BINARY_DIR}/runtime")
file(MAKE_DIRECTORY "${QSC_DEPLOY_PATH}")
add_subdirectory(.. core)

add_executable(keymap_input_test keymap_input_test.cpp)
target_compile_features(keymap_input_test PRIVATE cxx_std_11)
target_include_directories(keymap_input_test PRIVATE
    ../src/common
    ../src/device/android
    ../src/device/controller
    ../src/device/controller/inputconvert
)
target_link_libraries(keymap_input_test PRIVATE QtScrcpyCore Qt${QT_VERSION_MAJOR}::Widgets)
set_target_properties(keymap_input_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${QSC_DEPLOY_PATH}/$<0:>")
add_test(NAME keymap_input COMMAND keymap_input_test)
set_tests_properties(keymap_input PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
