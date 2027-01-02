/* Band-limited PCM resampling for cached sound effects. */
#ifndef SND_RESAMPLE_H
#define SND_RESAMPLE_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define SND_RESAMPLE_TAPS 32
#define SND_RESAMPLE_RADIUS (SND_RESAMPLE_TAPS / 2)

static int SND_ReadPCMFrame(const unsigned char *src, int frame, int width, int channels)
{
	int c, sum = 0;
	for (c = 0; c < channels; c++)
	{
		const unsigned char *p = src + ((size_t)frame * channels + c) * width;
		int sample;
		if (width == 1)
			sample = ((int)p[0] - 128) << 8;
		else
		{
			unsigned int u = (unsigned int)p[0] | ((unsigned int)p[1] << 8);
			sample = (u & 0x8000) ? (int)u - 65536 : (int)u;
		}
		sum += sample;
	}
	return sum / channels;
}

static void SND_WritePCMFrame(unsigned char *dst, int frame, int width, int value)
{
	if (value > 32767) value = 32767;
	if (value < -32768) value = -32768;
	if (width == 2)
	{
		unsigned int u = (unsigned short)(short)value;
		dst[frame * 2] = (unsigned char)(u & 255);
		dst[frame * 2 + 1] = (unsigned char)(u >> 8);
	}
	else
		dst[frame] = (unsigned char)(signed char)(value >> 8);
}

/* input is unsigned 8-bit or little-endian signed 16-bit PCM, mono/stereo.
 * Output is signed 8-bit or little-endian signed 16-bit mono PCM. */
static void SND_ResamplePCM(const unsigned char *src, int input_frames,
	int input_rate, int input_width, int input_channels,
	unsigned char *dst, int output_frames, int output_rate, int output_width)
{
	int out, phase, tap;
	float ratio, cutoff;
	float kernel[256][SND_RESAMPLE_TAPS];
	const float pi = 3.14159265358979323846f;

	if (input_frames <= 0 || output_frames <= 0 || input_rate <= 0 ||
	    output_rate <= 0 || (input_width != 1 && input_width != 2) ||
	    (output_width != 1 && output_width != 2) ||
	    (input_channels != 1 && input_channels != 2))
		return;

	if (input_rate == output_rate)
	{
		for (out = 0; out < output_frames; out++)
			SND_WritePCMFrame(dst, out, output_width,
			                  SND_ReadPCMFrame(src, out, input_width, input_channels));
		return;
	}

	ratio = (float)input_rate / (float)output_rate;
	cutoff = (ratio > 1.0f ? 1.0f / ratio : 1.0f) * 0.94f;

	/* Precompute a 256-phase polyphase bank once per asset. Quantizing the
	 * fractional phase to 1/256 keeps this practical for long sound files. */
	for (phase = 0; phase < 256; phase++)
	{
		float fraction = (float)phase / 256.0f;
		float sum = 0.0f;
		for (tap = 0; tap < SND_RESAMPLE_TAPS; tap++)
		{
			float x = (float)(tap - SND_RESAMPLE_RADIUS + 1) - fraction;
			float ax = x < 0.0f ? -x : x;
			float z = x * cutoff;
			float sinc, window;
			if (ax >= (float)SND_RESAMPLE_RADIUS)
				kernel[phase][tap] = 0.0f;
			else
			{
				if (z > -0.000001f && z < 0.000001f)
					sinc = 1.0f;
				else
					sinc = sinf(pi * z) / (pi * z);
				window = 0.42f + 0.5f * cosf(pi * x / SND_RESAMPLE_RADIUS) +
				         0.08f * cosf(2.0f * pi * x / SND_RESAMPLE_RADIUS);
				kernel[phase][tap] = cutoff * sinc * window;
			}
			sum += kernel[phase][tap];
		}
		if (sum != 0.0f)
			for (tap = 0; tap < SND_RESAMPLE_TAPS; tap++)
				kernel[phase][tap] /= sum;
	}

	for (out = 0; out < output_frames; out++)
	{
		float pos = (float)out * ratio;
		float fraction = pos - (int)pos;
		int center = (int)pos;
		int phase_index = (int)(fraction * 256.0f + 0.5f);
		float sum = 0.0f, weight_sum = 0.0f;
		int value;

		if (phase_index >= 256)
		{
			center++;
			phase_index = 0;
		}
		for (tap = 0; tap < SND_RESAMPLE_TAPS; tap++)
		{
			int frame = center + tap - SND_RESAMPLE_RADIUS + 1;
			float weight = kernel[phase_index][tap];
			if (frame < 0 || frame >= input_frames)
				continue;
			sum += (float)SND_ReadPCMFrame(src, frame, input_width, input_channels) * weight;
			weight_sum += weight;
		}
		value = weight_sum != 0.0f ? (int)(sum / weight_sum + (sum >= 0.0f ? 0.5f : -0.5f)) : 0;
		SND_WritePCMFrame(dst, out, output_width, value);
	}
}

#endif
