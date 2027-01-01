// One 3x3 convolution. The planes have a border of one zero pixel; S = floats per row.
// Included twice: compiled for every 64 bit CPU and for CPUs with AVX2.
void CONV(const float* in, int ci, float* out, int co, int w, int h, int S, const float* k, const float* b)
{
	const int P = S * (h + 2);
	for (int o = 0; o < co; ++o, k += ci * 9)
		for (int y = 1; y <= h; ++y)
			for (int x = 1; x <= w; x += 6 * N)
			{
				V a0 = SET(b[o]), a1 = a0, a2 = a0, a3 = a0, a4 = a0, a5 = a0;
				const float* q = k;
				for (int i = 0; i < ci; ++i)
				{
					const float* r = in + (size_t)i * P + (y - 1) * S + x - 1;
					for (int t = 0; t < 9; ++t)
					{
						const float* p = r + (t / 3) * S + t % 3;
						const V c = SET(*q++);
						a0 = FMA(a0, c, LOAD(p)); a1 = FMA(a1, c, LOAD(p + N)); a2 = FMA(a2, c, LOAD(p + 2 * N));
						a3 = FMA(a3, c, LOAD(p + 3 * N)); a4 = FMA(a4, c, LOAD(p + 4 * N)); a5 = FMA(a5, c, LOAD(p + 5 * N));
					}
				}
				float tmp[6 * N];
				STORE(tmp, a0); STORE(tmp + N, a1); STORE(tmp + 2 * N, a2); STORE(tmp + 3 * N, a3); STORE(tmp + 4 * N, a4); STORE(tmp + 5 * N, a5);
				const int n = w - x + 1 < 6 * N ? w - x + 1 : 6 * N;
				memcpy(out + (size_t)o * P + y * S + x, tmp, n * sizeof(float));
			}
}
