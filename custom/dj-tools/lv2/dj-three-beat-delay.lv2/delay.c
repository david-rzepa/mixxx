/* Delay-line processing adapted from LSP DynamicDelay, copyright 2026
 * Linux Studio Plugins Project and Vladimir Sadovnikov, LGPL-3.0-or-later.
 * Original: https://github.com/lsp-plugins/lsp-dsp-units/blob/master/src/main/util/DynamicDelay.cpp
 * Timing model: https://github.com/lsp-plugins/lsp-plugins-art-delay/blob/master/src/main/plug/art_delay.cpp
 * See COPYING and COPYING.LESSER in this bundle. */
#include <lv2/core/lv2.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#define URI "https://dave.local/lv2/three-beat-delay"

typedef struct {
    const float *in_l, *in_r, *bpm, *send, *feedback, *highpass, *mix, *output_rate, *lowpass, *saturation, *jitter_hz, *jitter_amount;
    float *out_l, *out_r, *tape_l, *tape_r;
    uint32_t capacity, position, length, generation, capture_remaining;
    uint32_t *generations;
    float rate, lp_l, lp_r, feedback_lp_l, feedback_lp_r, previous_send;
    float hp_z1_l, hp_z2_l, hp_z1_r, hp_z2_r;
    float low_z1_l, low_z2_l, low_z1_r, low_z2_r;
    float write_z1_l[2], write_z2_l[2], write_z1_r[2], write_z2_r[2];
    // Bass-weighted running energy is measured for a complete tape revolution.
    float meter_in_l, meter_in_r, meter_out_l, meter_out_r;
    double energy_in, energy_out, tape_head, tape_delay, tape_speed, jitter_phase;
    float reference_bpm, previous_write_l, previous_write_r;
    float capture_envelope, output_dry_gain, output_wet_gain;
    float playback_gain;
    uint32_t lap_position;
} TapeDelay;

