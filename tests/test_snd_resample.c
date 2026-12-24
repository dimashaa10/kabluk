#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "snd_resample.h"

#define PI 3.14159265358979323846

static void encode16(unsigned char *p, int value)
{
	p[0] = (unsigned char)(value & 255);
	p[1] = (unsigned char)((unsigned int)value >> 8);
}

static int decode16(const unsigned char *p)
{
	unsigned int u = (unsigned int)p[0] | ((unsigned int)p[1] << 8);
	return (u & 0x8000) ? (int)u - 65536 : (int)u;
}

int main(void)
{
	unsigned char same_in[8], same_out[8];
	unsigned char tone[4800 * 2], outband[1600 * 2];
	unsigned char tone1k[4800 * 2], out1k[1600 * 2];
	int i;
	double input_rms = 0.0, alias_rms = 0.0, pass_rms = 0.0;

	/* Same-rate conversion is an exact copy (no unnecessary filtering). */
	encode16(same_in + 0, -32768);
	encode16(same_in + 2, -1);
	encode16(same_in + 4, 0);
	encode16(same_in + 6, 32767);
	SND_ResamplePCM(same_in, 4, 48000, 2, 1, same_out, 4, 48000, 2);
	for (i = 0; i < 8; i++) assert(same_in[i] == same_out[i]);

	/* A 12 kHz tone must be rejected when downsampling 48 kHz to 16 kHz. */
	for (i = 0; i < 4800; i++)
	{
		int v = (int)(12000.0 * sin(2.0 * PI * 12000.0 * i / 48000.0));
		encode16(tone + i * 2, v);
		input_rms += (double)v * v;
	}
	SND_ResamplePCM(tone, 4800, 48000, 2, 1, outband, 1600, 16000, 2);
	for (i = 40; i < 1560; i++)
	{
		int v = decode16(outband + i * 2);
		alias_rms += (double)v * v;
	}
	input_rms = sqrt(input_rms / 4800.0);
	alias_rms = sqrt(alias_rms / 1520.0);
	assert(alias_rms < input_rms * 0.03);

	/* A 1 kHz tone inside the passband should retain its level. */
	for (i = 0; i < 4800; i++)
	{
		int v = (int)(12000.0 * sin(2.0 * PI * 1000.0 * i / 48000.0));
		encode16(tone1k + i * 2, v);
	}
	SND_ResamplePCM(tone1k, 4800, 48000, 2, 1, out1k, 1600, 16000, 2);
	for (i = 40; i < 1560; i++)
	{
		int v = decode16(out1k + i * 2);
		pass_rms += (double)v * v;
	}
	pass_rms = sqrt(pass_rms / 1520.0);
	assert(pass_rms > 8000.0 && pass_rms < 9000.0);

	puts("sound resampler: PASS");
	return 0;
}
