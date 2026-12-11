cmake_minimum_required(VERSION 3.24)

project(DictatorMDWindows LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT WIN32)
  message(FATAL_ERROR "The Windows prototype must be built on Windows.")
endif()

if (MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_BACKEND_DL ON CACHE BOOL "" FORCE)
set(GGML_CPU_ALL_VARIANTS ON CACHE BOOL "" FORCE)
# A portable CPU baseline must not inherit the build runner's instruction set.
foreach(feature AVX AVX2 FMA F16C)
  set(GGML_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(../../whisper.cpp whisper-build EXCLUDE_FROM_ALL)

set(MINIAUDIO_DIR "${CMAKE_BINARY_DIR}/miniaudio")
file(MAKE_DIRECTORY "${MINIAUDIO_DIR}")
file(DOWNLOAD
  "https://raw.githubusercontent.com/mackron/miniaudio/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6/miniaudio.h"
  "${MINIAUDIO_DIR}/miniaudio.h"
  EXPECTED_HASH SHA256=6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e
  TLS_VERIFY ON)

add_library(dictator_windows_core STATIC
  src/AudioCapture.cpp src/DictationPipeline.cpp src/FocusTracker.cpp
  src/TextInjector.cpp src/ModelDownload.cpp src/HotkeyManager.cpp)
target_include_directories(dictator_windows_core PUBLIC src PRIVATE "${MINIAUDIO_DIR}")
target_compile_definitions(dictator_windows_core PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(dictator_windows_core PUBLIC whisper user32 ole32 oleaut32 uuid winhttp bcrypt)

add_executable(DictatorMDWindows WIN32
  src/App.cpp
  src/TrayIcon.cpp
  src/main.cpp
  resources/App.rc
)

target_include_directories(DictatorMDWindows PRIVATE src)
target_include_directories(DictatorMDWindows PRIVATE resources)

set_target_properties(DictatorMDWindows PROPERTIES
  OUTPUT_NAME "Dictator-md"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

target_compile_definitions(DictatorMDWindows PRIVATE
  UNICODE
  _UNICODE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
)

target_link_libraries(DictatorMDWindows PRIVATE
  dictator_windows_core
  comdlg32
  comctl32
  dwmapi
  uxtheme
  gdi32
  user32
  shell32
  ole32
  uuid
)

if (MSVC)
  target_link_options(DictatorMDWindows PRIVATE /MANIFEST:NO)
  target_compile_options(dictator_windows_core PRIVATE /utf-8 /EHsc)
  target_compile_options(DictatorMDWindows PRIVATE /utf-8 /EHsc)
endif()

enable_testing()
add_executable(WindowsTests tests/WindowsTests.cpp)
target_link_libraries(WindowsTests PRIVATE dictator_windows_core gdi32 dbghelp)
if (MSVC)
  target_compile_options(dictator_windows_core PRIVATE /Zi)
  target_compile_options(WindowsTests PRIVATE /Zi)
  target_link_options(WindowsTests PRIVATE /DEBUG)
endif()
set_target_properties(WindowsTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_executable(WindowsUITestApp WIN32 src/App.cpp src/TrayIcon.cpp src/main.cpp resources/App.rc)
target_compile_definitions(WindowsUITestApp PRIVATE DICTATOR_TESTING)
target_include_directories(WindowsUITestApp PRIVATE resources)
target_link_libraries(WindowsUITestApp PRIVATE dictator_windows_core comdlg32 comctl32 dwmapi uxtheme gdi32 shell32)
set_target_properties(WindowsUITestApp PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
if (MSVC)
  target_compile_options(WindowsUITestApp PRIVATE /utf-8 /EHsc)
  target_link_options(WindowsUITestApp PRIVATE /MANIFEST:NO)
endif()
add_test(NAME WindowsCore COMMAND WindowsTests)
add_test(NAME WindowsUI COMMAND WindowsTests --ui "$<TARGET_FILE:WindowsUITestApp>")
add_test(NAME WindowsUI125 COMMAND WindowsTests --ui "$<TARGET_FILE:WindowsUITestApp>")
add_test(NAME WindowsUI150 COMMAND WindowsTests --ui "$<TARGET_FILE:WindowsUITestApp>")
set_tests_properties(WindowsUI125 PROPERTIES ENVIRONMENT "DICTATOR_TEST_DPI=120")
set_tests_properties(WindowsUI150 PROPERTIES ENVIRONMENT "DICTATOR_TEST_DPI=144")
set_tests_properties(WindowsCore WindowsUI WindowsUI125 WindowsUI150 PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
configure_file(resources/Update.ps1 ${CMAKE_BINARY_DIR}/Update.ps1 COPYONLY)
add_custom_target(windows_runtime ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_FILE_DIR:whisper>" "$<TARGET_FILE_DIR:DictatorMDWindows>"
  DEPENDS DictatorMDWindows WindowsTests WindowsUITestApp)
