#include "StoveController.h"
#include "Logger.h"
#include "sfloat.h"
#include <algorithm>

extern "C" uint32_t millis();

StoveController::StoveController(StoveActuator &actuator,
                             const ThrottleConfig &config)
    : actuator_(actuator), config_(config) {}

void StoveController::setThrottle(StoveThrottle throttle) {
  if (!isNear(throttle, printed_throttle_)) {
    Log << "StoveController::setThrottle(/*position=*/" << throttle.position
        << ", /*boost=*/" << throttle.boost << ")\n";
    printed_throttle_ = throttle;
  }
  released_ = false;
  throttle_ = throttle;
}

void StoveController::release() {
  if (!released_) {
    Log << "StoveController::release()\n";
  }
  released_ = true;
  current_boost_ = 0;
  is_boost_pulse_active_ = false;
  is_deboosting_ = false;
  printed_throttle_ = {};
}

void StoveController::update() {
  uint32_t now_ms = millis();
  updateTargetPwm(now_ms);
  actuator_.write(target_pwm_);
}

void StoveController::updateTargetPwm(uint32_t now_ms) {
  if (released_) {
    target_pwm_ = 0.0f;
    return;
  }

  float value = std::max(config_.min, throttle_.position * config_.max);

  if (throttle_.boost < current_boost_ ||
      (throttle_.boost == 0 && is_boost_pulse_active_)) {
    current_boost_ = 0;
    is_boost_pulse_active_ = false;
    is_deboosting_ = true;
    last_boost_change_ms_ = now_ms;
  }

  if (is_deboosting_) {
    if (throttle_.boost == 0 &&
        now_ms - last_boost_change_ms_ < kDeboostHoldMs) {
      target_pwm_ = std::min(value, config_.max - 0.1f);
      return;
    }
    is_deboosting_ = false;
  }

  if (throttle_.boost == current_boost_) {
    target_pwm_ = value;
    return;
  }

  if (now_ms - last_boost_change_ms_ < 1000) {
    target_pwm_ = is_boost_pulse_active_ ? config_.boost : config_.max;
    return;
  }

  if (is_boost_pulse_active_) {
    target_pwm_ = config_.max;
    ++current_boost_;
  } else {
    target_pwm_ = config_.boost;
  }

  is_boost_pulse_active_ = !is_boost_pulse_active_;
  last_boost_change_ms_ = now_ms;
}

