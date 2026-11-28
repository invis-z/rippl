#include "jpeg_internal.h"

enum {
    COSINE_ONE = 1024,
    COSINE_STEPS = 32,
    ROW_SHIFT = 10,
    COL_SHIFT = 12,
    BLOCK_SIDE = 8,
    LEVEL_SHIFT = 128,
    SAMPLE_MAX = 255,
    DELTA_LIMIT = 4095,
    COEFFICIENT_LIMIT = 65535,
    ROW_LIMIT = 131071,
    IDCT_BITS = 10,
    PASS1_BITS = 2,
    C_0_298631336 = 306,
    C_0_390180644 = 400,
    C_0_541196100 = 554,
    C_0_765366865 = 784,
    C_0_899976223 = 922,
    C_1_175875602 = 1204,
    C_1_501321110 = 1537,
    C_1_847759065 = 1892,
    C_1_961570560 = 2009,
    C_2_053119869 = 2102,
    C_2_562915447 = 2624,
    C_3_072711026 = 3146
};

static const int32_t COSINES[9] = {1024, 1004, 946, 851, 724, 569, 392, 200, 0};

static int32_t cosine(uint32_t step)
{
    step %= COSINE_STEPS;
    if (step <= 8) {
        return COSINES[step];
    }
    if (step <= 16) {
        return -COSINES[16 - step];
    }
    if (step <= 24) {
        return -COSINES[step - 16];
    }
    return COSINES[32 - step];
}

static int32_t averaged_cosine(uint32_t position, uint32_t frequency, uint32_t shift)
{
    uint32_t width = 1u << shift;
    int32_t sum = 0;
    for (uint32_t pixel = position * width; pixel < (position + 1) * width; pixel++) {
        sum += cosine((2 * pixel + 1) * frequency);
    }
    int32_t half = (int32_t)width / 2;
    return sum >= 0 ? (sum + half) / (int32_t)width : -((-sum + half) / (int32_t)width);
}

void jpeg_prepare_kernel(JpegDecoder *decoder)
{
    for (uint32_t position = 0; position < decoder->outputs; position++) {
        for (uint32_t frequency = 0; frequency < BLOCK_SIDE; frequency++) {
            int32_t value = averaged_cosine(position, frequency, decoder->shift);
            if (frequency == 0) {
                value = (value * COSINES[4] + COSINE_ONE / 2) / COSINE_ONE;
            }
            decoder->kernel[position][frequency] = value;
        }
    }
}

bool jpeg_coefficient_used(const JpegDecoder *decoder, uint32_t natural)
{
    bool across = false;
    bool down = false;
    for (uint32_t position = 0; position < decoder->outputs; position++) {
        across = across || decoder->kernel[position][natural % BLOCK_SIDE] != 0;
        down = down || decoder->kernel[position][natural / BLOCK_SIDE] != 0;
    }
    return across && down;
}

static int32_t clamp(int32_t value, int32_t low, int32_t high)
{
    return value < low ? low : value > high ? high : value;
}

static int32_t descale(int32_t value, uint32_t shift)
{
    int32_t half = 1 << (shift - 1);
    return value >= 0 ? (value + half) >> shift : -((-value + half) >> shift);
}

static int32_t dequantized(const JpegDecoder *decoder, uint32_t component, uint32_t index)
{
    const int32_t *quant = decoder->quant[decoder->components[component].quant];
    int64_t value = (int64_t)decoder->coefficients[index] * quant[index];
    if (value < -COEFFICIENT_LIMIT) {
        return -COEFFICIENT_LIMIT;
    }
    if (value > COEFFICIENT_LIMIT) {
        return COEFFICIENT_LIMIT;
    }
    return (int32_t)value;
}

static CoverRect block_rect(const JpegDecoder *decoder, uint32_t component, uint32_t block_x,
                            uint32_t block_y)
{
    const JpegComponent *info = &decoder->components[component];
    uint32_t width = BLOCK_SIDE * (decoder->h_max / info->h);
    uint32_t height = BLOCK_SIDE * (decoder->v_max / info->v);
    return (CoverRect){block_x * width, block_y * height, width, height};
}

bool jpeg_block_row_past_crop(const JpegDecoder *decoder, uint32_t component, uint32_t block_y)
{
    CoverRect rect = block_rect(decoder, component, 0, block_y);
    return rect.y >= decoder->grid->start_y + decoder->grid->span;
}

static bool dequantize_rows(const JpegDecoder *decoder, uint32_t component, int32_t *values,
                            bool *rows_used)
{
    bool any = false;
    for (uint32_t v = 0; v < BLOCK_SIDE; v++) {
        rows_used[v] = false;
        for (uint32_t u = 0; u < BLOCK_SIDE; u++) {
            uint32_t index = v * BLOCK_SIDE + u;
            values[index] =
                decoder->coefficients[index] == 0 ? 0 : dequantized(decoder, component, index);
            rows_used[v] = rows_used[v] || values[index] != 0;
        }
        any = any || rows_used[v];
    }
    return any;
}

