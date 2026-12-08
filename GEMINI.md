# KRC Interposer - Agent Instructions

This file provides architectural context, project constraints, and coding conventions for the KRC Interposer project.
Always refer to these guidelines when making modifications or suggesting changes.

## General Agent Guidelines
- **Be cautious with code changes:** Resist your urge to write code. Do not assume the user wants you to write code.
- **Ask before acting:** Whenever you want to make unrelated changes or fixes, you MUST ask the user first.
- **Fresh Context:** ALWAYS read the latest content of a file before attempting to modify it, to ensure your edits are based on the most current state.
- **Honest Uncertainty:** When explaining technical behavior or causes that you are unsure about, do NOT use authoritative adverbs that imply statistical certainty (e.g., "often", "usually", "many"). Instead, use probabilistic language that honestly communicates your uncertainty (e.g., "probably", "might", "it is possible that"). Never guess authoritatively.

## Project Overview
The KRC Interposer is a smart hardware device that sits between a Miele induction stove and its physical control dial. It upgrades the standard dial into a closed-loop controller by connecting to Kuhn Rikon Comfort (KRC) smart cookware (Hotpan, Duromatic) via BLE.

## Hardware Platform
- **Two-Board Isolated Architecture:** Built as a two-board breakaway panel (`kicad/interposer.kicad_pcb`) connected by a USB-C cable (`J3 ↔ J4`) carrying custom `3.3 V` logic signals (never connect `J3`/`J4` to a USB host).
  - **Stove Board (`PIC16F17114` + `ISO7021DR`):** Powered from the stove's current-limited `5 V` dial reference rail (`J1`). Always active at `31 kHz` (`LFINTOSC`) with unused peripherals disabled via `PMD0`–`PMD4`.
    - **Pulsed Dial Sampling:** Excites the `10 kΩ` dial potentiometer (`J2`) via `RA5` (`DIAL_EXC`) through `R3` (`220 Ω`, `C3` = `10 nF`, wiper `RA4` with `270 kΩ` pull-down `R4`) only during ~1.2 ms ADC conversions, keeping total stove-side draw around `~100 µA` at Off and `~325 µA` peak (below the `500 µA` passive load of the stock pot).
    - **Analog Output & Slewing:** Drives `STOVE_SIG` (`J1` Pad 2) from the internal 8-bit buffered DAC (`DAC1OUT1` on `RA0`), tri-stating `OE0` when output is `< OFF_THRESHOLD` (`5`) and slewing transitions at `±3` LSB per loop.
    - **Safety Interlocks:** Commands are `0x00` for passthrough or `1..255` for override (clamped `≥ MIN_OVERRIDE_VAL = 25`). A `2 s` (`200`-tick) UART software watchdog (`sw_watchdog`) and unexpected mid-cook passthrough detection latch `error_latched` (`OFF_THRESHOLD` output) until the dial visits Off (`adc < 5`). Cold power-on resets engage `por_hold` (`0 V` output) until the dial visits Off once.
  - **XIAO Board (`Seeed Studio XIAO nRF52840` + Piezo Buzzer):** Powered independently from `5 V` USB on the XIAO's own USB-C port. Drives differential PWM chimes across `A2`/`A3` (`220 Ω` series `R1` + `12 × 12 mm` buzzer `B1`).
  - **Isolated Link & LVP (`ISO7021DR`):** Two unidirectional channels carry `7750`-baud `8E1` UART (`NRF_UARTE0` on `D0` RX / `D1` TX ↔ `RA2` TX / `RA1` RX). For bench PIC programming, `J3` `SBU1/SBU2` carries `MCLR` (`D10`) and `J1` Pad 2 carries `ICSPDAT` (`D9`).
- **Wake & Sleep:** The XIAO enters `System OFF` (`sd_power_system_off`) with `NRF_GPIO_PIN_SENSE_LOW` armed on UART RX (`D0`). When the physical dial enters Boil (`adc > WAKEUP_THRESHOLD = 222`, not in `por_hold`), the PIC transmits telemetry, whose falling start bit wakes the XIAO.

## Core Architecture & Components
The firmware enforces strict separation of concerns to allow native testing on host machines. Hardware interactions are abstracted behind interfaces (`DialSensor`, `StoveActuator`, `Buzzer`, `Led`, `Logger`).

