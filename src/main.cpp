#include <bluefruit.h>
#include <nrf_lpcomp.h>
#include <nrf_pwm.h>

#include "ArduinoBuzzer.h"
#include "ArduinoLed.h"
#include "ArduinoLogger.h"
#include "ArduinoUart.h"
#include "Beeper.h"
#include "BleTelemetry.h"
#include "BleThermometer.h"
#include "StoveController.h"
#include "StoveDial.h"
#include "StoveSupervisor.h"
#include "ThermalController.h"
#include "TimestampLogger.h"
#include "TrendAnalyzer.h"

void delayUs(uint32_t us) { delayMicroseconds(us); }

constexpr int kUartTxPin = D1;
constexpr int kUartRxPin = D0;
constexpr int kBuzzerPPin = A2;
constexpr int kBuzzerNPin = A3;

static void shutdown();

// --- Hardware Instantiation ---

// Tee stream for logging to Serial and BLE
BufferedLogger buffered_logger(1024);
ArduinoLogger arduino_logger(buffered_logger);
TimestampLogger timestamp_logger(arduino_logger);
Logger &Log = timestamp_logger;

// UART communication with PIC
ArduinoUart uart(kUartRxPin, kUartTxPin);

// Configuration
ThrottleConfig throttle_config;
ThermalConfig thermal_config;

uint32_t dial_off_start_ms = 0;

// Actuators
StoveController controller(uart, throttle_config);

// Sensors
StoveDial dial(uart, throttle_config);

// Feedback
ArduinoBuzzer buzzer(NRF_PWM3, kBuzzerPPin, kBuzzerNPin);
Beeper beeper(buzzer);
ArduinoLed red_led(LED_RED);
ArduinoLed green_led(LED_GREEN);

// Logic Modules
TrendAnalyzer analyzer;
ThermalController thermal_controller(analyzer, thermal_config);

// BLE Modules
BleThermometer thermometer(analyzer);
BleTelemetry telemetry(thermal_controller, analyzer, buffered_logger);

// Supervisor (bypassing is handled internally by uart)
StoveConfig stove_config;
StoveSupervisor supervisor(dial, controller, thermal_controller, beeper,
                           analyzer, stove_config, throttle_config);

void setup() {
  uart.begin();

  for (int pin : {D4, D5, D6, D7, D8}) {
    pinMode(pin, INPUT_PULLDOWN);
  }
  for (int pin : {D9, D10}) {
    nrf_gpio_cfg_default(g_ADigitalPinMap[pin]);
  }

  analogWriteResolution(ADC_RESOLUTION);

  red_led.begin();
  green_led.begin();
  green_led.set(1.0f);

  Serial.begin(115200);

  Bluefruit.configPrphConn(BLE_GATT_ATT_MTU_MAX, BLE_GAP_EVENT_LENGTH_DEFAULT,
                           BLE_GATTS_HVN_TX_QUEUE_SIZE_DEFAULT,
                           BLE_GATTC_WRITE_CMD_TX_QUEUE_SIZE_DEFAULT);
  Bluefruit.begin(1, 1);
  Bluefruit.autoConnLed(false);
  Bluefruit.setTxPower(8);
  Bluefruit.setName("KRC Interposer");

  buzzer.begin();
  beeper.beep(Beeper::Signal::POWER_ON);

  while (!Serial && millis() < 1000) {
    beeper.update();
    delay(10);
  }
  Log << "KRC Interceptor Starting...\n";

  thermometer.begin();
  telemetry.begin();
  green_led.set(0.0f);
}

void loop() {
  if (dial.isOff()) {
    if (millis() - dial_off_start_ms > 5000) {
      return shutdown();
    }
  } else {
    dial_off_start_ms = millis();
  }

  uart.update();
  thermometer.update(!dial.isOff());
  supervisor.update();
  red_led.set(thermal_controller.getPower());
  telemetry.update();
  delay(20);
}

static void shutdown() {
  red_led.set(1.0f);
  beeper.beep(Beeper::Signal::POWER_OFF);
  while (!beeper.isIdle()) {
    delay(10);
    beeper.update();
  }

  Log << "Powering off...\n";

  thermometer.end();
  telemetry.update();
  telemetry.end();
  uart.sendPassthrough();
  uart.end();

  Serial.flush();
  Serial.end();

  for (auto pwm : {NRF_PWM0, NRF_PWM1, NRF_PWM2, NRF_PWM3}) {
    nrf_pwm_disable(pwm);
  }
  for (int pin : {kBuzzerPPin, kBuzzerNPin}) {
    pinMode(pin, INPUT_PULLDOWN);
  }
  for (int pin : {kUartTxPin, LED_RED, LED_GREEN, LED_BLUE}) {
    pinMode(pin, INPUT_PULLUP);
  }

  // Set up System OFF Boot trigger based on UART RX Start Bit (High-to-Low)
  nrf_gpio_cfg_sense_input(g_ADigitalPinMap[kUartRxPin], NRF_GPIO_PIN_PULLUP,
                           NRF_GPIO_PIN_SENSE_LOW);
  sd_power_system_off();
}
