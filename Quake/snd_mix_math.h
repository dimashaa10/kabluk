/* Shared mixer headroom helper; kept pure so overload behavior can be tested. */
#ifndef SND_MIX_MATH_H
#define SND_MIX_MATH_H

#include <stdint.h>

#define SND_LIMIT_THRESHOLD (24576 * 256)
#define SND_LIMIT_CEILING   (32767 * 256)

/* Soft knee above -2.5 dBFS (75% full scale), asymptotically approaching
 * full scale. The int64 intermediate keeps large channel sums safe. */
static int SND_LimitSample(int sample)
{
	int64_t magnitude = sample < 0 ? -(int64_t)sample : (int64_t)sample;
	const int64_t threshold = SND_LIMIT_THRESHOLD;
	const int64_t headroom = SND_LIMIT_CEILING - SND_LIMIT_THRESHOLD;
	int64_t over, limited;

	if (magnitude <= threshold)
		return sample;
	over = magnitude - threshold;
	limited = threshold + (headroom * over) / (headroom + over);
	return sample < 0 ? -(int)limited : (int)limited;
}

#endif
