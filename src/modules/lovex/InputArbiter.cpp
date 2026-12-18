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
