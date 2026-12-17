#include <lv2/core/lv2.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define URI "https://dave.local/lv2/master-limiter"
#define LOOKAHEAD 240u
#define QUEUE_SIZE 512u
#define CEILING 0.891250938f
#define TAPS 65u
#define PHASES 4u

typedef struct {
    const float *in_l, *in_r;
    float *out_l, *out_r, *latency;
    const float *ceiling;
    float left[LOOKAHEAD], right[LOOKAHEAD];
    float peaks[QUEUE_SIZE];
    uint64_t indices[QUEUE_SIZE], position;
    unsigned head, tail;
    float gain, release;
    float detector_l[TAPS], detector_r[TAPS], coefficients[PHASES][TAPS];
    unsigned detector_position;
} Limiter;

static LV2_Handle instantiate(const LV2_Descriptor *d, double rate,
        const char *path, const LV2_Feature *const *features) {
    (void)d; (void)path; (void)features;
    Limiter *s = calloc(1, sizeof(*s));
    if (s) {
        s->gain = 1.0f;
        s->release = expf(-1.0f / (0.1f * (float)rate));
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            double sum = 0.0;
            for (unsigned tap = 0; tap < TAPS; ++tap) {
                const double x = (double)tap - 32.0 + (double)phase / PHASES;
                const double sinc = fabs(x) < 1e-12 ? 1.0 : sin(M_PI * x) / (M_PI * x);
                const double window = 0.42 - 0.5 * cos(2.0 * M_PI * tap / (TAPS - 1)) +
                        0.08 * cos(4.0 * M_PI * tap / (TAPS - 1));
                s->coefficients[phase][tap] = (float)(sinc * window);
                sum += s->coefficients[phase][tap];
            }
            for (unsigned tap = 0; tap < TAPS; ++tap) s->coefficients[phase][tap] /= (float)sum;
        }
    }
    return s;
}
static void connect_port(LV2_Handle instance, uint32_t port, void *data) {
    Limiter *s = instance;
    switch (port) { case 0: s->in_l=data; break; case 1: s->in_r=data; break;
        case 2: s->out_l=data; break; case 3: s->out_r=data; break;
        case 4: s->ceiling=data; break; case 5: s->latency=data; break; }
}
static void activate(LV2_Handle instance) {
    Limiter *s=instance;
    memset(s->left, 0, sizeof(s->left)); memset(s->right, 0, sizeof(s->right));
    memset(s->detector_l, 0, sizeof(s->detector_l)); memset(s->detector_r, 0, sizeof(s->detector_r));
    s->detector_position=0; s->head=s->tail=0; s->position=0; s->gain=1.0f;
}
static void run(LV2_Handle instance, uint32_t count) {
    Limiter *s=instance;
    if (s->latency) *s->latency = LOOKAHEAD;
    const float ceiling = s->ceiling && isfinite(*s->ceiling) ? fminf(1.0f, fmaxf(0.1f, *s->ceiling)) : CEILING;
    for (uint32_t i=0; i<count; ++i) {
        float l=s->in_l[i], r=s->in_r[i];
        if (!isfinite(l)) l=0;
        if (!isfinite(r)) r=0;
        const unsigned slot=(unsigned)(s->position % LOOKAHEAD);
        const float old_l=s->left[slot], old_r=s->right[slot];
        s->left[slot]=l; s->right[slot]=r;
        s->detector_l[s->detector_position] = l;
        s->detector_r[s->detector_position] = r;
        float peak=fmaxf(fabsf(l),fabsf(r));
        for (unsigned phase=0; phase<PHASES; ++phase) {
            float pl=0, pr=0;
            for (unsigned tap=0; tap<TAPS; ++tap) {
                const unsigned index=(s->detector_position + TAPS - tap) % TAPS;
                pl += s->coefficients[phase][tap] * s->detector_l[index];
                pr += s->coefficients[phase][tap] * s->detector_r[index];
            }
            peak=fmaxf(peak, fmaxf(fabsf(pl),fabsf(pr)));
        }
        s->detector_position=(s->detector_position+1u) % TAPS;
        while (s->head != s->tail) {
            unsigned last=(s->tail-1u) % QUEUE_SIZE;
            if (s->peaks[last] > peak) break;
            --s->tail;
        }
        unsigned at=s->tail++ % QUEUE_SIZE;
        s->peaks[at]=peak; s->indices[at]=s->position;
        while (s->head != s->tail && s->indices[s->head % QUEUE_SIZE] + LOOKAHEAD < s->position) ++s->head;
        float max=s->peaks[s->head % QUEUE_SIZE];
        float target=max > ceiling * 0.94f ? ceiling * 0.94f/max : 1.0f;
        if (target < s->gain) s->gain=target;
        else s->gain=target+(s->gain-target)*s->release;
        s->out_l[i]=old_l*s->gain; s->out_r[i]=old_r*s->gain;
        ++s->position;
    }
}
static void cleanup(LV2_Handle instance) { free(instance); }
static const LV2_Descriptor descriptor={ URI, instantiate, connect_port, activate, run, NULL, cleanup, NULL };
LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index) { return index == 0 ? &descriptor : NULL; }
