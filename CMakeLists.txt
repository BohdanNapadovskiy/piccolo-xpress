cmake_minimum_required(VERSION 3.25)
project(PiccoloXpress LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif ()

add_library(piccolo_warnings INTERFACE)

# MSVC = TRUE для компіляторів з MSVC-подібним командним рядком (прапорці через "/"):
#   cl.exe (Visual Studio / Build Tools), clang-cl.
# else: компілятори з GCC-подібним командним рядком (прапорці через "-"):
#   GCC (Linux, MinGW), Clang, AppleClang, Intel icx.
# Примітка: $<CXX_COMPILER_ID:MSVC> для clang-cl = FALSE (його ID — Clang), тому тут саме if(MSVC).
if(MSVC)
    target_compile_options(piccolo_warnings INTERFACE
            /W4             # високий рівень попереджень (аналог -Wall -Wextra)
            /permissive-    # суворе дотримання стандарту C++
            /utf-8          # вихідні файли та рядки в UTF-8
            /external:W0    # без попереджень із чужих заголовків (Boost, gtest...)
    )
else()
    target_compile_options(piccolo_warnings INTERFACE
            -Wall -Wextra -Wpedantic
            -Wshadow -Wnon-virtual-dtor -Wold-style-cast
            -Wcast-align -Wunused -Woverloaded-virtual
            -Wconversion -Wsign-conversion -Wnull-dereference
            -Wdouble-promotion -Wformat=2
            -Werror=return-type
    )
endif()


add_subdirectory(src)
add_subdirectory(emulator)
add_subdirectory(connector)

enable_testing()
add_subdirectory(tests)
