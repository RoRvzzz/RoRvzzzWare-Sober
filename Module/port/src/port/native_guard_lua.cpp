
#include <lua.h>

extern "C" void orion_native_push_message(lua_State* L, const char* msg)
{
    lua_pushstring(L, msg ? msg : "native error");
}
