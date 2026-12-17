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

#include <chrono>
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

struct ClaimEntry
{
	Claims claims;
	std::chrono::steady_clock::time_point refreshed;
};

std::mutex claimsMutex;
std::unordered_map<const void *, ClaimEntry> claims;
constexpr auto CLAIM_TIMEOUT = std::chrono::milliseconds(1000);

void pruneExpiredLocked(std::chrono::steady_clock::time_point now)
{
	for (auto it = claims.begin(); it != claims.end();)
	{
		if (now - it->second.refreshed > CLAIM_TIMEOUT)
			it = claims.erase(it);
		else
			++it;
	}
}

} // namespace

void setClaims(const void *owner, bool mouse, bool keyboard)
{
	if (owner == nullptr)
		return;

	std::lock_guard<std::mutex> lock(claimsMutex);
	auto now = std::chrono::steady_clock::now();
	pruneExpiredLocked(now);
	if (!mouse && !keyboard)
		claims.erase(owner);
	else
		claims[owner] = ClaimEntry{Claims{mouse, keyboard}, now};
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
	auto now = std::chrono::steady_clock::now();
	pruneExpiredLocked(now);
	for (const auto &entry : claims)
	{
		result.mouse = result.mouse || entry.second.claims.mouse;
		result.keyboard = result.keyboard || entry.second.claims.keyboard;
	}
	return result;
}

} // input_arbiter
} // lovex
} // love