// Band-limited fractional tape read. Tables are built outside the audio callback.
#define TAPE_TAPS 16
#define TAPE_PHASES 64
#define TAPE_SPEED_BINS 32
static float tape_kernel[TAPE_SPEED_BINS + 1][TAPE_PHASES + 1][TAPE_TAPS];
static pthread_once_t tape_kernel_once = PTHREAD_ONCE_INIT;
static void build_tape_kernel(void) {
    const double pi = 3.14159265358979323846;
    for (int bin = 0; bin <= TAPE_SPEED_BINS; ++bin) {
        double speed = 1.0 + 3.0 * bin / TAPE_SPEED_BINS;
        double cutoff = 0.96 / speed;
        for (int phase = 0; phase <= TAPE_PHASES; ++phase) {
            double frac = (double)phase / TAPE_PHASES, sum = 0;
            for (int k = 0; k < TAPE_TAPS; ++k) {
                double x = (k - 7) - frac;
                double sinc = fabs(x) < 1e-12 ? cutoff : sin(pi * cutoff * x) / (pi * x);
                double window = fabs(x) < 8 ? 0.42 + 0.5 * cos(pi * x / 8) + 0.08 * cos(2 * pi * x / 8) : 0;
                tape_kernel[bin][phase][k] = (float)(sinc * window);
                sum += sinc * window;
            }
            if (fabs(sum) > 1e-12)
                for (int k = 0; k < TAPE_TAPS; ++k) tape_kernel[bin][phase][k] /= (float)sum;
        }
    }
}
static float clamp(float value, float min, float max) {
    return fminf(max, fmaxf(min, value));
}
typedef struct { float b0, b1, b2, a1, a2; } Biquad;
static Biquad make_filter_q(float hz, float sample_rate, int highpass, float q) {
    float angle = 6.28318530718f * hz / sample_rate;
    float c = cosf(angle), alpha = sinf(angle) / (2.0f * q);
    float inv = 1.0f / (1.0f + alpha);
    float b0 = (highpass ? 1.0f + c : 1.0f - c) * 0.5f;
    Biquad result = {b0 * inv, (highpass ? -2.0f : 2.0f) * b0 * inv,
        b0 * inv, -2.0f * c * inv, (1.0f - alpha) * inv};
    return result;
}
static Biquad make_filter(float hz, float sample_rate, int highpass) {
    return make_filter_q(hz, sample_rate, highpass, 1.0f);
}
static float run_filter(float input, float *z1, float *z2, Biquad c) {
    float output = c.b0 * input + *z1;
    *z1 = c.b1 * input - c.a1 * output + *z2;
    *z2 = c.b2 * input - c.a2 * output;
    return output;
}
static void reset_filter_states(TapeDelay *d) {
    d->lp_l = d->lp_r = d->feedback_lp_l = d->feedback_lp_r = 0;
    d->hp_z1_l = d->hp_z2_l = d->hp_z1_r = d->hp_z2_r = 0;
    d->low_z1_l = d->low_z2_l = d->low_z1_r = d->low_z2_r = 0;
    memset(d->write_z1_l, 0, sizeof(d->write_z1_l));
    memset(d->write_z2_l, 0, sizeof(d->write_z2_l));
    memset(d->write_z1_r, 0, sizeof(d->write_z1_r));
    memset(d->write_z2_r, 0, sizeof(d->write_z2_r));
}
static LV2_Handle create(const LV2_Descriptor *descriptor, double rate,
        const char *bundle, const LV2_Feature *const *features) {
    (void)descriptor; (void)bundle; (void)features;
    TapeDelay *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    pthread_once(&tape_kernel_once, build_tape_kernel);
    d->rate = (float)rate;
    d->capacity = (uint32_t)(rate * 12.1) + 2;
    d->tape_l = calloc(d->capacity, sizeof(float));
    d->tape_r = calloc(d->capacity, sizeof(float));
    d->generations = calloc(d->capacity, sizeof(uint32_t));
    if (!d->tape_l || !d->tape_r || !d->generations) {
        free(d->tape_l); free(d->tape_r); free(d->generations);
        free(d); return NULL;
    }
    return d;
}
static void connect_port(LV2_Handle instance, uint32_t port, void *data) {
    TapeDelay *d = instance;
    switch (port) {
        case 0: d->in_l = data; break; case 1: d->in_r = data; break;
        case 2: d->out_l = data; break; case 3: d->out_r = data; break;
        case 4: d->send = data; break; case 5: d->feedback = data; break;
        case 6: d->highpass = data; break; case 7: d->mix = data; break;
        case 8: d->lowpass = data; break; case 9: d->saturation = data; break;
        case 10: d->jitter_hz = data; break; case 11: d->jitter_amount = data; break;
        case 12: d->bpm = data; break; case 13: d->output_rate = data; break;
    }
}
static void activate(LV2_Handle instance) {
    TapeDelay *d = instance;
    memset(d->tape_l, 0, d->capacity * sizeof(float));
    memset(d->tape_r, 0, d->capacity * sizeof(float));
    memset(d->generations, 0, d->capacity * sizeof(uint32_t));
    d->position = d->length = d->capture_remaining = 0; d->generation = 1;
    reset_filter_states(d); d->previous_send = 0;
    d->meter_in_l = d->meter_in_r = d->meter_out_l = d->meter_out_r = 0;
    d->energy_in = d->energy_out = 0;
    d->tape_head = d->tape_delay = d->jitter_phase = 0; d->tape_speed = 1; d->reference_bpm = 0;
    d->previous_write_l = d->previous_write_r = 0;
    d->capture_envelope = d->output_wet_gain = 0; d->output_dry_gain = 1;
    d->playback_gain = 1; d->lap_position = 0;
}
static void run(LV2_Handle instance, uint32_t frames) {
    TapeDelay *d = instance;
    float bpm = clamp(*d->bpm, 20, 300);
    float send = clamp(*d->send, 0, 1);
    // Feedback expresses relative power, so convert to amplitude gain.
    float feedback = sqrtf(clamp(*d->feedback, 0, 1));
    float mix = d->mix ? clamp(*d->mix, 0, 1) : 0;
    float cutoff = clamp(*d->highpass, 20, 2000);
    float saturation = d->saturation ? clamp(*d->saturation, 0, 1) : 0;
    float jitter_hz = d->jitter_hz ? clamp(*d->jitter_hz, 0.1f, 15) : 3;
    float jitter_amount = d->jitter_amount ? clamp(*d->jitter_amount, 0, 2) * 0.01f : 0;
    float drive = 1.0f + 8.0f * saturation;
    float saturation_normalizer = saturation > 0 ? 1.0f / tanhf(drive) : 1.0f;
    // Mixxx 2.5 instantiates LV2 at 96 kHz even when the engine uses a
    // different rate. The mapping supplies the actual output sample rate.
    float processing_rate = d->output_rate ? clamp(*d->output_rate, 8000, 192000) : d->rate;
    double target_delay = processing_rate * 45.0 / bpm;
    if (target_delay >= d->capacity - 1) target_delay = d->capacity - 2;
    if (target_delay < 2) target_delay = 2;
    uint32_t length = (uint32_t)lround(target_delay);
    d->length = length;
    if (send > 0 && d->previous_send <= 0) {
        // Retire previous tape data without clearing a large buffer in the audio callback.
        if (++d->generation == 0) {
            memset(d->generations, 0, d->capacity * sizeof(uint32_t));
            d->generation = 1;
        }
        reset_filter_states(d);
        d->meter_in_l = d->meter_in_r = d->meter_out_l = d->meter_out_r = 0;
        d->energy_in = d->energy_out = 0; d->playback_gain = 1; d->lap_position = 0;
        d->reference_bpm = bpm;
        d->tape_delay = target_delay;
        d->tape_speed = 1;
        d->jitter_phase = 0;
        d->tape_head = d->position;
        d->previous_write_l = d->previous_write_r = 0;
        d->capture_envelope = 0;
        d->capture_remaining = length;
    }
    d->previous_send = send;
    float coefficient = 1.0f - expf(-6.28318530718f * cutoff / processing_rate);
    float lowpass = d->lowpass ? clamp(*d->lowpass, 100, 20000) : 8000;
    lowpass = fminf(lowpass, processing_rate * 0.45f);
    float low_coefficient = 1.0f - expf(-6.28318530718f * lowpass / processing_rate);
    Biquad hp_pair = make_filter(cutoff, processing_rate, 1);
    Biquad lp_pair = make_filter(lowpass, processing_rate, 0);
    // A slower write head downsamples audio into tape coordinates. Limit its
    // bandwidth before that conversion; otherwise it creates high harmonics.
    float write_cutoff = processing_rate * 0.45f * clamp((float)d->tape_speed * (1 - jitter_amount), 0.25f, 1.0f);
    Biquad write_filter1 = make_filter_q(write_cutoff, processing_rate, 0, 0.5411961f);
    Biquad write_filter2 = make_filter_q(write_cutoff, processing_rate, 0, 1.306563f);
    // A simple 150 Hz high-pass weights the loudness estimate towards the
    // range where hearing is more sensitive. It is not an LUFS measurement.
    float meter_coefficient = 1.0f - expf(-6.28318530718f * 150.0f / processing_rate);
    double glide = 1.0 - exp(-1.0 / (0.2 * processing_rate));
    if (d->reference_bpm <= 0) {
        d->reference_bpm = bpm;
        d->tape_delay = target_delay;
        d->tape_speed = 1;
        d->tape_head = d->position;
    }
    double target_speed = clamp(bpm / d->reference_bpm, 0.25f, 4.0f);
    // A five-millisecond attack and release avoids discontinuities in the slice.
    uint32_t fade_frames = (uint32_t)fmaxf(1, roundf(processing_rate * 0.005f));
    float fade_step = 1.0f / fade_frames;
    for (uint32_t i = 0; i < frames; ++i) {
        // The recorded tape has a fixed physical length. Its transport speed
        // follows BPM, so old material keeps the pitch change like vinyl.
        d->tape_speed += (target_speed - d->tape_speed) * glide;
        // A zero-mean sine modulates speed, so it adds wow/flutter without drift.
        double transport_speed = jitter_amount > 0
            ? d->tape_speed * (1.0 + jitter_amount * sin(d->jitter_phase))
            : d->tape_speed;
        d->jitter_phase += 6.283185307179586 * jitter_hz / processing_rate;
        if (d->jitter_phase >= 6.283185307179586) d->jitter_phase -= 6.283185307179586;
        double read_pos = d->tape_head - d->tape_delay;
        if (read_pos < 0) read_pos += d->capacity;
        uint32_t base = (uint32_t)read_pos;
        float phase_pos = (float)(read_pos - base) * TAPE_PHASES;
        unsigned phase = (unsigned)phase_pos;
        float phase_mix = phase_pos - phase;
        float bin_pos = (clamp((float)transport_speed, 1, 4) - 1) * (TAPE_SPEED_BINS / 3.0f);
        unsigned bin = (unsigned)bin_pos;
        if (bin >= TAPE_SPEED_BINS) bin = TAPE_SPEED_BINS - 1, bin_pos = TAPE_SPEED_BINS;
        float bin_mix = bin_pos - bin;
        float delayed_l = 0, delayed_r = 0;
        uint32_t index = base >= 7 ? base - 7 : base + d->capacity - 7;
        for (int k = 0; k < TAPE_TAPS; ++k) {
            uint32_t tap_index = index;
            if (++index == d->capacity) index = 0;
            if (d->generations[tap_index] != d->generation) continue;
            float c0 = tape_kernel[bin][phase][k] + phase_mix *
                (tape_kernel[bin][phase + 1][k] - tape_kernel[bin][phase][k]);
            float c1 = tape_kernel[bin + 1][phase][k] + phase_mix *
                (tape_kernel[bin + 1][phase + 1][k] - tape_kernel[bin + 1][phase][k]);
            float coefficient_read = c0 + bin_mix * (c1 - c0);
            delayed_l += d->tape_l[tap_index] * coefficient_read;
            delayed_r += d->tape_r[tap_index] * coefficient_read;
        }
        delayed_l *= d->playback_gain;
        delayed_r *= d->playback_gain;
        d->lp_l += coefficient * (delayed_l - d->lp_l);
        d->lp_r += coefficient * (delayed_r - d->lp_r);
        float high_l = run_filter(delayed_l - d->lp_l, &d->hp_z1_l, &d->hp_z2_l, hp_pair);
        float high_r = run_filter(delayed_r - d->lp_r, &d->hp_z1_r, &d->hp_z2_r, hp_pair);
        d->feedback_lp_l += low_coefficient * (high_l - d->feedback_lp_l);
        d->feedback_lp_r += low_coefficient * (high_r - d->feedback_lp_r);
        // A one-pole stage plus a Q=1 biquad makes an 18 dB/oct Butterworth filter.
        float feedback_l = run_filter(d->feedback_lp_l, &d->low_z1_l, &d->low_z2_l, lp_pair);
        float feedback_r = run_filter(d->feedback_lp_r, &d->low_z1_r, &d->low_z2_r, lp_pair);
        // Saturate only the feedback; each trip adds another soft-clipping pass.
        if (saturation > 0) {
            feedback_l = tanhf(feedback_l * drive) * saturation_normalizer;
            feedback_r = tanhf(feedback_r * drive) * saturation_normalizer;
        }
        d->meter_in_l += meter_coefficient * (delayed_l - d->meter_in_l);
        d->meter_in_r += meter_coefficient * (delayed_r - d->meter_in_r);
        d->meter_out_l += meter_coefficient * (feedback_l - d->meter_out_l);
        d->meter_out_r += meter_coefficient * (feedback_r - d->meter_out_r);
        float weighted_in_l = delayed_l - d->meter_in_l, weighted_in_r = delayed_r - d->meter_in_r;
        float weighted_out_l = feedback_l - d->meter_out_l, weighted_out_r = feedback_r - d->meter_out_r;
        d->energy_in += (double)weighted_in_l * weighted_in_l + (double)weighted_in_r * weighted_in_r;
        d->energy_out += (double)weighted_out_l * weighted_out_l + (double)weighted_out_r * weighted_out_r;
        int recording = send > 0 && d->capture_remaining > 0;
        float desired_envelope = recording ? send : 0;
        if (recording && d->capture_remaining < fade_frames)
            desired_envelope *= (float)d->capture_remaining / fade_frames;
        d->capture_envelope += clamp(desired_envelope - d->capture_envelope, -fade_step, fade_step);
        float capture = d->capture_envelope;
        if (d->capture_remaining > 0) --d->capture_remaining;
        // Resample the write head too. Fill every crossed tape frame so a
        // faster transport cannot leave holes or overwrite the playing lap.
        float write_l = clamp(d->in_l[i] * capture + feedback_l * feedback, -4, 4);
        float write_r = clamp(d->in_r[i] * capture + feedback_r * feedback, -4, 4);
        float filtered_l = run_filter(write_l, &d->write_z1_l[0], &d->write_z2_l[0], write_filter1);
        filtered_l = run_filter(filtered_l, &d->write_z1_l[1], &d->write_z2_l[1], write_filter2);
        float filtered_r = run_filter(write_r, &d->write_z1_r[0], &d->write_z2_r[0], write_filter1);
        filtered_r = run_filter(filtered_r, &d->write_z1_r[1], &d->write_z2_r[1], write_filter2);
        float antialias_mix = clamp((1.0f - (float)transport_speed) * 100.0f, 0, 1);
        write_l += antialias_mix * (filtered_l - write_l);
        write_r += antialias_mix * (filtered_r - write_r);
        double advanced = d->tape_head + transport_speed;
        uint32_t crossed = (uint32_t)floor(advanced) - (uint32_t)floor(d->tape_head);
        for (uint32_t k = 0; k < crossed; ++k) {
            uint32_t write_index = (uint32_t)d->tape_head + k;
            if (write_index >= d->capacity) write_index -= d->capacity;
            // Interpolate at the actual crossing, including the fractional
            // head position; ignoring it introduces periodic timing jitter.
            float fraction_write = (float)((k + 1 - (d->tape_head - floor(d->tape_head))) / transport_speed);
            if (fraction_write > 1) fraction_write = 1;
            d->tape_l[write_index] = d->previous_write_l + (write_l - d->previous_write_l) * fraction_write;
            d->tape_r[write_index] = d->previous_write_r + (write_r - d->previous_write_r) * fraction_write;
            d->generations[write_index] = d->generation;
        }
        d->previous_write_l = write_l;
        d->previous_write_r = write_r;
        d->tape_head = advanced >= d->capacity ? advanced - d->capacity : advanced;
        d->position = (uint32_t)d->tape_head;
        // Let the captured slice sound immediately, even at 100% wet.
        float dry_target = 1 - mix + mix * (recording ? 1.0f : 0.0f);
        d->output_dry_gain += clamp(dry_target - d->output_dry_gain, -fade_step, fade_step);
        d->output_wet_gain += clamp(mix - d->output_wet_gain, -fade_step, fade_step);
        d->out_l[i] = d->in_l[i] * d->output_dry_gain + delayed_l * d->output_wet_gain;
        d->out_r[i] = d->in_r[i] * d->output_dry_gain + delayed_r * d->output_wet_gain;
        if (++d->lap_position >= length) {
            // Power ratio -> amplitude gain uses sqrt. Do not normalize
            // silence or near-silence.
            if (d->energy_in > (double)length * 2e-10 && d->energy_out > (double)length * 2e-12)
                d->playback_gain = (float)sqrt(d->energy_in / d->energy_out);
            else
                d->playback_gain = 1;
            d->energy_in = d->energy_out = 0;
            d->lap_position = 0;
        }
    }
}
static void cleanup(LV2_Handle instance) {
    TapeDelay *d = instance; free(d->tape_l); free(d->tape_r); free(d->generations);
    free(d);
}
static const LV2_Descriptor descriptor = {URI, create, connect_port, activate, run, NULL, cleanup, NULL};
LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index) { return index ? NULL : &descriptor; }
