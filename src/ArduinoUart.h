#include <Arduino.h>
#include <algorithm>
#include <nrf.h>
#include <nrf_gpio.h>

#include "DialSensor.h"
#include "StoveActuator.h"

class ArduinoUart : public DialSensor, public StoveActuator {
public:
  ArduinoUart(int rx_pin, int tx_pin) : rx_pin_(rx_pin), tx_pin_(tx_pin) {}

  void begin() {
    // Enable pull-up so an idle or unpowered isolator never floats RX.
    pinMode(rx_pin_, INPUT_PULLUP);
    Serial1.setPins(rx_pin_, tx_pin_);
    Serial1.begin(7750, SERIAL_8E1); // Rounds to 9600; set 7750 on UARTE0 below.

    NVIC_DisableIRQ(UARTE0_UART0_IRQn);
    NRF_UARTE0->EVENTS_RXTO = 0;
    NRF_UARTE0->TASKS_STOPRX = 1;
    while (!NRF_UARTE0->EVENTS_RXTO) {
    }
    NRF_UARTE0->EVENTS_ENDRX = 0;
    NVIC_ClearPendingIRQ(UARTE0_UART0_IRQn);
    NRF_UARTE0->BAUDRATE = kBaud7750;
    NRF_UARTE0->TASKS_STARTRX = 1;
    NVIC_EnableIRQ(UARTE0_UART0_IRQn);
  }

  void sendPassthrough() {
    tx_value_ = 0.0f;
    Serial1.write(static_cast<uint8_t>(0x00));
  }

  void end() {
    Serial1.flush();
    Serial1.end();
  }

  void update() {
    // 1. Drain RX FIFO and keep the latest dial reading
    while (Serial1.available() > 0) {
      uint8_t rx = Serial1.read();
      rx_value_ = rx * (1.0f / 255);
    }

    // 2. Send new command for the NEXT transaction (non-blocking)
    uint8_t tx = std::clamp<int>(tx_value_ * 255, 0, 255);
    Serial1.write(tx);
  }

  float read() const override { return rx_value_; }
  void write(float value) override { tx_value_ = value; }

private:
  static constexpr uint32_t kBaud7750 = 0x001FC000;

  const int rx_pin_;
  const int tx_pin_;
  float rx_value_ = 0.0f;
  float tx_value_ = 0.0f;
};
