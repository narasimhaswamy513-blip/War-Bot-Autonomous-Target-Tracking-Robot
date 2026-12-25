# Wiring Guide

## 1. ESP32-CAM to ESP32 controller UART

| ESP32-CAM AI-Thinker | ESP32 DevKit V1 | Purpose |
|---|---|---|
| GPIO 14 (TX) | GPIO 16 (RX2) | Camera tracking data |
| GPIO 13 (RX) | GPIO 17 (TX2) | Optional reverse UART connection |
| GND | GND | Common signal reference |

The camera transmits at 115200 baud using 8-N-1 serial format. The controller reads the stream on Serial2 at the same baud rate.

Use compatible 3.3 V UART logic levels. Do not connect a 5 V UART signal directly to an ESP32 GPIO.

## 2. L298N to ESP32 controller

| L298N | ESP32 GPIO |
|---|---:|
| IN1 | 25 |
| IN2 | 26 |
| IN3 | 27 |
| IN4 | 14 |
| ENA | 33 |
| ENB | 32 |

Connect motor outputs to the two motor channels on the L298N. The source assumes the direction wiring shown by these assignments. If a motor rotates in the wrong direction, disconnect power and verify the motor leads and driver mapping.

## 3. Pan and tilt servos

| Servo signal | ESP32 GPIO |
|---|---:|
| Pan | 13 |
| Tilt | 18 |

Use a supply that meets servo voltage and current requirements. Join the servo supply ground to ESP32 ground. Do not assume the ESP32 board's 5 V rail can supply servo stall current.

## 4. Camera board

The camera sensor wiring follows the AI-Thinker ESP32-CAM pin mapping in [pin-mapping.md](pin-mapping.md). The onboard flash LED is controlled on GPIO 4.

## 5. Power and commissioning
- Use a regulated supply appropriate for each board, motor driver and servo.
- Keep motor supply current out of ESP32 GPIO and 3.3 V rails.
- Establish common ground between the ESP32 controller, motor driver and signal interfaces as required by the power design.
- Initially test with the robot's driven wheels lifted clear of the ground.
- Verify motor direction, servo limits, UART data and Wi-Fi access independently before enabling autonomous mode.
- The published firmware keeps the optional laser output LOW.

**Important:** This is a source-code pin guide, not a verified electrical schematic. Confirm actual module pin labels and power topology before applying power.
