# Lua plugins: the runtime, the per-plugin store and the host thread. The Lua
# archive is linked here, so every product that links this module gets it.
add_library(kobalt_plugins STATIC
    lua_plugin.cpp
    plugin_host.cpp
    plugin_store.cpp)
set_target_properties(kobalt_plugins PROPERTIES AUTOMOC OFF POSITION_INDEPENDENT_CODE ON)
target_link_libraries(kobalt_plugins
    PUBLIC ${qt_core} kobalt_reading kobalt_support
    PRIVATE "${prefix}/lib/liblua.a")
target_include_directories(kobalt_plugins SYSTEM PRIVATE "${prefix}/include")
