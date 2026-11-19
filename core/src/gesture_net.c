#include "gesture_net.h"

#include <stddef.h>

#include "gesture_net_data.h"

/*
 * Arytmetyka całkowita jak w referencyjnych jądrach TensorFlow Lite:
 * akumulator int32 jest skalowany mnożnikiem stałoprzecinkowym (mult, shift).
 */
static int32_t saturating_rounding_doubling_high_mul(int32_t a, int32_t b)
{
    if (a == INT32_MIN && b == INT32_MIN) {
        return INT32_MAX;
    }
    int64_t ab = (int64_t)a * (int64_t)b;
    int64_t nudge = ab >= 0 ? (1LL << 30) : (1 - (1LL << 30));
    return (int32_t)((ab + nudge) / (1LL << 31));
}

static int32_t rounding_divide_by_pot(int32_t x, int exponent)
{
    int32_t mask = (int32_t)((1LL << exponent) - 1);
    int32_t remainder = x & mask;
    int32_t threshold = (mask >> 1) + (x < 0 ? 1 : 0);
    return (x >> exponent) + (remainder > threshold ? 1 : 0);
}

static int32_t requantize(int32_t acc, int32_t multiplier, int shift)
{
    int left = shift > 0 ? shift : 0;
    int right = shift > 0 ? 0 : -shift;
    return rounding_divide_by_pot(saturating_rounding_doubling_high_mul(acc * (1 << left), multiplier), right);
}

static int8_t clamp_output(int32_t value, int32_t lo, int32_t hi)
{
    if (value < lo) {
        value = lo;
    }
    if (value > hi) {
        value = hi;
    }
    return (int8_t)value;
}

/* Bufory na wyniki pośrednie, na zmianę wejście i wyjście kolejnych warstw. */
static int8_t input_buffer[GN_INPUT_SIZE * GN_INPUT_SIZE];
static int8_t buffer_a[GN_MAX_ACTIVATION];
static int8_t buffer_b[GN_MAX_ACTIVATION];

#if defined(__ARM_FEATURE_MVE) && (__ARM_FEATURE_MVE & 1)
#include <arm_mve.h>
#define GN_HAVE_HELIUM 1
#else
#define GN_HAVE_HELIUM 0
#endif

/*
 * Szybka ścieżka dla konwolucji 1x1, czyli większości obliczeń.
 * Ponieważ (x - zp) * w = x * w - zp * w, część z punktem zerowym liczymy raz
 * jako sumę wag kanału, a w pętli zostaje czysty iloczyn skalarny int8.
 * Na Cortex-M55 liczy go Helium po 16 elementów naraz.
 */
static int32_t weight_sums[GN_LAYER_COUNT][GN_MAX_CHANNELS];
static int weight_sums_ready;

static void prepare_weight_sums(void)
{
    for (int i = 0; i < GN_LAYER_COUNT; i++) {
        const gn_layer_t *l = &GN_LAYERS[i];
        if (l->kind != GN_KIND_CONV || l->kernel != 1) {
            continue;
        }
        for (int oc = 0; oc < l->out_c; oc++) {
            int32_t sum = 0;
            for (int ic = 0; ic < l->in_c; ic++) {
                sum += l->weights[(size_t)oc * l->in_c + ic];
            }
            weight_sums[i][oc] = sum;
        }
    }
    weight_sums_ready = 1;
}

static int32_t dot_int8(const int8_t *a, const int8_t *b, int n)
{
    int32_t acc = 0;
    int i = 0;
#if GN_HAVE_HELIUM
    for (; i + 16 <= n; i += 16) {
        acc = vmladavaq_s8(acc, vld1q_s8(&a[i]), vld1q_s8(&b[i]));
    }
#endif
    for (; i < n; i++) {
        acc += a[i] * b[i];
    }
    return acc;
}

static void run_pointwise(const gn_layer_t *l, const int32_t *sums, const int8_t *in, int8_t *out)
{
    int pixels = l->out_h * l->out_w;
    for (int p = 0; p < pixels; p++) {
        const int8_t *src = &in[(size_t)p * l->in_c];
        int8_t *dst = &out[(size_t)p * l->out_c];
        for (int oc = 0; oc < l->out_c; oc++) {
            const int8_t *w = &l->weights[(size_t)oc * l->in_c];
            int32_t acc = l->bias[oc] + dot_int8(src, w, l->in_c) - l->in_zp * sums[oc];
            dst[oc] = clamp_output(requantize(acc, l->mult[oc], l->shift[oc]) + l->out_zp, l->act_min, l->act_max);
        }
    }
}

