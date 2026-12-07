# Toolchain CMake para cross-compile (Linux x86_64 -> Raspberry Pi 3 B+ armhf 32-bit)
# Requer: gcc-arm-linux-gnueabihf, g++-arm-linux-gnueabihf e sysroot do Raspberry Pi OS Bookworm 32-bit.
# Uso:
#   cmake -B build-rpi3 -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-rpi3-armhf.cmake \
#         -DRPI_SYSROOT=/caminho/para/sysroot -DCMAKE_BUILD_TYPE=Release

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR armv7l)

set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)
set(CMAKE_STRIP arm-linux-gnueabihf-strip)

if(DEFINED RPI_SYSROOT AND NOT "${RPI_SYSROOT}" STREQUAL "")
    set(CMAKE_SYSROOT "${RPI_SYSROOT}")
    set(CMAKE_FIND_ROOT_PATH "${RPI_SYSROOT}")
    set(ENV{PKG_CONFIG_DIR} "")
    set(ENV{PKG_CONFIG_LIBDIR} "${RPI_SYSROOT}/usr/lib/arm-linux-gnueabihf/pkgconfig:${RPI_SYSROOT}/usr/share/pkgconfig")
    set(ENV{PKG_CONFIG_SYSROOT_DIR} "${RPI_SYSROOT}")
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
