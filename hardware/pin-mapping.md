# Pin Mapping

GPIO assignments below are taken from the current firmware. Verify board pin labels and electrical compatibility before connecting hardware.

## ESP32-CAM (AI-Thinker)

| Signal | GPIO |
|---|---:|
| Camera PWDN | 32 |
| Camera RESET | -1 (not connected) |
| Camera XCLK | 0 |
| Camera SIOD | 26 |
| Camera SIOC | 27 |
| Camera Y9 | 35 |
| Camera Y8 | 34 |
| Camera Y7 | 39 |
| Camera Y6 | 36 |
| Camera Y5 | 21 |
| Camera Y4 | 19 |
| Camera Y3 | 18 |
| Camera Y2 | 5 |
| Camera VSYNC | 25 |
| Camera HREF | 23 |
| Camera PCLK | 22 |
| Flash LED | 4 |
| UART TX to controller | 14 |
| UART RX from controller (optional) | 13 |

## ESP32 DevKit V1 controller

| Signal | GPIO |
|---|---:|
| Pan servo | 13 |
| Tilt servo | 18 |
| UART RX2 (from camera TX) | 16 |
| UART TX2 (optional to camera RX) | 17 |
| L298N IN1 | 25 |
| L298N IN2 | 26 |
| L298N IN3 | 27 |
| L298N IN4 | 14 |
| L298N ENA | 33 |
| L298N ENB | 32 |
| Laser output pin (firmware holds LOW) | 5 |

## Notes
- The camera's GPIO 4 flash LED indicates detection.
- The controller's GPIO 5 output is forced LOW in this public version for safety.
- Check boot-strapping pins, board variants and peripheral conflicts before changing wiring.
