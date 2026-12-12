# cmake/aarch64-linux-gnu.cmake -- cross toolchain for aarch64 Linux.
# Usage:
#   cmake -S . -B build-aarch64 -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu.cmake
#
# Target libraries (libpng/freetype/sdl2/x11 for arm64) come from the
# multiarch packages: sudo dpkg --add-architecture arm64 and install
# libpng-dev:arm64 etc.  The font-packing host tool runs under
# qemu-user (CMAKE_C_CROSSCOMPILING_EMULATOR); the emulator resolves
# the aarch64 libc through the multiarch sysroot directory.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_C_FLAGS_INIT "")
set(CMAKE_C_CROSSCOMPILING_EMULATOR
    qemu-aarch64-static "-L" "/usr/aarch64-linux-gnu")
set(CMAKE_FIND_ROOT_PATH "/usr/aarch64-linux-gnu")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
