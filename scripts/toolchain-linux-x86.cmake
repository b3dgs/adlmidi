# CMake toolchain of the Linux x86 32-bit library (i686, natives/linux-x86), cross-compiled on Linux x64 with the
# GNU cross compilers of Debian and Ubuntu (package g++-i686-linux-gnu). The C test runs natively, through the
# dynamic loader of the cross compilers' libraries (the x64 kernel runs 32-bit programs).
#
# Usage: scripts/build-native.sh natives/linux-x86 -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-linux-x86.cmake
# A local check: CI builds this platform in a manylinux container (scripts/build-linux-container.sh) for an old glibc.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(CMAKE_C_COMPILER i686-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER i686-linux-gnu-g++)
set(CMAKE_CROSSCOMPILING_EMULATOR
    /usr/i686-linux-gnu/lib/ld-linux.so.2 --library-path /usr/i686-linux-gnu/lib)
