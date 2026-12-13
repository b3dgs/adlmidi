# CMake toolchain of the Linux ARM32 library (ARMv7, hard-float, natives/linux-arm32), cross-compiled on Linux x64
# with the GNU cross compilers of Debian and Ubuntu (package g++-arm-linux-gnueabihf). The C test runs under QEMU
# user mode (package qemu-user), with the libraries of the cross compilers.
#
# Usage: scripts/build-native.sh natives/linux-arm32 -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-linux-arm32.cmake
# A local check: CI builds this platform in a manylinux container (scripts/build-linux-container.sh) for an old glibc.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)
set(CMAKE_CROSSCOMPILING_EMULATOR qemu-arm -L /usr/arm-linux-gnueabihf)
