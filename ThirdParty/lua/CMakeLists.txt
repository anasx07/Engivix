cmake_minimum_required(VERSION 3.10)
project(lua C)

set(LUA_SOURCES
    lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c llex.c
    lmem.c lobject.c lopcodes.c lstate.c lstring.c ltable.c
    ltm.c lundump.c lvm.c lzio.c lparser.c
    lauxlib.c lbaselib.c lcorolib.c ldblib.c liolib.c
    lmathlib.c loadlib.c loslib.c lstrlib.c ltablib.c
    lutf8lib.c linit.c
)

add_library(lua_lib STATIC ${LUA_SOURCES})

target_include_directories(lua_lib PUBLIC .)

# Ensure it's built as C even in a C++ project
set_target_properties(lua_lib PROPERTIES LINKER_LANGUAGE C)
