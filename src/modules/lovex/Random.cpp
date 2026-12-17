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

#include "Random.h"
#include "common/Exception.h"

// STD
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <chrono>

namespace love
{
namespace lovex
{

namespace
{

constexpr double DOUBLE_SCALE = 1.0 / 9007199254740992.0; // 2^53

inline uint32_t rotl32(uint32_t x, int k)
{
	return (x << k) | (x >> (32 - k));
}

inline uint64_t rotl64(uint64_t x, int k)
{
	return (x << k) | (x >> (64 - k));
}

inline uint64_t splitmix64(uint64_t &state)
{
	state += 0x9e3779b97f4a7c15ULL;
	uint64_t z = state;
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

struct Xoshiro128
{
	uint32_t s[4] = {0, 0, 0, 0};

	void seed(uint64_t value)
	{
		for (uint32_t &word : s)
			word = (uint32_t) splitmix64(value);
		if ((s[0] | s[1] | s[2] | s[3]) == 0)
			s[0] = 1;
	}

	inline uint32_t next32()
	{
		const uint32_t result = rotl32(s[1] * 5, 7) * 9;
		const uint32_t t = s[1] << 9;
		s[2] ^= s[0];
		s[3] ^= s[1];
		s[1] ^= s[2];
		s[0] ^= s[3];
		s[2] ^= t;
		s[3] = rotl32(s[3], 11);
		return result;
	}
};

struct Xoshiro256
{
	uint64_t s[4] = {0, 0, 0, 0};

	void seed(uint64_t value)
	{
		for (uint64_t &word : s)
			word = splitmix64(value);
		if ((s[0] | s[1] | s[2] | s[3]) == 0)
			s[0] = 1;
	}

	inline uint64_t next64()
	{
		const uint64_t result = rotl64(s[1] * 5, 7) * 9;
		const uint64_t t = s[1] << 17;
		s[2] ^= s[0];
		s[3] ^= s[1];
		s[1] ^= s[2];
		s[0] ^= s[3];
		s[2] ^= t;
		s[3] = rotl64(s[3], 45);
		return result;
	}
};

struct ChaCha20
{
	uint32_t key[8] = {};
	uint32_t nonce[3] = {};
	uint32_t counter = 0;
	uint32_t block[16] = {};
	int index = 16;

	static uint32_t entropyWord()
	{
		std::random_device device;
		return ((uint32_t) device() << 16) ^ (uint32_t) device() ^
			(uint32_t) std::chrono::high_resolution_clock::now().time_since_epoch().count();
	}

	void seedEntropy()
	{
		for (uint32_t &word : key)
			word = entropyWord();
		for (uint32_t &word : nonce)
			word = entropyWord();
		counter = 0;
		index = 16;
	}

	void seed(uint64_t value)
	{
		for (uint32_t &word : key)
			word = (uint32_t) splitmix64(value);
		for (uint32_t &word : nonce)
			word = (uint32_t) splitmix64(value);
		counter = 0;
		index = 16;
	}

	static inline void quarter(uint32_t &a, uint32_t &b, uint32_t &c, uint32_t &d)
	{
		a += b; d ^= a; d = rotl32(d, 16);
		c += d; b ^= c; b = rotl32(b, 12);
		a += b; d ^= a; d = rotl32(d, 8);
		c += d; b ^= c; b = rotl32(b, 7);
	}

	void generate()
	{
		uint32_t state[16] = {
			0x61707865, 0x3320646e, 0x79622d32, 0x6b206574,
			key[0], key[1], key[2], key[3],
			key[4], key[5], key[6], key[7],
			counter, nonce[0], nonce[1], nonce[2]
		};
		uint32_t working[16];
		std::memcpy(working, state, sizeof(state));
		for (int round = 0; round < 10; round++)
		{
			quarter(working[0], working[4], working[8], working[12]);
			quarter(working[1], working[5], working[9], working[13]);
			quarter(working[2], working[6], working[10], working[14]);
			quarter(working[3], working[7], working[11], working[15]);
			quarter(working[0], working[5], working[10], working[15]);
			quarter(working[1], working[6], working[11], working[12]);
			quarter(working[2], working[7], working[8], working[13]);
			quarter(working[3], working[4], working[9], working[14]);
		}
		for (int i = 0; i < 16; i++)
			block[i] = working[i] + state[i];
		counter++;
		index = 0;
	}

	inline uint32_t next32()
	{
		if (index >= 16)
			generate();
		return block[index++];
	}
};

} // namespace

struct RNG::Engine
{
	virtual ~Engine() {}
	virtual void seed(uint64_t value) = 0;
	virtual void seedEntropy() = 0;
	virtual uint64_t next64() = 0;
};

struct FastEngine : public RNG::Engine
{
	Xoshiro128 state;
	void seed(uint64_t value) override { state.seed(value); }
	void seedEntropy() override { state.seed((uint64_t) std::random_device{}()); }
	uint64_t next64() override
	{
		uint64_t high = state.next32();
		uint64_t low = state.next32();
		return (high << 32) | low;
	}
};

struct DefaultEngine : public RNG::Engine
{
	Xoshiro256 state;
	void seed(uint64_t value) override { state.seed(value); }
	void seedEntropy() override
	{
		std::random_device device;
		uint64_t seedValue = ((uint64_t) device() << 32) ^ (uint64_t) device();
		seedValue ^= (uint64_t) std::chrono::high_resolution_clock::now().time_since_epoch().count();
		state.seed(seedValue);
	}
	uint64_t next64() override { return state.next64(); }
};

struct SecureEngine : public RNG::Engine
{
	ChaCha20 state;
	void seed(uint64_t value) override { state.seed(value); }
	void seedEntropy() override { state.seedEntropy(); }
	uint64_t next64() override
	{
		uint64_t high = state.next32();
		uint64_t low = state.next32();
		return (high << 32) | low;
	}
};

bool parseRNGFlavor(const std::string &name, RNG::Flavor &flavor)
{
	if (name == "fast" || name == "xoshiro128")
	{
		flavor = RNG::FAST;
		return true;
	}
	if (name == "default" || name == "xoshiro256")
	{
		flavor = RNG::DEFAULT;
		return true;
	}
	if (name == "secure" || name == "chacha20")
	{
		flavor = RNG::SECURE;
		return true;
	}
	return false;
}

RNG::RNG(Flavor flavor, uint64_t seed)
	: flavorValue(flavor)
{
	switch (flavor)
	{
		case FAST:
			engine = std::make_unique<FastEngine>();
			break;
		case DEFAULT:
			engine = std::make_unique<DefaultEngine>();
			break;
		case SECURE:
			engine = std::make_unique<SecureEngine>();
			break;
	}
	engine->seed(seed);
}

RNG::RNG(Flavor flavor)
	: flavorValue(flavor)
{
	switch (flavor)
	{
		case FAST:
			engine = std::make_unique<FastEngine>();
			break;
		case DEFAULT:
			engine = std::make_unique<DefaultEngine>();
			break;
		case SECURE:
			engine = std::make_unique<SecureEngine>();
			break;
	}
	engine->seedEntropy();
}

RNG::~RNG() = default;

void RNG::seed(uint64_t value)
{
	engine->seed(value);
}

double RNG::random()
{
	uint64_t bits = engine->next64();
	return (double) (bits >> 11) * DOUBLE_SCALE;
}

int64_t RNG::integer(int64_t min, int64_t max)
{
	if (min > max)
		throw Exception("random integer range is empty");

	uint64_t low = (uint64_t) min;
	uint64_t high = (uint64_t) max;
	uint64_t count = high - low + 1;
	if (count == 1)
		return min;
	if (count == 0)
		return (int64_t) engine->next64();

	uint64_t limit = UINT64_MAX - (UINT64_MAX % count);
	for (;;)
	{
		uint64_t value = engine->next64();
		if (value < limit)
			return (int64_t) (low + value % count);
	}
}

Vec2 RNG::direction()
{
	double x, y, lengthSquared;
	do
	{
		x = random() * 2.0 - 1.0;
		y = random() * 2.0 - 1.0;
		lengthSquared = x * x + y * y;
	} while (lengthSquared > 1.0 || lengthSquared == 0.0);

	double inv = 1.0 / std::sqrt(lengthSquared);
	return Vec2(x * inv, y * inv);
}

const char *RNG::flavorName() const
{
	switch (flavorValue)
	{
		case FAST: return "fast";
		case DEFAULT: return "default";
		case SECURE: return "secure";
	}
	return "unknown";
}

} // lovex
} // love
