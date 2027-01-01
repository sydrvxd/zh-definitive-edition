/*
**	Definitive Edition
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The square root of the processor against the one of GameMath: the same bits, otherwise two computers play two different matches.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>

#include "Lib/ExactSqrt.h"

namespace
{
template<class To, class From> To bitsOf(From value)
{
	To bits;
	static_assert(sizeof(bits) == sizeof(value));
	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

bool isSame(uint32_t bits)
{
	const float x = bitsOf<float>(bits);
	return bitsOf<uint32_t>(exactSqrt(x)) == bitsOf<uint32_t>(gm_sqrtf(x));
}

bool isSame(uint64_t bits)
{
	const double x = bitsOf<double>(bits);
	return bitsOf<uint64_t>(exactSqrt(x)) == bitsOf<uint64_t>(gm_sqrt(x));
}
}

TEST(ExactSqrt, FloatEveryMantissa)
{
	// The result depends on the mantissa and on whether the exponent is odd or even
	uint32_t different = 0;
	for (uint32_t mantissa = 0; mantissa < 0x800000; ++mantissa)
		different += !isSame(0x3F800000u | mantissa) + !isSame(0x40000000u | mantissa);
	EXPECT_EQ(different, 0u);
}

TEST(ExactSqrt, FloatEveryExponent)
{
	// All exponents and signs: zero, very small numbers, infinity, not-a-numbers and negative ones too
	uint32_t different = 0;
	for (uint32_t exponent = 0; exponent < 512; ++exponent)
		for (uint32_t mantissa = 0; mantissa < 0x800000; mantissa += mantissa < 64 ? 1 : 4099)
			different += !isSame(exponent << 23 | mantissa) + !isSame(exponent << 23 | (0x7FFFFF - mantissa));
	EXPECT_EQ(different, 0u);
}

TEST(ExactSqrt, Double)
{
	uint32_t different = 0;
	uint64_t random = 88172645463325252ull;
	for (int i = 0; i < 4000000; ++i)
	{
		random ^= random << 13;
		random ^= random >> 7;
		random ^= random << 17;
		different += !isSame(random);
		// squares and their neighbours: the results that are the hardest to round
		const double root = static_cast<double>(random >> 11 | 1);
		const uint64_t square = bitsOf<uint64_t>(root * root);
		different += !isSame(square) + !isSame(square + 1) + !isSame(square - 1);
	}
	for (uint64_t exponent = 0; exponent < 4096; ++exponent)
		for (uint64_t mantissa = 0; mantissa < 64; ++mantissa)
			different += !isSame(exponent << 52 | mantissa) + !isSame(exponent << 52 | (0xFFFFFFFFFFFFFull - mantissa));
	EXPECT_EQ(different, 0u);
}
