#include <assert.h>
#include <stdio.h>
#include "kawaii_color.h"

int main(void)
{
	/* Input layout is RGBA bytes, as passed to glTexImage2D. */
	unsigned char pixels[] = {
		255,   0,   0,  77,   /* full red -> pink at same S/V */
		 64,   0,   0, 128,   /* darker shade retains its value and alpha */
		128, 128, 128, 255,   /* achromatic stays grey */
		  0,   0,   0,   0    /* transparent black stays unchanged */
	};
	KawaiiMode_ApplyHue(pixels, 4);
	assert(pixels[0] == 255 && pixels[1] == 148 && pixels[2] == 175 && pixels[3] == 77);
	assert(pixels[4] == 131 && pixels[5] == 76 && pixels[6] == 90 && pixels[7] == 128);
	assert(pixels[8] == 128 && pixels[9] == 128 && pixels[10] == 128 && pixels[11] == 255);
	assert(pixels[12] == 0 && pixels[13] == 0 && pixels[14] == 0 && pixels[15] == 0);
	puts("kawaii HSV hue replacement: PASS");
	return 0;
}
