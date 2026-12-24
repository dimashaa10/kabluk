#include <assert.h>
#include <stdio.h>
#include "snd_mix_math.h"

int main(void)
{
	int threshold = SND_LIMIT_THRESHOLD;
	int ceiling = SND_LIMIT_CEILING;
	int mixed_peak = 8 * 12000 * 256;
	int limited = SND_LimitSample(mixed_peak);
	int previous = threshold;
	int x;

	assert(SND_LimitSample(0) == 0);
	assert(SND_LimitSample(threshold) == threshold);
	assert(SND_LimitSample(-threshold) == -threshold);
	assert(SND_LimitSample(12000 * 256) == 12000 * 256);
	assert(limited > threshold && limited < ceiling);
	assert(SND_LimitSample(-mixed_peak) == -limited);
	assert(SND_LimitSample(2147483647) <= ceiling);
	assert(SND_LimitSample(-2147483647) >= -ceiling);

	/* The soft knee stays monotonic instead of flattening peaks abruptly. */
	for (x = threshold; x < 1000000000; x += 1000000)
	{
		int now = SND_LimitSample(x);
		assert(now >= previous);
		assert(now <= ceiling);
		previous = now;
	}

	puts("sound overload limiter: PASS");
	return 0;
}
