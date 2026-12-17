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

#pragma once

#include "Vec.h"

#include <cstdint>
#include <memory>
#include <string>

namespace love
{
namespace lovex
{

class RNG
{
public:
	enum Flavor
	{
		FAST,
		DEFAULT,
		SECURE
	};

	RNG(Flavor flavor, uint64_t seed);
	RNG(Flavor flavor);
	~RNG();

	void seed(uint64_t seed);
	double random();
	int64_t integer(int64_t min, int64_t max);
	Vec2 direction();

	Flavor flavor() const { return flavorValue; }
	const char *flavorName() const;

public:
	struct Engine;

private:
	std::unique_ptr<Engine> engine;
	Flavor flavorValue;
};

bool parseRNGFlavor(const std::string &name, RNG::Flavor &flavor);

} // lovex
} // love
