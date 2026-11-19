#ifndef CONTROL_BLOCKS_H
#define CONTROL_BLOCKS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLK_MIN_DT_S 0.0001f

typedef struct {
    float accumulator;
} blk_integrator_t;

typedef struct {
    float prev_input;
    bool is_initialized;
} blk_derivative_t;

typedef struct {
    float prev_output;
    bool is_initialized;
} blk_ema_t;

// Algebraic (stateless) block functions
float blk_sum(float a, float b);
float blk_sum3(float a, float b, float c);
float blk_gain(float input, float gain);
float blk_clamp(float input, float min_val, float max_val);
float blk_deadband(float error, float threshold);
float blk_saturation(float input, float min_val, float max_val, bool *out_is_saturated);

// Stateful block functions
void blk_integrator_reset(blk_integrator_t *state);
float blk_integrator_aw(blk_integrator_t *state, float input, float ki, float dt, bool is_saturated, float min_val, float max_val);

void blk_derivative_reset(blk_derivative_t *state);
float blk_derivative(blk_derivative_t *state, float measurement, float dt);

void blk_ema_reset(blk_ema_t *state);
float blk_lowpass_ema(blk_ema_t *state, float input, float alpha);

#ifdef __cplusplus
}
#endif

#endif // CONTROL_BLOCKS_H
