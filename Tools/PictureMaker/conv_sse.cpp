#include <string.h>
#include <emmintrin.h>
#define CONV convSSE
#define V __m128
#define N 4
#define SET _mm_set1_ps
#define LOAD _mm_loadu_ps
#define STORE _mm_storeu_ps
#define FMA(a, b, c) _mm_add_ps(a, _mm_mul_ps(b, c))
#include "conv.inl"
