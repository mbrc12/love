#pragma once

#include "common/runtime.h"

namespace love
{
namespace lovex
{

// Attaches the lovex.util.StateMachine constructor to the given module table.
void openStateMachine(lua_State *L, int moduleIndex);

} // lovex
} // love
