#pragma once

/**
 * @brief Initialize the barrier servo on SERVO_PIN using LEDC_TIMER_1 / LEDC_CHANNEL_2.
 *        Must be called after initCamera() so OV7670 claims LEDC_TIMER_0 first.
 */
bool initServo();

/**
 * @brief Open the barrier to SERVO_OPEN_ANGLE and auto-close after SERVO_OPEN_HOLD_MS.
 *        Calling again while already open extends the hold duration.
 */
void openGateBarrier(const char* reason);

/**
 * @brief Close the barrier immediately to SERVO_CLOSED_ANGLE and release PWM after settling.
 */
void closeGateBarrierNow(const char* reason);
