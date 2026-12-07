cmake_minimum_required(VERSION 3.16)
project(pimapper VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PIMAPPER_BUILD_PLAYER "Compilar executavel headless DRM/KMS + GLES2 + V4L2" ON)
option(PIMAPPER_BUILD_TESTS "Compilar testes unitarios do nucleo" ON)
option(PIMAPPER_RPI3_OPTIMIZE "Aplicar flags de otimizacao Cortex-A53/NEON/LTO/strip" ON)

# Em ambientes sem Linux (ex.: host Windows), compila apenas nucleo + testes
if(NOT UNIX OR APPLE)
    set(PIMAPPER_BUILD_PLAYER OFF)
endif()

# ==============================================================================
# Biblioteca de nucleo (independente de GPU/OS — testavel em host e no Pi)
# ==============================================================================
add_library(pimapper_core STATIC
    src/core/Homography.cpp
    src/core/Surface.cpp
    src/core/Project.cpp
)
target_include_directories(pimapper_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(MSVC)
    target_compile_options(pimapper_core PRIVATE /W4 /O2)
else()
    target_compile_options(pimapper_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ==============================================================================
# Executavel Headless Player (Raspberry Pi 3 B+ — Linux armhf)
# ==============================================================================
if(PIMAPPER_BUILD_PLAYER)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DRM REQUIRED libdrm)
    pkg_check_modules(GBM REQUIRED gbm)
    pkg_check_modules(EGL REQUIRED egl)
    pkg_check_modules(GLESV2 REQUIRED glesv2)
    pkg_check_modules(FFMPEG REQUIRED libavformat libavcodec libavutil)

    add_executable(pimapper
        src/render/DrmContext.cpp
        src/render/GlRenderer.cpp
        src/video/VideoDecoder.cpp
        src/video/MediaCache.cpp
        src/app/PlayerApp.cpp
        src/app/main.cpp
    )

    target_link_libraries(pimapper PRIVATE
        pimapper_core
        ${DRM_LIBRARIES}
        ${GBM_LIBRARIES}
        ${EGL_LIBRARIES}
        ${GLESV2_LIBRARIES}
        ${FFMPEG_LIBRARIES}
        pthread
    )

    target_include_directories(pimapper PRIVATE
        ${DRM_INCLUDE_DIRS}
        ${GBM_INCLUDE_DIRS}
        ${EGL_INCLUDE_DIRS}
        ${GLESV2_INCLUDE_DIRS}
        ${FFMPEG_INCLUDE_DIRS}
    )

    # Flags de otimizacao enxuta para Raspberry Pi 3 B+ (Cortex-A53 32-bit armhf)
    if(PIMAPPER_RPI3_OPTIMIZE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        set(PIMAPPER_OPT_FLAGS
            -O3
            -ffunction-sections
            -fdata-sections
            -fno-rtti
            -fvisibility=hidden
            -DNDEBUG
        )
        # Flags de arquitetura ARMv8-A 32-bit apenas quando o alvo for ARM 32-bit
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|armv7)")
            list(APPEND PIMAPPER_OPT_FLAGS
                -mcpu=cortex-a53
                -mfpu=neon-fp-armv8
                -mfloat-abi=hard
            )
        endif()

        target_compile_options(pimapper_core PRIVATE ${PIMAPPER_OPT_FLAGS})
        target_compile_options(pimapper PRIVATE ${PIMAPPER_OPT_FLAGS})
        target_link_options(pimapper PRIVATE -Wl,--gc-sections -Wl,--as-needed)

        # Link-Time Optimization (LTO)
        include(CheckIPOSupported)
        check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
        if(ipo_supported)
            set_property(TARGET pimapper_core PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
            set_property(TARGET pimapper PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
        endif()

        # Strip automatico no build Release
        if(CMAKE_BUILD_TYPE STREQUAL "Release")
            add_custom_command(TARGET pimapper POST_BUILD
                COMMAND ${CMAKE_STRIP} --strip-all $<TARGET_FILE:pimapper>
                COMMENT "Removendo simbolos de debug (strip) do binario pimapper"
            )
        endif()
    endif()

    install(TARGETS pimapper RUNTIME DESTINATION /usr/local/bin)
endif()

# ==============================================================================
# Testes Unitarios (CTest)
# ==============================================================================
if(PIMAPPER_BUILD_TESTS)
    enable_testing()
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE pimapper_core)
    add_test(NAME pimapper_core_tests COMMAND test_core)
endif()
