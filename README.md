# ESP32 Colour-Tracking Robot with Web Control

A two-controller ESP32 robotics project combining colour-based visual tracking, a live camera stream, pan/tilt movement and browser-based manual driving.

> **Detection method:** The ESP32-CAM firmware uses HSV colour thresholds to detect red/orange regions. This is classical image processing, not a trained AI or machine-learning model.

## Features
- ESP32-CAM (AI-Thinker) captures VGA frames and detects red/orange pixels using HSV thresholds.
- Object position is estimated from the average coordinates of matching pixels.
- Tracking offsets and detection state are sent to a second ESP32 over UART.
- MJPEG camera stream is served over the camera board's Wi-Fi access point.
- ESP32 DevKit V1 hosts a responsive browser controller for manual driving and pan/tilt positioning.
- Automatic mode adjusts pan/tilt from camera offsets and runs a sweep/search routine when the target is not detected.
- A browser-command watchdog stops manual movement when commands stop arriving.

## System architecture
```text
Red/orange object
      |
      v
ESP32-CAM (AI-Thinker)
- RGB565 camera frames
- HSV colour thresholding
- centroid / position error
- MJPEG stream over Wi-Fi
      |
UART: errX,errY,found,size
      |
      v
ESP32 DevKit V1
- browser gamepad
- manual / auto modes
- pan/tilt servo control
- L298N motor control
      |
  +---+---+
  |       |
Servos  DC motors
```

## Hardware
| Component | Role |
|---|---|
| ESP32-CAM AI-Thinker | Camera capture, colour detection and live stream |
| ESP32 DevKit V1 | Vehicle and web controller |
| L298N motor driver | Drives two DC motor channels |
| Two servo motors | Pan and tilt movement |
| DC motors and robot chassis | Vehicle movement |
| Regulated power supply | Power for boards, servos and motor driver |

Confirm exact motor, servo and power-supply ratings against the physical build before wiring.

## Repository structure
```text
.
├── README.md
├── LICENSE
├── .gitignore
├── firmware/
│   ├── camera/esp32_cam_tracking_stream.ino
│   └── controller/esp32_web_controller.ino
└── hardware/
    ├── pin-mapping.md
    └── wiring.md
```

## Software requirements
- Arduino IDE 2.x or compatible Arduino CLI setup
- ESP32 Arduino core
- Board target: **AI Thinker ESP32-CAM** for camera firmware
- Board target: **ESP32 Dev Module** for controller firmware
- `ESP32Servo` library for controller firmware
- Camera support provided by the ESP32 Arduino core

## Configuration and upload
1. Open `firmware/camera/esp32_cam_tracking_stream.ino`.
2. Set `AP_SSID` and replace `AP_PASS` with a unique Wi-Fi password of at least 8 characters.
3. Select AI Thinker ESP32-CAM and enable PSRAM where available.
4. Upload the camera sketch.
5. Open `firmware/controller/esp32_web_controller.ino`.
6. Set a separate SSID and password in its `AP_SSID` and `AP_PASS` constants.
7. Select ESP32 Dev Module, install ESP32Servo, and upload the controller sketch.
8. Connect the camera UART and common ground as described in [hardware/wiring.md](hardware/wiring.md).
9. Connect to the controller access point and open `http://192.168.4.1`.
10. To view the camera stream, connect to the camera access point and open the IP printed by the camera board at startup (normally `http://192.168.4.1` on that separate access point).

The two ESP32 boards create separate access points. The controller page and camera stream are accessed by connecting to the corresponding board's network.

## Controls
- D-pad: forward, reverse, left and right in manual mode
- AUTO: enable camera-based pan/tilt tracking and search routine
- MANUAL: return to manual control
- L1/R1: pan adjustment
- L2/R2: tilt adjustment
- Emergency stop / square: stop the drive motors

The laser output is intentionally held LOW in this public portfolio version.

## UART data format
The camera sends a newline-terminated CSV record at 115200 baud:
```text
errX,errY,found,size
```
- `errX`: horizontal offset from image centre (positive means right)
- `errY`: vertical offset from image centre (positive means below centre)
- `found`: 1 after consecutive-frame confirmation, otherwise 0
- `size`: number of sampled pixels passing the colour threshold

## Safety
- **Raise the driven wheels off the ground for initial motor tests.** The automatic search routine can command forward movement when no target is detected.
- Use a stable, current-limited supply suitable for motors and servos. Do not power motors directly from ESP32 GPIO.
- Join required grounds. Keep motor power wiring separate from sensitive signal wiring where practical.
- Check servo travel and mechanical clearances before fitting the pan/tilt assembly.
- The laser output is disabled in the published controller firmware. Do not reconnect or enable a laser for demonstrations; never direct laser light toward eyes, people, vehicles or aircraft.
- Use the emergency stop and disconnect motor power before changing wiring.

## Limitations
- Detection is based on colour thresholds and can be affected by lighting, reflections and background colours.
- No trained object-recognition model is used.
- Public-facing Wi-Fi credentials have been replaced with placeholders; configure your own before flashing.
- The source files have not been compiled or hardware-tested as part of this repository preparation.
- Tune HSV thresholds, motor direction and servo limits for the actual build.

## Future improvements
- Add a calibration workflow for HSV thresholds.
- Add a separate motor-enable interlock for autonomous movement.
- Add camera-stream status and controller connection diagnostics.
- Add demonstration videos and wiring photographs in a `media/` directory.

## Project relevance
This project is suitable as an interdisciplinary learning and demonstration project for **Electronics and Communication Engineering (ECE), Electrical and Electronics Engineering (EEE), and Robotics**. It brings together embedded controllers, serial communication, motor drivers, sensors/camera interfacing, control systems, power and wiring practices, and robotics programming.

## Author
**Narasimha Swamy**
