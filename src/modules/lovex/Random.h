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
