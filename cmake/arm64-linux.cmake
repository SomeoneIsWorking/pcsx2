# Builds for arm64 Linux on another computer, with clang and the arm64 files of a distribution:
#   cmake -DCMAKE_TOOLCHAIN_FILE=cmake/arm64-linux.cmake -DAVPE_SYSROOT=<folder> -DHOST_PAGE_SIZE=4096 -DHOST_CACHE_LINE_SIZE=64
# The programs run under qemu-aarch64 -L <folder>.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_HOST_SYSTEM_PROCESSOR aarch64) # what BuildParameters.cmake asks

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES AVPE_SYSROOT)
set(CMAKE_SYSROOT "${AVPE_SYSROOT}")
foreach(language C CXX ASM)
	set(CMAKE_${language}_COMPILER_TARGET aarch64-redhat-linux-gnu)
endforeach()
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_ASM_COMPILER clang)
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld")

set(CMAKE_FIND_ROOT_PATH "${AVPE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${AVPE_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR} "${AVPE_SYSROOT}/usr/lib64/pkgconfig:${AVPE_SYSROOT}/usr/share/pkgconfig")
