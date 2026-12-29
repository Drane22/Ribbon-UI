// Gain above unity must clip at full scale, never wrap round to the other sign.
#include "src/system/audio/replaygain.c"

#include <assert.h>

int main(void) {
	active = 1;
	for (int g = 32768 / 4; g <= 32768 * 4; g += 1021) {
		gain_q15 = g;
		short s[] = {32767, -32768, 1000, -1000};
		replaygain_process(s, 2, 2);
		assert(s[0] >= 1000 * g / 32768 && s[1] < 0);
		assert(g < 32768 || (s[0] >= 32766 && s[1] == -32768));
		assert(s[2] == 1000 * g / 32768 || s[2] == 32767);
	}
	puts("replaygain tests passed");
	return 0;
}
