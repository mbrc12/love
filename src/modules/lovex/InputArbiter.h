#pragma once

namespace love
{
namespace lovex
{
namespace input_arbiter
{

struct Claims
{
	bool mouse = false;
	bool keyboard = false;
};

// Internal priority bridge between UI contexts and lovex.input. No Lua API.
void setClaims(const void *owner, bool mouse, bool keyboard);
void clearClaims(const void *owner);
Claims getClaims();

} // input_arbiter
} // lovex
} // love
