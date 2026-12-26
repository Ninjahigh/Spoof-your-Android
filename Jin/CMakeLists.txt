cmake_minimum_required(VERSION 3.22.1)
project(personaz LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_library(personaz SHARED
    main.cpp
    config.cpp
    spoof_hooks.cpp
)

target_include_directories(personaz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_options(personaz PRIVATE
    -Wall
    -Wextra
    -Werror=return-type
    -fvisibility=hidden
    -fvisibility-inlines-hidden
    -ffunction-sections
    -fdata-sections
    -fno-rtti
    -O2
)

target_link_options(personaz PRIVATE
    -Wl,--gc-sections
    -Wl,--exclude-libs,ALL
    -Wl,-z,max-page-size=16384
)

find_library(log-lib log)

target_link_libraries(personaz
    ${log-lib}
)
