// Writes start-up frames of the boot mark (src/gui/shell/bootmark.c) as PPM.
//
//   bootlogo_frames <width> <height> <dark 0|1> <accent 0-5> <progress 0-1> <out.ppm> [565]
//
// At progress 0 with no "565" this is the boot logo itself, at full precision:
// tools/make_boot_logos.py runs it for every model, theme and accent and
// saves the JPEGs the firmware shows before the player starts. With "565" the
// frame is the one the device actually draws (RGB565), for previews.
//
// Built on the host by `make boot-logos`; it is not part of the player.

#include <stdio.h>
#include <stdlib.h>

#include "src/gui/shell/bootmark.h"

int main(int argc, char **argv) {
	if (argc < 7) {
		fprintf(stderr, "usage: %s width height dark accent progress out.ppm [565]\n", argv[0]);
		return 2;
	}
	int w = atoi(argv[1]), h = atoi(argv[2]);
	bootmark_t *m = bootmark_create(w, h, atoi(argv[3]) != 0, atoi(argv[4]));
	if (!m) return 1;
	float t = (float)atof(argv[5]);
	int as565 = argc > 7;

	uint32_t bg = bootmark_background_rgb(m);
	if (as565) {
		// What the device fills the rest of the screen with.
		uint16_t c = bootmark_background565(m);
		bg = ((uint32_t)(((c >> 11) & 31) * 255 / 31) << 16) | ((uint32_t)(((c >> 5) & 63) * 255 / 63) << 8) |
			 (uint32_t)((c & 31) * 255 / 31);
	}
	unsigned char *img = malloc((size_t)w * h * 3);
	if (!img) return 1;
	for (int i = 0; i < w * h; i++) {
		img[i * 3] = (bg >> 16) & 0xFF;
		img[i * 3 + 1] = (bg >> 8) & 0xFF;
		img[i * 3 + 2] = bg & 0xFF;
	}
	int rx, ry, rw, rh;
	bootmark_rect(m, &rx, &ry, &rw, &rh);
	if (as565) {
		uint16_t *px = malloc(sizeof(uint16_t) * (size_t)rw * rh);
		if (!px) return 1;
		bootmark_render(m, t, px, rw);
		for (int y = 0; y < rh; y++) {
			for (int x = 0; x < rw; x++) {
				uint16_t c = px[y * rw + x];
				unsigned char *o = img + ((size_t)(ry + y) * w + rx + x) * 3;
				o[0] = (unsigned char)(((c >> 11) & 31) * 255 / 31);
				o[1] = (unsigned char)(((c >> 5) & 63) * 255 / 63);
				o[2] = (unsigned char)((c & 31) * 255 / 31);
			}
		}
		free(px);
	} else {
		const uint8_t *still = bootmark_still_rgb(m);
		for (int y = 0; y < rh; y++) {
			for (int x = 0; x < rw * 3; x++) img[((size_t)(ry + y) * w + rx) * 3 + x] = still[(size_t)y * rw * 3 + x];
		}
	}
	FILE *f = fopen(argv[6], "wb");
	if (!f) return 1;
	fprintf(f, "P6 %d %d 255\n", w, h);
	fwrite(img, 1, (size_t)w * h * 3, f);
	fclose(f);
	free(img);
	bootmark_destroy(m);
	return 0;
}
