#ifndef RESAMPLE_H
#define RESAMPLE_H

#include <stdbool.h>
#include <stdint.h>

// Between 44.1 kHz and 48 kHz, either way, as a polyphase FIR: up by L, down
// by M (160/147 one way, 147/160 the other).
//
// Why it exists: a stream going to an output that runs at the other family's
// rate -- headphones held at 48 kHz, a link forced to 44.1 kHz -- was
// converted by alsa-lib's plug, and the plug on this firmware has no
// rate_converter plugin, only its built-in linear interpolator: the top octave
// droops (6 dB at 20 kHz) and images of the music come back into the audible
// band at around -30 to -40 dB. This does the same job in the player with a
// Kaiser-windowed sinc filter (beta 9), so the plug sees matching rates and
// passes the stream through untouched.
//
// Cost: taps x output rate multiply-accumulates per channel, in 64-bit integer
// arithmetic (one `madd` each on MIPS32). Each table (20 or 28 KB of Q30
// coefficients) is built on first use, shared by every stream converting the
// same way, and freed when the last of them closes.
//
// Samples are interleaved S32 at 24-bit precision, like decimate.h: the low 8
// bits are dropped on the way in and come back as zero.

#define RESAMPLE_TAPS_MAX 48 // per phase
#define RESAMPLE_CHANNELS_MAX 2

typedef struct {
	int channels;
	int l, m;			 // up by l, down by m
	int taps;			 // per phase
	const int32_t *coef; // [phase][tap], Q30, shared; NULL when not open
	int phase;			 // position of the next output between two inputs, in 1/l of an input sample
	int need;			 // input samples to take in before the next output
	int pos;			 // write position in the delay lines
	int32_t line[RESAMPLE_CHANNELS_MAX][2 * RESAMPLE_TAPS_MAX];
} resampler_t;

// Whether there is a filter for `in_rate` to `out_rate`: 44100 to 48000 and
// back.
bool resample_supported(int in_rate, int out_rate);

// Takes a hold on the table for the conversion, building it if it is not
// there yet. Returns 0 on success, -1 when the pair is not supported, the table
// could not be allocated, or `channels` is not 1 or 2.
int resample_init(resampler_t *r, int in_rate, int out_rate, int channels);

// Clears the delay lines: after a seek, or a new track.
void resample_reset(resampler_t *r);

// The most frames resample_s32() can produce from `in_frames` input frames.
int resample_out_max(const resampler_t *r, int in_frames);

// Converts `in_frames` frames from `in` into `out` and returns how many came
// out. Every input frame is consumed; the fraction of a frame left over carries
// to the next call. `out` must hold resample_out_max() frames and must not
// overlap `in`.
int resample_s32(resampler_t *r, const int32_t *in, int in_frames, int32_t *out);

// Gives the hold on the table back; the last stream to close frees it. Safe on
// a resampler that was never opened (zeroed) or is already closed.
void resample_close(resampler_t *r);

// [bluetooth] resampler = quality | fast. "quality" (the default) uses these
// filters; "fast" leaves cross-family conversion to alsa-lib's linear plug.
bool resample_quality_wanted(void);

#endif
