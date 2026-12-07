#include "StoveController.h"
#include "StoveActuator.h"
#include <ArduinoFake.h>
#include <doctest.h>

using namespace fakeit;

TEST_CASE("StoveController Logic") {

  Fake(Method(ArduinoFake(), delayMicroseconds));
  Fake(Method(ArduinoFake(), millis));
  Mock<StoveActuator> actuator_mock;

  Fake(Method(actuator_mock, write));

  ThrottleConfig config;

  StoveController controller(actuator_mock.get(), config);

  SUBCASE("Passthrough before throttle and after release") {
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    controller.update();
    Verify(Method(actuator_mock, write).Using(0.0f)).Once();

    controller.setThrottle({.position = 0.0f, .boost = 0});
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.min)).Once();

    controller.release();
    controller.update();
    Verify(Method(actuator_mock, write).Using(0.0f)).Twice();
  }

  SUBCASE("Minimum output clamping") {
    // Request a value below the threshold (or even 0)
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    controller.setThrottle({.position = 0.0f, .boost = 0});
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.min)).Once();

    // Request a value slightly above the threshold
    float above_pos = config.min * 1.1f;
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1000);
    controller.setThrottle({.position = above_pos / config.max, .boost = 0});
    controller.update();
    Verify(Method(actuator_mock, write).Using(above_pos)).Once();
  }

  SUBCASE("Normal operation (no boost)") {
    StoveThrottle throttle{.position = 0.5f, .boost = 0};

    When(Method(ArduinoFake(), millis)).AlwaysReturn(2000);

    controller.setThrottle(throttle);
    controller.update();

    // value = 0.5 * config.max
    Verify(Method(actuator_mock, write).Using(0.5f * config.max)).Once();

    When(Method(ArduinoFake(), millis)).AlwaysReturn(3001);
    controller.setThrottle(throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(0.5f * config.max)).Twice();
  }

  SUBCASE("Boost activation") {
    StoveThrottle throttle{.position = 1.0f, .boost = 2};
    StoveThrottle throttle_reset{.position = 1.0f, .boost = 0};

    // 1. First call. current_boost_ = 0.
    When(Method(ArduinoFake(), millis)).Return(10000);
    controller.setThrottle(throttle_reset);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max)).Once();

    // 2. Second call, start boosting.
    // Logic: write(config.boost)
    When(Method(ArduinoFake(), millis)).Return(11001);
    controller.setThrottle(throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.boost)).Once();

    // 3. Third call, continue boosting.
    // Logic: write(config.max), ++current_boost_
    When(Method(ArduinoFake(), millis)).Return(12002);
    controller.setThrottle(throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max)).Twice();

    // 4. Fourth call, pulse high again to reach boost 2
    // Logic: write(config.boost)
    When(Method(ArduinoFake(), millis)).Return(13003);
    controller.setThrottle(throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.boost)).Twice();

    // 5. Fifth call, finish pulse, increment boost to 2.
    // Logic: write(config.max), ++current_boost_
    When(Method(ArduinoFake(), millis)).Return(14004);
    controller.setThrottle(throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max)).Exactly(3);

    // 6. Sixth call, steady state (boost 2 == boost 2).
    // Should maintain value (config.max) and NOT reset.
    When(Method(ArduinoFake(), millis)).Return(15005);
    controller.setThrottle(throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max)).Exactly(4);
  }

  SUBCASE("Boost cancellation") {
    const float value = 0.95f * config.max;

    // 1. Get to boost state first
    StoveThrottle boost_throttle{.position = 1.0f, .boost = 1};
    // First call, start boosting
    When(Method(ArduinoFake(), millis)).AlwaysReturn(10000);
    controller.setThrottle(boost_throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.boost)).Once();

    // Second call, finish pulse, current_boost becomes 1
    When(Method(ArduinoFake(), millis)).AlwaysReturn(11001);
    controller.setThrottle(boost_throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max)).Once();

    // 2. Cancel boost: hold dip for kDeboostHoldMs so PIC slew can reach it
    StoveThrottle lower_throttle{.position = 0.95f, .boost = 0};
    When(Method(ArduinoFake(), millis)).AlwaysReturn(12002);
    controller.setThrottle(lower_throttle);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max - 0.1f)).Once();

    When(Method(ArduinoFake(), millis)).AlwaysReturn(12202);
    controller.update();
    Verify(Method(actuator_mock, write).Using(config.max - 0.1f)).Twice();

    When(Method(ArduinoFake(), millis)).AlwaysReturn(12302);
    controller.update();
    Verify(Method(actuator_mock, write).Using(value)).Once();
  }
}
