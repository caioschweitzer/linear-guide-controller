#include "control_blocks.h"
#include <math.h>
#include <stddef.h>

static bool is_valid_float(float v) {
    return (!isnan(v) && !isinf(v));
}

float blk_sum(float a, float b) {
    if (!is_valid_float(a) || !is_valid_float(b)) return 0.0f;
    return a + b;
}

float blk_sum3(float a, float b, float c) {
    if (!is_valid_float(a) || !is_valid_float(b) || !is_valid_float(c)) return 0.0f;
    return a + b + c;
}

float blk_gain(float input, float gain) {
    if (!is_valid_float(input) || !is_valid_float(gain)) return 0.0f;
    return input * gain;
}

float blk_clamp(float input, float min_val, float max_val) {
    if (!is_valid_float(input)) return 0.0f;
    if (input < min_val) return min_val;
    if (input > max_val) return max_val;
    return input;
}

float blk_deadband(float error, float threshold) {
    if (!is_valid_float(error)) return 0.0f;
    if (fabsf(error) <= threshold) return 0.0f;
    return error;
}

float blk_saturation(float input, float min_val, float max_val, bool *out_is_saturated) {
    if (!is_valid_float(input)) {
        if (out_is_saturated) *out_is_saturated = false;
        return 0.0f;
    }

    if (input > max_val) {
        if (out_is_saturated) *out_is_saturated = true;
        return max_val;
    }
    if (input < min_val) {
        if (out_is_saturated) *out_is_saturated = true;
        return min_val;
    }

    if (out_is_saturated) *out_is_saturated = false;
    return input;
}

void blk_integrator_reset(blk_integrator_t *state) {
    if (!state) return;
    state->accumulator = 0.0f;
}

float blk_integrator_aw(blk_integrator_t *state, float input, float ki, float dt,
                        bool is_saturated, float min_val, float max_val) {
    if (!state || !is_valid_float(input) || !is_valid_float(ki) || !is_valid_float(dt)) {
        return 0.0f;
    }

    if (ki == 0.0f) {
        state->accumulator = 0.0f;
        return 0.0f;
    }

    if (!is_saturated && dt > BLK_MIN_DT_S) {
        state->accumulator += ki * input * dt;
        state->accumulator = blk_clamp(state->accumulator, min_val, max_val);
    }

    return state->accumulator;
}

void blk_derivative_reset(blk_derivative_t *state) {
    if (!state) return;
    state->prev_input = 0.0f;
    state->is_initialized = false;
}

float blk_derivative(blk_derivative_t *state, float measurement, float dt) {
    if (!state || !is_valid_float(measurement) || !is_valid_float(dt)) {
        return 0.0f;
    }

    if (!state->is_initialized || dt <= BLK_MIN_DT_S) {
        state->prev_input = measurement;
        state->is_initialized = true;
        return 0.0f;
    }

    float deriv = (measurement - state->prev_input) / dt;
    state->prev_input = measurement;
    return deriv;
}

void blk_ema_reset(blk_ema_t *state) {
    if (!state) return;
    state->prev_output = 0.0f;
    state->is_initialized = false;
}

float blk_lowpass_ema(blk_ema_t *state, float input, float alpha) {
    if (!state || !is_valid_float(input) || !is_valid_float(alpha)) {
        return 0.0f;
    }

    if (alpha <= 0.0f || alpha > 1.0f) {
        alpha = 0.2f;
    }

    if (!state->is_initialized) {
        state->prev_output = input;
        state->is_initialized = true;
        return input;
    }

    float out = (alpha * input) + ((1.0f - alpha) * state->prev_output);
    state->prev_output = out;
    return out;
}
