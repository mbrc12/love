/**
 * Copyright (c) 2006-2026 LOVE Development Team
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 **/

#include "InputArbiter.h"

#include <mutex>
#include <unordered_map>

namespace love
{
namespace lovex
{
namespace input_arbiter
{

namespace
{

std::mutex claimsMutex;
std::unordered_map<const void *, Claims> claims;

} // namespace

void setClaims(const void *owner, bool mouse, bool keyboard)
{
	if (owner == nullptr)
		return;

	std::lock_guard<std::mutex> lock(claimsMutex);
	if (!mouse && !keyboard)
		claims.erase(owner);
	else
		claims[owner] = Claims{mouse, keyboard};
}

void clearClaims(const void *owner)
{
	if (owner == nullptr)
		return;

	std::lock_guard<std::mutex> lock(claimsMutex);
	claims.erase(owner);
}

Claims getClaims()
{
	Claims result;
	std::lock_guard<std::mutex> lock(claimsMutex);
	for (const auto &entry : claims)
	{
		result.mouse = result.mouse || entry.second.mouse;
		result.keyboard = result.keyboard || entry.second.keyboard;
	}
	return result;
}

} // input_arbiter
} // lovex
} // love
