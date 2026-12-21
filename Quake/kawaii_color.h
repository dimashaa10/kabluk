/* Pure RGB HSV hue replacement used by kawaii_mode and its unit test. */
#ifndef KAWAII_COLOR_H
#define KAWAII_COLOR_H

#include <stddef.h>

/* Replace Hue with 330 degrees (pink/magenta), retaining Saturation, Value,
 * and alpha. Achromatic pixels have no meaningful hue and stay unchanged. */
static void KawaiiMode_ApplyHue(unsigned char *rgba, size_t count)
{
	size_t i;
	for (i = 0; i < count; i++)
	{
		unsigned char *p = rgba + i * 4;
		float r = p[0] / 255.0f, g = p[1] / 255.0f, b = p[2] / 255.0f;
		float hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
		float lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
		float delta = hi - lo;
		float sat, chroma, x, m, rr, gg, bb;

		if (hi <= 0.0f || delta <= 0.000001f)
			continue;
		sat = delta / hi;
		chroma = hi * sat;
		/* Hue 330 degrees is sector 5: (C, 0, X), X = C/2. */
		x = chroma * 0.5f;
		m = hi - chroma;
		rr = chroma + m;
		gg = m;
		bb = x + m;
		p[0] = (unsigned char)(rr * 255.0f + 0.5f);
		p[1] = (unsigned char)(gg * 255.0f + 0.5f);
		p[2] = (unsigned char)(bb * 255.0f + 0.5f);
	}
}

#endif
