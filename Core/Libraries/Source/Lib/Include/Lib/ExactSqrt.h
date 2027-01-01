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

// The square root of GameMath (fdlibm) works bit by bit, 25 steps for a float and 54 for a double. Its result is the exact one, rounded to nearest.
// The instruction of the processor is defined to give the same (IEEE 754), so all computers still calculate the same to the bit.
// Compared for all 4,294,967,296 floats and for billions of doubles: no difference, not-a-numbers included (ExactSqrtTest.cpp).

#pragma once

#include <gmath.h>

#if defined(_M_X64) || defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>

inline float exactSqrt(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }
inline double exactSqrt(double x) { const __m128d v = _mm_set_sd(x); return _mm_cvtsd_f64(_mm_sqrt_sd(v, v)); }
#else
inline float exactSqrt(float x) { return gm_sqrtf(x); }
inline double exactSqrt(double x) { return gm_sqrt(x); }
#endif
