cmake_minimum_required(VERSION 3.20)
project(JobEngine LANGUAGES CXX)

# ── Language lock: C++20 required ─────────────────────────────────────────────
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Compile gate: zero warnings permitted ─────────────────────────────────────
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic -Werror)
elseif(MSVC)
    add_compile_options(/W4 /WX)
endif()

# Default to Release so -O3 is implied; override with -DCMAKE_BUILD_TYPE=Debug
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# ── Core engine library ───────────────────────────────────────────────────────
add_library(engine STATIC
    engine/job_engine.cpp
    engine/job_engine.h
)
target_include_directories(engine PUBLIC engine)
find_package(Threads REQUIRED)
target_link_libraries(engine PUBLIC Threads::Threads)

# ── Unit tests ────────────────────────────────────────────────────────────────
add_executable(test_engine engine/tests/unit/test_engine.cpp)
target_link_libraries(test_engine PRIVATE engine)

add_executable(test_breaker engine/tests/unit/test_breaker.cpp)
target_link_libraries(test_breaker PRIVATE engine)

# ── Benchmarks ────────────────────────────────────────────────────────────────
add_executable(bench_engine engine/tests/bench/bench_engine.cpp)
target_link_libraries(bench_engine PRIVATE engine)

# ── CTest integration ─────────────────────────────────────────────────────────
enable_testing()
add_test(NAME unit  COMMAND test_engine)
add_test(NAME stress COMMAND test_breaker)
# Benchmarks are informational; not a CTest failure gate.

# ── Sanitizer targets (GCC/Clang only) ───────────────────────────────────────
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")

    # -- UBSan (trap mode) ------------------------------------------------
    # -fsanitize-undefined-trap-on-error needs no libubsan, works on MinGW.
    # Traps on UB (illegal instruction / abort) rather than printing a report.
    add_executable(test_engine_ubsan engine/tests/unit/test_engine.cpp)
    target_link_libraries(test_engine_ubsan PRIVATE engine)
    target_compile_options(test_engine_ubsan PRIVATE
        -fsanitize=undefined
        -fsanitize-undefined-trap-on-error
        -fno-omit-frame-pointer
        -g
    )
    target_link_options(test_engine_ubsan PRIVATE
        -fsanitize=undefined
        -fsanitize-undefined-trap-on-error
    )

    add_executable(test_breaker_ubsan engine/tests/unit/test_breaker.cpp)
    target_link_libraries(test_breaker_ubsan PRIVATE engine)
    target_compile_options(test_breaker_ubsan PRIVATE
        -fsanitize=undefined
        -fsanitize-undefined-trap-on-error
        -fno-omit-frame-pointer
        -g
    )
    target_link_options(test_breaker_ubsan PRIVATE
        -fsanitize=undefined
        -fsanitize-undefined-trap-on-error
    )

    add_test(NAME unit_ubsan   COMMAND test_engine_ubsan)
    add_test(NAME stress_ubsan COMMAND test_breaker_ubsan)

    # -- ASan + UBSan (requires libasan; not available on bare MinGW) ------
    # Probe with a full link test so we don't enable targets that can't link.
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=address,undefined")
    set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=address,undefined")
    check_cxx_source_compiles("int main(){return 0;}" HAVE_ASAN)
    unset(CMAKE_REQUIRED_FLAGS)
    unset(CMAKE_REQUIRED_LINK_OPTIONS)

    if(HAVE_ASAN)
        add_executable(test_engine_asan engine/tests/unit/test_engine.cpp)
        target_link_libraries(test_engine_asan PRIVATE engine)
        target_compile_options(test_engine_asan PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -g
        )
        target_link_options(test_engine_asan PRIVATE
            -fsanitize=address,undefined
        )

        add_executable(test_breaker_asan engine/tests/unit/test_breaker.cpp)
        target_link_libraries(test_breaker_asan PRIVATE engine)
        target_compile_options(test_breaker_asan PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -g
        )
        target_link_options(test_breaker_asan PRIVATE
            -fsanitize=address,undefined
        )

        add_test(NAME unit_asan   COMMAND test_engine_asan)
        add_test(NAME stress_asan COMMAND test_breaker_asan)
        message(STATUS "ASan: ENABLED")
    else()
        message(STATUS "ASan: NOT available on this toolchain (libasan missing) -- ubsan-trap targets still active")
    endif()

endif()