static void idct_8_1d(const int32_t *in, uint32_t in_stride, int32_t *out, uint32_t out_stride,
                      uint32_t shift, bool clamp_row)
{
    int32_t d0 = in[0];
    int32_t d1 = in[in_stride];
    int32_t d2 = in[2 * in_stride];
    int32_t d3 = in[3 * in_stride];
    int32_t d4 = in[4 * in_stride];
    int32_t d5 = in[5 * in_stride];
    int32_t d6 = in[6 * in_stride];
    int32_t d7 = in[7 * in_stride];
    if ((d1 | d2 | d3 | d4 | d5 | d6 | d7) == 0) {
        int32_t dc = clamp_row
                         ? clamp(d0 * (1 << PASS1_BITS), -COEFFICIENT_LIMIT, COEFFICIENT_LIMIT)
                         : clamp(descale(d0, PASS1_BITS + 3), -DELTA_LIMIT, DELTA_LIMIT);
        for (uint32_t index = 0; index < BLOCK_SIDE; index++) {
            out[index * out_stride] = dc;
        }
        return;
    }
    int32_t z1 = (d2 + d6) * C_0_541196100;
    int32_t tmp2 = z1 - d6 * C_1_847759065;
    int32_t tmp3 = z1 + d2 * C_0_765366865;
    int32_t tmp0 = (d0 + d4) * (1 << IDCT_BITS);
    int32_t tmp1 = (d0 - d4) * (1 << IDCT_BITS);
    int32_t tmp10 = tmp0 + tmp3;
    int32_t tmp13 = tmp0 - tmp3;
    int32_t tmp11 = tmp1 + tmp2;
    int32_t tmp12 = tmp1 - tmp2;
    tmp0 = d7;
    tmp1 = d5;
    tmp2 = d3;
    tmp3 = d1;
    z1 = tmp0 + tmp3;
    int32_t z2 = tmp1 + tmp2;
    int32_t z3 = tmp0 + tmp2;
    int32_t z4 = tmp1 + tmp3;
    int32_t z5 = (z3 + z4) * C_1_175875602;
    tmp0 *= C_0_298631336;
    tmp1 *= C_2_053119869;
    tmp2 *= C_3_072711026;
    tmp3 *= C_1_501321110;
    z1 *= -C_0_899976223;
    z2 *= -C_2_562915447;
    z3 = z3 * -C_1_961570560 + z5;
    z4 = z4 * -C_0_390180644 + z5;
    tmp0 += z1 + z3;
    tmp1 += z2 + z4;
    tmp2 += z2 + z3;
    tmp3 += z1 + z4;
    int32_t limit = clamp_row ? COEFFICIENT_LIMIT : DELTA_LIMIT;
    out[0 * out_stride] = clamp(descale(tmp10 + tmp3, shift), -limit, limit);
    out[7 * out_stride] = clamp(descale(tmp10 - tmp3, shift), -limit, limit);
    out[1 * out_stride] = clamp(descale(tmp11 + tmp2, shift), -limit, limit);
    out[6 * out_stride] = clamp(descale(tmp11 - tmp2, shift), -limit, limit);
    out[2 * out_stride] = clamp(descale(tmp12 + tmp1, shift), -limit, limit);
    out[5 * out_stride] = clamp(descale(tmp12 - tmp1, shift), -limit, limit);
    out[3 * out_stride] = clamp(descale(tmp13 + tmp0, shift), -limit, limit);
    out[4 * out_stride] = clamp(descale(tmp13 - tmp0, shift), -limit, limit);
}

static void inverse_8(const JpegDecoder *decoder, uint32_t component, int32_t *samples)
{
    int32_t values[JPEG_BLOCK];
    bool rows_used[BLOCK_SIDE];
    int32_t work[JPEG_BLOCK];
    dequantize_rows(decoder, component, values, rows_used);
    for (uint32_t v = 0; v < BLOCK_SIDE; v++) {
        if (!rows_used[v]) {
            for (uint32_t x = 0; x < BLOCK_SIDE; x++) {
                work[v * BLOCK_SIDE + x] = 0;
            }
        } else {
            idct_8_1d(values + v * BLOCK_SIDE, 1, work + v * BLOCK_SIDE, 1, IDCT_BITS - PASS1_BITS,
                      true);
        }
    }
    for (uint32_t x = 0; x < BLOCK_SIDE; x++) {
        idct_8_1d(work + x, BLOCK_SIDE, samples + x, BLOCK_SIDE, IDCT_BITS + PASS1_BITS + 3, false);
    }
}

