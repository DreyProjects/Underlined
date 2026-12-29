cmake_minimum_required(VERSION 3.20)
project(Underlined LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(Underlined WIN32 
  src/main.cpp src/document_view.cpp src/graphics.cpp src/settings.cpp src/extractor.cpp src/open_pdf.cpp src/recents.cpp
  src/info_view.cpp src/updates.cpp src/app.rc)
target_compile_definitions(Underlined PRIVATE UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
target_link_libraries(Underlined PRIVATE 
  d2d1 dwrite dwmapi uxtheme uuid comctl32 comdlg32 shell32 advapi32 shlwapi winhttp user32 gdi32)

if(MSVC)
  target_compile_options(Underlined PRIVATE /W4 /utf-8)
  target_link_options(Underlined PRIVATE /MANIFEST:NO)
else()
  target_compile_options(Underlined PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
  # -static: el .exe funciona sin copiar las DLL del compilador.
  target_link_options(Underlined PRIVATE -municode -static)
endif()
