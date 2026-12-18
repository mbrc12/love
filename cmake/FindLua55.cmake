# FindLua55.cmake — find Lua 5.5 for love's `find_package(Lua55 REQUIRED)`.
#
# This workspace builds LÖVE without LuaJIT, against Lua 5.5. Lua is handled by this module
# rather than by CMake's stock FindLua, because Homebrew's lua@5.5 is keg-only and installs
# its headers under include/lua5.5, which the stock module does not look into.
#
# Override the prefix with -DLUA55_ROOT=<prefix> or the LUA55_ROOT environment variable.
# Default: /opt/homebrew/opt/lua@5.5

if(NOT LUA55_ROOT)
    set(LUA55_ROOT "$ENV{LUA55_ROOT}")
endif()
if(NOT LUA55_ROOT)
    set(LUA55_ROOT "/opt/homebrew/opt/lua@5.5")
endif()

find_path(LUA55_INCLUDE_DIR
    NAMES lua.h
    HINTS "${LUA55_ROOT}"
    PATH_SUFFIXES include/lua5.5 include/lua55 include
)

find_library(LUA55_LIBRARY
    NAMES lua5.5 lua55 lua
    HINTS "${LUA55_ROOT}"
    PATH_SUFFIXES lib
)

# Read the patch level out of lua.h so the version can be reported and checked.
if(LUA55_INCLUDE_DIR AND EXISTS "${LUA55_INCLUDE_DIR}/lua.h")
    file(STRINGS "${LUA55_INCLUDE_DIR}/lua.h" LUA55_VERSION_LINE
        REGEX "^#define LUA_VERSION_(MAJOR|MINOR|RELEASE)[ \t]+[0-9]+")
    string(REGEX MATCH "LUA_VERSION_MAJOR[ \t]+([0-9]+)" _ "${LUA55_VERSION_LINE}")
    set(LUA55_VERSION_MAJOR "${CMAKE_MATCH_1}")
    string(REGEX MATCH "LUA_VERSION_MINOR[ \t]+([0-9]+)" _ "${LUA55_VERSION_LINE}")
    set(LUA55_VERSION_MINOR "${CMAKE_MATCH_1}")
    string(REGEX MATCH "LUA_VERSION_RELEASE[ \t]+([0-9]+)" _ "${LUA55_VERSION_LINE}")
    set(LUA55_VERSION_RELEASE "${CMAKE_MATCH_1}")
    if(LUA55_VERSION_MAJOR AND LUA55_VERSION_MINOR)
        set(LUA55_VERSION "${LUA55_VERSION_MAJOR}.${LUA55_VERSION_MINOR}.${LUA55_VERSION_RELEASE}")
    endif()
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Lua55
    REQUIRED_VARS LUA55_LIBRARY LUA55_INCLUDE_DIR
    VERSION_VAR LUA55_VERSION
)

# love's CMakeLists does not include lua.h from a versioned directory, so the include dir is
# the one holding lua.h.
set(LUA_INCLUDE_DIR "${LUA55_INCLUDE_DIR}")
set(LUA_LIBRARY "${LUA55_LIBRARY}")

mark_as_advanced(LUA55_INCLUDE_DIR LUA55_LIBRARY)
