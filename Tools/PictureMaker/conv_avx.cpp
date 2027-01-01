#include <string.h>
#include <immintrin.h>
#define CONV convAVX
#define V __m256
#define N 8
#define SET _mm256_set1_ps
#define LOAD _mm256_loadu_ps
#define STORE _mm256_storeu_ps
#define FMA(a, b, c) _mm256_fmadd_ps(b, c, a)
#include "conv.inl"