static void run_conv(const gn_layer_t *l, const int8_t *in, int8_t *out)
{
    for (int oy = 0; oy < l->out_h; oy++) {
        for (int ox = 0; ox < l->out_w; ox++) {
            int8_t *dst = &out[((size_t)oy * l->out_w + ox) * l->out_c];
            for (int oc = 0; oc < l->out_c; oc++) {
                int32_t acc = l->bias[oc];
                const int8_t *filter = &l->weights[(size_t)oc * l->kernel * l->kernel * l->in_c];
                for (int ky = 0; ky < l->kernel; ky++) {
                    int iy = oy * l->stride + ky - l->pad_top;
                    if (iy < 0 || iy >= l->in_h) {
                        continue;
                    }
                    for (int kx = 0; kx < l->kernel; kx++) {
                        int ix = ox * l->stride + kx - l->pad_left;
                        if (ix < 0 || ix >= l->in_w) {
                            continue;
                        }
                        const int8_t *src = &in[((size_t)iy * l->in_w + ix) * l->in_c];
                        const int8_t *w = &filter[(ky * l->kernel + kx) * l->in_c];
                        for (int ic = 0; ic < l->in_c; ic++) {
                            acc += (src[ic] - l->in_zp) * w[ic];
                        }
                    }
                }
                dst[oc] = clamp_output(requantize(acc, l->mult[oc], l->shift[oc]) + l->out_zp, l->act_min, l->act_max);
            }
        }
    }
}

static void run_depthwise(const gn_layer_t *l, const int8_t *in, int8_t *out)
{
    for (int oy = 0; oy < l->out_h; oy++) {
        for (int ox = 0; ox < l->out_w; ox++) {
            int8_t *dst = &out[((size_t)oy * l->out_w + ox) * l->out_c];
            for (int c = 0; c < l->out_c; c++) {
                int32_t acc = l->bias[c];
                for (int ky = 0; ky < l->kernel; ky++) {
                    int iy = oy * l->stride + ky - l->pad_top;
                    if (iy < 0 || iy >= l->in_h) {
                        continue;
                    }
                    for (int kx = 0; kx < l->kernel; kx++) {
                        int ix = ox * l->stride + kx - l->pad_left;
                        if (ix < 0 || ix >= l->in_w) {
                            continue;
                        }
                        int32_t value = in[((size_t)iy * l->in_w + ix) * l->in_c + c] - l->in_zp;
                        acc += value * l->weights[(ky * l->kernel + kx) * l->out_c + c];
                    }
                }
                dst[c] = clamp_output(requantize(acc, l->mult[c], l->shift[c]) + l->out_zp, l->act_min, l->act_max);
            }
        }
    }
}

/* Stan obliczeń krokowych: która warstwa jest następna i gdzie leży jej wejście. */
static int next_layer = GN_LAYER_COUNT;
static const int8_t *step_in;
static int8_t *step_out;

void gesture_net_start(const uint8_t *pixels)
{
    if (!weight_sums_ready) {
        prepare_weight_sums();
    }
    for (int i = 0; i < GN_INPUT_SIZE * GN_INPUT_SIZE; i++) {
        input_buffer[i] = (int8_t)(pixels[i] - 128);
    }
    step_in = input_buffer;
    step_out = buffer_a;
    next_layer = 0;
}

int gesture_net_step(void)
{
    if (next_layer >= GN_LAYER_COUNT) {
        return 1;
    }
    const gn_layer_t *l = &GN_LAYERS[next_layer];
    if (l->kind == GN_KIND_DEPTHWISE) {
        run_depthwise(l, step_in, step_out);
    } else if (l->kernel == 1 && l->stride == 1) {
        run_pointwise(l, weight_sums[next_layer], step_in, step_out);
    } else {
        run_conv(l, step_in, step_out);
    }
    step_in = step_out;
    step_out = (step_out == buffer_a) ? buffer_b : buffer_a;
    next_layer++;
    return next_layer >= GN_LAYER_COUNT;
}

int gesture_net_busy(void)
{
    return next_layer < GN_LAYER_COUNT;
}

gn_output_t gesture_net_output(void)
{
    gn_output_t result = {step_in, GN_OUT_H, GN_OUT_W, GN_OUT_C, GN_OUT_ZP, GN_OUT_SCALE};
    return result;
}

gn_output_t gesture_net_run(const uint8_t *pixels)
{
    gesture_net_start(pixels);
    while (!gesture_net_step()) {
    }
    return gesture_net_output();
}