static void inverse_reduced(const JpegDecoder *decoder, uint32_t component, int32_t *samples)
{
    uint32_t outputs = decoder->outputs;
    uint32_t half = outputs / 2;
    int32_t values[JPEG_BLOCK];
    bool rows_used[BLOCK_SIDE];
    int32_t rows[BLOCK_SIDE][4];
    dequantize_rows(decoder, component, values, rows_used);
    for (uint32_t v = 0; v < BLOCK_SIDE; v++) {
        if (!rows_used[v]) {
            for (uint32_t x = 0; x < outputs; x++) {
                rows[v][x] = 0;
            }
            continue;
        }
        const int32_t *src = values + v * BLOCK_SIDE;
        for (uint32_t x = 0; x < half; x++) {
            const int32_t *k = decoder->kernel[x];
            int32_t even = k[0] * src[0] + k[2] * src[2] + k[4] * src[4] + k[6] * src[6];
            int32_t odd = k[1] * src[1] + k[3] * src[3] + k[5] * src[5] + k[7] * src[7];
            rows[v][x] = clamp(descale(even + odd, ROW_SHIFT), -ROW_LIMIT, ROW_LIMIT);
            rows[v][outputs - 1 - x] = clamp(descale(even - odd, ROW_SHIFT), -ROW_LIMIT, ROW_LIMIT);
        }
    }
    for (uint32_t x = 0; x < outputs; x++) {
        int32_t col[BLOCK_SIDE];
        for (uint32_t v = 0; v < BLOCK_SIDE; v++) {
            col[v] = rows[v][x];
        }
        for (uint32_t y = 0; y < half; y++) {
            const int32_t *k = decoder->kernel[y];
            int32_t even = k[0] * col[0] + k[2] * col[2] + k[4] * col[4] + k[6] * col[6];
            int32_t odd = k[1] * col[1] + k[3] * col[3] + k[5] * col[5] + k[7] * col[7];
            samples[y * outputs + x] =
                clamp(descale(even + odd, COL_SHIFT), -DELTA_LIMIT, DELTA_LIMIT);
            samples[(outputs - 1 - y) * outputs + x] =
                clamp(descale(even - odd, COL_SHIFT), -DELTA_LIMIT, DELTA_LIMIT);
        }
    }
}

static bool any_used_coefficient(const JpegDecoder *decoder)
{
    for (uint32_t natural = 0; natural < JPEG_BLOCK; natural++) {
        if (decoder->coefficients[natural] != 0 && jpeg_coefficient_used(decoder, natural)) {
            return true;
        }
    }
    return false;
}

static void add_samples(JpegDecoder *decoder, uint32_t component, CoverRect block, int32_t *samples,
                        bool whole)
{
    uint32_t outputs = decoder->outputs;
    if (whole) {
        uint32_t count = outputs * outputs;
        for (uint32_t index = 0; index < count; index++) {
            samples[index] = clamp(samples[index] + LEVEL_SHIFT, 0, SAMPLE_MAX);
        }
    }
    cover_grid_add_block(decoder->grid, component, block, outputs, samples);
}

static int32_t dc_level(const JpegDecoder *decoder, uint32_t component)
{
    int32_t level = dequantized(decoder, component, 0);
    return level >= 0 ? (level + 4) / 8 : -((-level + 4) / 8);
}

void jpeg_output_block(JpegDecoder *decoder, uint32_t component, uint32_t block_x, uint32_t block_y,
                       JpegBlockKind kind)
{
    CoverRect block = block_rect(decoder, component, block_x, block_y);
    if (!cover_grid_touches(decoder->grid, block)) {
        return;
    }
    if (kind == JPEG_BLOCK_DC_FIRST || kind == JPEG_BLOCK_DC_DELTA ||
        (kind == JPEG_BLOCK_WHOLE && decoder->outputs == 1)) {
        int32_t level = dc_level(decoder, component);
        level += kind == JPEG_BLOCK_DC_DELTA ? 0 : LEVEL_SHIFT;
        level = kind == JPEG_BLOCK_WHOLE ? clamp(level, 0, SAMPLE_MAX) : level;
        cover_grid_add(decoder->grid, component, block, clamp(level, -DELTA_LIMIT, DELTA_LIMIT));
        return;
    }
    if (kind == JPEG_BLOCK_AC_DELTA && !any_used_coefficient(decoder)) {
        return;
    }
    int32_t samples[JPEG_BLOCK];
    if (decoder->outputs == BLOCK_SIDE) {
        inverse_8(decoder, component, samples);
    } else {
        inverse_reduced(decoder, component, samples);
    }
    add_samples(decoder, component, block, samples, kind == JPEG_BLOCK_WHOLE);
}
