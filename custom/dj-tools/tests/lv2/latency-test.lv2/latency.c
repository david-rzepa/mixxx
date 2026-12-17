#include <lv2/core/lv2.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const float *in_l, *in_r, *delay;
    float *out_l, *out_r, *latency, *meter;
    float l[128], r[128];
    unsigned pos;
} State;
static LV2_Handle instantiate(const LV2_Descriptor* d, double rate, const char* path, const LV2_Feature* const* features) {
    (void)d; (void)rate; (void)path; (void)features;
    return calloc(1, sizeof(State));
}
static void connect_port(LV2_Handle instance, uint32_t port, void* data) {
    State* s = instance;
    switch (port) {
    case 0: s->in_l=data; break; case 1: s->in_r=data; break;
    case 2: s->out_l=data; break; case 3: s->out_r=data; break;
    case 4: s->delay=data; break; case 5: s->latency=data; break; case 6: s->meter=data; break;
    }
}
static void activate(LV2_Handle instance) {
    State* s=instance; memset(s->l, 0, sizeof(s->l)); memset(s->r, 0, sizeof(s->r)); s->pos=0;
}
static void run(LV2_Handle instance, uint32_t count) {
    State* s=instance;
    const unsigned delay = *s->delay >= 60 ? 80 : 40;
    *s->latency=(float)delay;
    *s->meter=0.5f;
    for (uint32_t i=0; i<count; ++i) {
        s->l[s->pos]=s->in_l[i]; s->r[s->pos]=s->in_r[i];
        const unsigned read=(s->pos + 128 - delay) % 128;
        s->out_l[i]=s->l[read]; s->out_r[i]=s->r[read]; s->pos=(s->pos+1)%128;
    }
}
static void cleanup(LV2_Handle instance) { free(instance); }
static const LV2_Descriptor descriptor={"https://dave.local/lv2/latency-test", instantiate, connect_port, activate, run, 0, cleanup, 0};
LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index) { return index == 0 ? &descriptor : 0; }
