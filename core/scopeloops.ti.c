/* scopeloops.h: the scope tap's decimation. */
#include "scopeloops.h"

/* The scaling and clamps are written into the loop, and the pointers are restrict: with a static
 * helper, cl6x at Enaga's flags left two calls a frame in the loop ("Disqualified: Loop contains
 * a call"), and without restrict the stores to left and right could alias the next loads. */
void strata_scope_decimate(const float *restrict in, int n, int16_t *restrict left,
                           int16_t *restrict right) {
    int i;
    for (i = 0; i < n; i++) {
        float l = in[4 * i] * 32767.0f;
        float r = in[4 * i + 1] * 32767.0f;
        l = l > 32767.0f ? 32767.0f : l;
        r = r > 32767.0f ? 32767.0f : r;
        l = l < -32768.0f ? -32768.0f : l;
        r = r < -32768.0f ? -32768.0f : r;
        left[i] = (int16_t)l;
        right[i] = (int16_t)r;
    }
}
