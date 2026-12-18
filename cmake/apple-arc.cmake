# Included through -DCMAKE_PROJECT_INCLUDE so ARC applies without touching love/ sources.
#
# LÖVE's Xcode projects build every Objective-C/C++ file with CLANG_ENABLE_OBJC_ARC = YES
# (platform/xcode/{love,liblove}.xcodeproj, target build settings). LÖVE's CMake build does
# not: it adds -fobjc-arc for love_3p_luahttps only. Without ARC the Metal renderer keeps
# autoreleased encoders in raw ivars, so they are deallocated while still open and the process
# aborts with "Command encoder released without endEncoding" (or faults outright).
#
# love's CMakeLists only enables C and CXX, so .mm files are compiled as CXX and cannot be
# told apart from .cpp files by a compile option. Enabling OBJCXX maps .mm to that language,
# which lets the generator expression below target Objective-C only.
enable_language(OBJC OBJCXX)

set(CMAKE_OBJCXX_STANDARD 17)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)

add_compile_options("$<$<COMPILE_LANGUAGE:OBJC,OBJCXX>:-fobjc-arc>")
