cmake_minimum_required(VERSION 3.20)
project(SystemOfSelling VERSION 11.7 LANGUAGES CXX)
if(NOT WIN32)
    message(FATAL_ERROR "System of Selling runs on Windows 10/11. Build using a Windows compiler.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(SystemOfSelling WIN32 src/main.cpp src/db.cpp src/db.h src/reports.cpp src/reports.h src/media.cpp src/media.h src/auth.cpp src/auth.h src/barcode.cpp src/barcode.h src/ui.h src/pdf.cpp src/pdf.h)
target_sources(SystemOfSelling PRIVATE src/coupons.cpp src/coupons.h)
target_sources(SystemOfSelling PRIVATE src/maintenance.cpp src/maintenance.h)
target_sources(SystemOfSelling PRIVATE src/forecast.cpp src/forecast.h)
target_compile_definitions(SystemOfSelling PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
target_link_libraries(SystemOfSelling PRIVATE comctl32 shell32 ole32 uuid comdlg32 gdiplus bcrypt winspool)
if(MSVC)
    # Link the C++ runtime into the EXE for a minimal Windows delivery.
    set_property(TARGET SystemOfSelling PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_options(SystemOfSelling PRIVATE /W4 /utf-8)
else()
    target_compile_options(SystemOfSelling PRIVATE -Wall -Wextra)
    target_link_options(SystemOfSelling PRIVATE -municode)
endif()

# Build All creates a separate delivery folder beside the compiled executable.
# Only the executable and rebuildable source are copied. AppData is untouched.
set(SOS_DELIVERY_DIR "$<TARGET_FILE_DIR:SystemOfSelling>/System_of_Selling")
add_custom_target(PrepareDelivery ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${SOS_DELIVERY_DIR}/Code"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:SystemOfSelling>" "${SOS_DELIVERY_DIR}/SystemOfSelling.exe"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/src" "${SOS_DELIVERY_DIR}/Code/src"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt" "${SOS_DELIVERY_DIR}/Code/CMakeLists.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "${SOS_DELIVERY_DIR}/Code/README.md"
    DEPENDS SystemOfSelling
    COMMENT "Preparing System_of_Selling: EXE and Code only"
    VERBATIM
)