- **`pic/firmware.c` & `pic/programmer.cpp`:** Companion `PIC16F17114` firmware (`XC8`, `firmware_data.h` generated via `hex_to_header.py`) and integrated XIAO LVP programmer (`env:pic`).
- **`StoveSupervisor`:** Manages high-level states (`SCANNING`, `CONNECTED`, `ACTIVE`, `DISCONNECTED`), maps dial positions (`0.0–1.0` → `30°C–120°C`), keeps the last target across brief slips through Off, applies `20°C`/`10°C` boost hysteresis, and triggers `Beeper` signals. The 5-second Off shutdown timer is handled in `src/main.cpp`.
- **`ThermalController`:** Computes power from proportional error against lookahead temperature (`system_lag_ms = 30 s` via `TrendAnalyzer`) plus ambient heat-loss feed-forward compensation (`ambient_temp = 20°C`).
- **`StoveController`:** Translates logical `StoveThrottle` requests (`0.0–1.0` position, discrete boost count) into normalized `0.0–1.0` commands on `StoveActuator` (`0.0` releases to PIC passthrough), generating timed above-`max` boost pulses and a `300 ms` de-boost dip.
- **`StoveDial` & `ArduinoUart`:** `ArduinoUart` implements both `DialSensor` and `StoveActuator` over `7750`-baud `8E1` UART (`NRF_UARTE0` `kBaud7750`); `StoveDial` maps raw `0.0–1.0` readings into `isOff()`, `getPosition()`, and `isBoil()`.
- **`TrendAnalyzer`:** Thread-safe 15-reading linear regression buffer using running-maximum monotonic filtering (`max_y`) to ignore transient negative temperature dips (such as briefly lifting a lid) while forecasting temperature across `system_lag_ms`.
- **`BleThermometer` (Central):** Scans for and connects to KRC BLE peripherals (`"DUROMATIC"`, `"HOTPAN"`, `"FAKEPOT"`), pausing scans while the dial is Off while retaining any live connection until shutdown.
- **`BleTelemetry` (Peripheral):** Broadcasts live thermal state and `BufferedLogger` logs to the companion app.

## State Machine Workflow
1. **Sleep:** XIAO is in `System OFF`; PIC monitors the physical dial and mirrors it to `STOVE_SIG`.
2. **Wake:** Dial turns below `0` into **Boil** (`ADC > 222`); PIC UART TX falling start bit wakes the XIAO.
3. **`SCANNING`:** Searches for a KRC lid while `StoveController::release()` commands `0x00` passthrough (stove continues following the physical knob).
4. **`CONNECTED`:** Lid found with dial above Off; plays confirmation chime, sets target temperature (`30°C–120°C`), and ramps throttle from `1.0` down to minimum over `1 s` before switching to `ACTIVE`.
5. **`ACTIVE`:** Runs `ThermalController` PID loop; engages hardware boost pulses when `>= 20°C` below target and disengages when `< 10°C` away. Holding the dial at Off for `5 s` chimes, sends `0x00` passthrough, and enters `System OFF`.
6. **`DISCONNECTED`:** Triggered immediately if BLE connection drops; plays warning chime and clamps throttle to safe minimum (`throttle_config_.min`), recovering to `ACTIVE` if signal returns.

## Coding Style & Conventions
- **Language:** C++17.
- **Control Flow:** Strongly prefer early returns (guard clauses) over deeply nested `if` statements.
- **Dependency Injection:** Pass dependencies as references in constructors (e.g., `StoveController(StoveActuator &actuator, ...)`). Do not instantiate hardware components inside logic classes.
- **Naming:**
  - Classes/Structs: `PascalCase`
  - Methods: `camelCase`
  - Variables: `snake_case` (with trailing underscores for private members: `variable_`)
  - Constants: `kCamelCase` (e.g., `kStovePwmPin`) or `UPPER_SNAKE_CASE`.

## Testing Strategy
- **Framework:** PlatformIO using `doctest` and `ArduinoFake`.
- **Command:** `pio test -e native`
- **Rule:** All logic modules (`StoveSupervisor`, `StoveController`, `ThermalController`, etc.) MUST be thoroughly unit-tested. Hardware abstractions (mocking pins, time, etc.) must be used to ensure tests can run entirely natively without target hardware. When changing behavior or state transitions, always update the corresponding tests.
