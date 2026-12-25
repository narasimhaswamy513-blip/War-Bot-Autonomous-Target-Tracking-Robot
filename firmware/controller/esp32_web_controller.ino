/*
  TurretCar_WebServer.ino
  Board: ESP32 DevKit V1

  No Dabble / no BLE.
  ESP32 creates its own Wi-Fi AP and hosts a mobile/desktop gamepad.

  Wi-Fi:
    SSID: TurretCar
    Password: configure AP_PASS before flashing

  Open:
    http://192.168.4.1

  Controls:
    D-pad      = vehicle Forward / Back / Left / Right
    TRIANGLE   = AUTO mode
    X          = MANUAL mode
    CIRCLE     = Laser ON/OFF
    SQUARE     = Emergency stop
    L1 / R1    = Pan left / right
    L2 / R2    = Tilt up / down
    STOP       = immediate motor + laser stop

  Camera UART:
    ESP32-CAM GPIO14 TX2 -> Controller GPIO16 RX2
    ESP32-CAM GPIO13 RX2 <- Controller GPIO17 TX2 (optional)
    GND -> GND
*/

#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>

// ================= Wi-Fi =================
const char* AP_SSID = "TurretCar";
const char* AP_PASS = "CHANGE_ME_CONTROLLER_AP_PASSWORD";

WebServer server(80);

// ================= PINS ==================
const uint8_t PAN_PIN   = 13;
const uint8_t TILT_PIN  = 18;
const uint8_t LASER_PIN = 5;

const uint8_t LINK_RX = 16;
const uint8_t LINK_TX = 17;

// L298N
const uint8_t IN1 = 25;
const uint8_t IN2 = 26;
const uint8_t IN3 = 27;
const uint8_t IN4 = 14;
const uint8_t ENA = 33;
const uint8_t ENB = 32;

// ================ TUNING =================
#define SPEED_FULL 220
#define SPEED_SLOW 150

// PAN = bottom rotation, TILT = top servo.
const float KP_PAN    = 0.016f;
const float KP_TILT   = 0.04f;
const int   DEADBAND  = 5;
const float MAX_STEP_PAN  = 1.0f;
const float MAX_STEP_TILT = 3.0f;

const float PAN_STEP_MANUAL  = 1.0f;
const float TILT_STEP_MANUAL = 3.0f;

const int PAN_MIN = 0, PAN_MAX = 180;
const int TILT_MIN = 0, TILT_MAX = 150;

const unsigned long LOST_TIMEOUT_MS = 800;

// ---- AUTO-mode driving (search) ----
const int AUTO_SPEED_STRAIGHT = 130;  // forward speed while searching

// ================= STATE =================
Servo panServo, tiltServo;

float panAngle = 90.0f;
float tiltAngle = 90.0f;

bool autoMode = false;
bool laserOn = false;

unsigned long lastSeenMs = 0;
int sweepDirection = 1;
unsigned long lastSweepMs = 0;
const unsigned long SWEEP_INTERVAL_MS = 55;

String uartLine;

// Web control watchdog: if browser stops sending commands, stop car.
unsigned long lastWebCommandMs = 0;
const unsigned long WEB_TIMEOUT_MS = 700;

// Current vehicle command from web
enum DriveCmd { DRIVE_STOP, DRIVE_FORWARD, DRIVE_BACK, DRIVE_LEFT, DRIVE_RIGHT };
DriveCmd driveCmd = DRIVE_STOP;

// ============== MOTOR CONTROL =============
void carForward(int spd = SPEED_FULL) {
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  analogWrite(ENA, spd);
  analogWrite(ENB, spd);
}

void carBackward(int spd = SPEED_FULL) {
  digitalWrite(IN1, LOW); digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW); digitalWrite(IN4, HIGH);
  analogWrite(ENA, spd);
  analogWrite(ENB, spd);
}

// Bodies swapped so DRIVE_LEFT / DRIVE_RIGHT match the D-pad on this chassis.
void carTurnLeft(int spd = SPEED_SLOW) {
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, HIGH);
  analogWrite(ENA, spd);
  analogWrite(ENB, spd);
}

void carTurnRight(int spd = SPEED_SLOW) {
  digitalWrite(IN1, LOW); digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  analogWrite(ENA, spd);
  analogWrite(ENB, spd);
}

void carStop() {
  digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
}

void applyDrive() {
  switch (driveCmd) {
    case DRIVE_FORWARD: carForward(); break;
    case DRIVE_BACK:    carBackward(); break;
    case DRIVE_LEFT:    carTurnLeft(); break;
    case DRIVE_RIGHT:   carTurnRight(); break;
    default:            carStop(); break;
  }
}

// ============== CAMERA TRACKING ===========
// Camera sends: errX,errY,found,size
void processTrackingLine(const String &line) {
  int c1 = line.indexOf(',');
  int c2 = line.indexOf(',', c1 + 1);
  int c3 = line.indexOf(',', c2 + 1);
  if (c1 < 0 || c2 < 0) return;

  int ex = line.substring(0, c1).toInt();
  int ey = line.substring(c1 + 1, c2).toInt();
  int found = (c3 > 0) ? line.substring(c2 + 1, c3).toInt()
                       : line.substring(c2 + 1).toInt();
  int size = (c3 > 0) ? line.substring(c3 + 1).toInt() : 0;

  if (!autoMode) return;

  static unsigned long lastDebug = 0;
  if (millis() - lastDebug > 400) {
    lastDebug = millis();
    Serial.printf("ex=%d ey=%d found=%d size=%d\n", ex, ey, found, size);
  }

  if (found) {
    lastSeenMs = millis();

    // Object detected -> vehicle stops immediately and stays stopped.
    driveCmd = DRIVE_STOP;
    carStop();

    // Pan/tilt keep tracking the object.
    if (abs(ex) > DEADBAND) {
      panAngle += constrain(ex * KP_PAN, -MAX_STEP_PAN, MAX_STEP_PAN);
    }
    if (abs(ey) > DEADBAND) {
      tiltAngle += constrain(ey * KP_TILT, -MAX_STEP_TILT, MAX_STEP_TILT);
    }
    panAngle = constrain(panAngle, PAN_MIN, PAN_MAX);
    tiltAngle = constrain(tiltAngle, TILT_MIN, TILT_MAX);
    panServo.write((int)panAngle);
    tiltServo.write((int)tiltAngle);
  }
}

// ============== WEB PAGE ==================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>TurretCar Control</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;width:100%;height:100%;overflow:hidden;font-family:'Segoe UI',Arial,sans-serif;
 background:radial-gradient(ellipse at 50% 0%,#22252d 0%,#0a0b0f 72%);color:#fff}
body{display:flex;touch-action:none;align-items:center;justify-content:center}
.btn{border:0;color:#fff;touch-action:none;user-select:none;cursor:pointer;font-weight:800}

/* ============ CONTROLLER SHELL ============ */
#pad{position:relative;width:min(1100px,97vw);padding:32px 44px 42px;
 background:linear-gradient(155deg,#3f434d 0%,#25272f 55%,#191b21 100%);
 border-radius:46px 46px 120px 120px/46px 46px 170px 170px;
 box-shadow:0 40px 80px -20px rgba(0,0,0,.7),inset 0 2px 1px rgba(255,255,255,.10),inset 0 -30px 60px rgba(0,0,0,.35);}
#pad:before{content:'';position:absolute;left:6%;right:6%;top:8px;height:36%;
 background:linear-gradient(180deg,rgba(255,255,255,.09),rgba(255,255,255,0) 85%);
 border-radius:40px 40px 100px 100px/40px 40px 100px 100px;pointer-events:none}

.led{position:absolute;left:50%;top:12px;transform:translateX(-50%);width:64px;height:6px;
 border-radius:4px;background:#2f80ff;box-shadow:0 0 14px 3px rgba(47,128,255,.8);transition:.25s}
.led.auto{background:#ff9c2f;box-shadow:0 0 14px 3px rgba(255,156,47,.8)}
.led.off{background:#ff3b3b;box-shadow:0 0 14px 3px rgba(255,59,59,.8)}

.top{display:flex;align-items:center;justify-content:space-between;margin-bottom:10px;padding:0 4px}
.logo{font-size:19px;font-weight:800;letter-spacing:2px;color:#e9ebef;white-space:nowrap}
.logo span{opacity:.4}
.status{font-size:11px;font-weight:700;letter-spacing:1px;padding:6px 13px;border-radius:20px;
 background:#12141a;color:#59e08a;border:1px solid #2a2e38}

.pad{display:flex;align-items:center;justify-content:space-between;gap:8px;min-height:0}
.side{width:33%;display:flex;align-items:center;justify-content:center}
.center{width:30%;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:9px}

/* ============ D-PAD (real cross) ============ */
.dpad{width:min(220px,88%);aspect-ratio:1;position:relative;filter:drop-shadow(0 10px 14px rgba(0,0,0,.55))}
.dpad-shape{position:absolute;inset:0;background:linear-gradient(155deg,#31343d,#1a1c22 70%);
 clip-path:polygon(35% 0%,65% 0%,65% 35%,100% 35%,100% 65%,65% 65%,65% 100%,35% 100%,35% 65%,0% 65%,0% 35%,35% 35%);
 box-shadow:inset 0 2px 3px rgba(255,255,255,.14),inset 0 -8px 12px rgba(0,0,0,.6)}
.dbtn{position:absolute;width:35%;height:35%;background:transparent;display:flex;align-items:center;
 justify-content:center;font-size:24px;color:#9296a3}
.dbtn:active{color:#fff;text-shadow:0 0 6px rgba(255,255,255,.6)}
.dbtn.up{left:32.5%;top:2%}.dbtn.down{left:32.5%;bottom:2%}
.dbtn.left{left:2%;top:32.5%}.dbtn.right{right:2%;top:32.5%}
.dpad-hub{position:absolute;left:35%;top:35%;width:30%;height:30%;border-radius:50%;pointer-events:none;
 background:radial-gradient(circle at 35% 30%,#3c3f49,#15161b 75%);
 box-shadow:inset 0 2px 3px rgba(255,255,255,.12),inset 0 -3px 6px rgba(0,0,0,.6)}

/* ============ FACE BUTTONS ============ */
.action{width:min(210px,86%);aspect-ratio:1;position:relative;filter:drop-shadow(0 10px 14px rgba(0,0,0,.55))}
.round{position:absolute;width:33%;height:33%;border-radius:50%;
 background:radial-gradient(circle at 35% 28%,#3e414c,#181a20 78%);
 border:1px solid #42454f;
 box-shadow:inset 0 2px 3px rgba(255,255,255,.18),inset 0 -6px 9px rgba(0,0,0,.55),0 4px 0 rgba(0,0,0,.35);
 font-size:21px;display:flex;align-items:center;justify-content:center}
.round:active{transform:translateY(3px);
 box-shadow:inset 0 2px 3px rgba(255,255,255,.18),inset 0 -3px 6px rgba(0,0,0,.55)}
.tri{left:33.5%;top:1%}.cir{right:1%;top:33.5%}.cross{left:33.5%;bottom:1%}.sq{left:1%;top:33.5%}
.tri{color:#4ee8a4;text-shadow:0 0 9px rgba(78,232,164,.65)}
.cir{color:#ff6b81;text-shadow:0 0 9px rgba(255,107,129,.65)}
.cross{color:#5fa8ff;text-shadow:0 0 9px rgba(95,168,255,.65)}
.sq{color:#c98bff;text-shadow:0 0 9px rgba(201,139,255,.65)}

/* ============ SHOULDER BUTTONS ============ */
.shoulders{width:min(300px,100%);display:flex;justify-content:space-between;gap:10px}
.shoulder{flex:1;height:44px;color:#c9ccd5;font-size:11.5px;font-weight:700;letter-spacing:.4px;
 background:linear-gradient(180deg,#3c3f49,#232530);
 clip-path:polygon(14% 0%,86% 0%,100% 100%,0% 100%);
 box-shadow:inset 0 2px 2px rgba(255,255,255,.13),inset 0 -4px 6px rgba(0,0,0,.5);border:0}
.shoulder:active{background:linear-gradient(180deg,#2a2c34,#181a20);color:#fff}

/* ============ STOP / MODE ============ */
.stop{width:100%;height:46px;border-radius:14px;border:0;
 background:linear-gradient(180deg,#c9303f,#8f1727);color:#fff;font-weight:900;font-size:13.5px;
 letter-spacing:.4px;box-shadow:0 5px 0 #5c0e18,inset 0 1px 1px rgba(255,255,255,.3)}
.stop:active{box-shadow:0 2px 0 #5c0e18;transform:translateY(3px)}
.mode{width:100%;display:flex;gap:8px}
.mode button{flex:1;height:36px;border-radius:19px;border:1px solid #34373f;background:#181a20;
 color:#8b8f9b;font-weight:800;font-size:11.5px;letter-spacing:.4px}
.mode .active{color:#0d0e11;background:linear-gradient(180deg,#7ff0ac,#43c47a);
 border-color:transparent;box-shadow:0 0 12px rgba(90,230,150,.5)}
.hint{text-align:center;font-size:10px;color:#5c616e;line-height:1.5}

@media(max-width:760px){
 #pad{padding:20px 14px 28px;border-radius:32px 32px 70px 70px/32px 32px 90px 90px}
 .shoulders,.stop,.mode,.hint{display:none}
 .side{width:38%}.center{width:22%}
 .round{font-size:17px}.dbtn{font-size:19px}
}
</style>
</head>
<body>
<div id="pad">
 <div class="led" id="led"></div>
 <div class="top">
  <div class="logo">&#9889; TURRET<span>CAR</span></div>
  <div id="status" class="status">CONNECTED</div>
 </div>
 <div class="pad">

  <div class="side">
   <div class="dpad">
    <div class="dpad-shape"></div>
    <button class="btn dbtn up" data-cmd="forward">&#9650;</button>
    <button class="btn dbtn down" data-cmd="back">&#9660;</button>
    <button class="btn dbtn left" data-cmd="left">&#9664;</button>
    <button class="btn dbtn right" data-cmd="right">&#9654;</button>
    <div class="dpad-hub"></div>
   </div>
  </div>

  <div class="center">
   <div class="shoulders">
    <button class="btn shoulder" data-hold="panL">L1 PAN &#9664;</button>
    <button class="btn shoulder" data-hold="panR">R1 PAN &#9654;</button>
   </div>
   <div class="shoulders">
    <button class="btn shoulder" data-hold="tiltU">L2 TILT &#9650;</button>
    <button class="btn shoulder" data-hold="tiltD">R2 TILT &#9660;</button>
   </div>
   <button class="btn stop" id="stop">&#9632; EMERGENCY STOP</button>
   <div class="mode">
    <button id="auto">AUTO</button><button id="manual" class="active">MANUAL</button>
   </div>
   <div class="hint">D-PAD DRIVE &middot; L1/R1 PAN &middot; L2/R2 TILT<br>&#9651; AUTO &middot; &#10005; MANUAL &middot; &#9633; STOP</div>
  </div>

  <div class="side">
   <div class="action">
    <button class="btn round tri" data-cmd="auto">&#9651;</button>
    <button class="btn round cross" data-cmd="manual">&#10005;</button>
    <button class="btn round sq" data-cmd="stop">&#9633;</button>
   </div>
  </div>

 </div>
</div>
<script>
let timer=null;

function setLed(state){
 const led=document.getElementById('led');
 led.className='led'+(state==='auto'?' auto':state==='off'?' off':'');
}
function send(c){
 fetch('/cmd?c='+encodeURIComponent(c),{method:'GET',cache:'no-store'})
  .catch(()=>{document.getElementById('status').textContent='OFFLINE';setLed('off');});
}
function hold(c){
 clearInterval(timer); send(c);
 timer=setInterval(()=>send(c),120);
}
function release(){
 clearInterval(timer); timer=null; send('stop');
}
function bind(el){
 el.addEventListener('pointerdown',e=>{e.preventDefault(); hold(el.dataset.cmd || el.dataset.hold)});
 el.addEventListener('pointerup',e=>{e.preventDefault();release()});
 el.addEventListener('pointercancel',release);
 el.addEventListener('pointerleave',e=>{if(e.buttons) release()});
}
document.querySelectorAll('[data-cmd],[data-hold]').forEach(bind);

document.getElementById('stop').onclick=()=>{release(); send('stop'); document.getElementById('status').textContent='STOPPED'; setLed('off');};
document.getElementById('auto').onclick=()=>{send('auto'); document.getElementById('auto').classList.add('active');document.getElementById('manual').classList.remove('active');document.getElementById('status').textContent='AUTO'; setLed('auto');};
document.getElementById('manual').onclick=()=>{send('manual'); document.getElementById('manual').classList.add('active');document.getElementById('auto').classList.remove('active');document.getElementById('status').textContent='MANUAL'; setLed('ok');};

window.addEventListener('blur',release);
document.addEventListener('visibilitychange',()=>{if(document.hidden)release()});
</script>
</body>
</html>
)rawliteral";

// ============== WEB HANDLERS ===============
void sendStop() {
  driveCmd = DRIVE_STOP;
  carStop();
  laserOn = false;
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleCmd() {
  if (!server.hasArg("c")) {
    server.send(400, "text/plain", "missing command");
    return;
  }

  String c = server.arg("c");
  lastWebCommandMs = millis();

  if (c == "forward") {
    if (!autoMode) { driveCmd = DRIVE_FORWARD; applyDrive(); }
  } else if (c == "back") {
    if (!autoMode) { driveCmd = DRIVE_BACK; applyDrive(); }
  } else if (c == "left") {
    if (!autoMode) { driveCmd = DRIVE_LEFT; applyDrive(); }
  } else if (c == "right") {
    if (!autoMode) { driveCmd = DRIVE_RIGHT; applyDrive(); }
  } else if (c == "stop") {
    driveCmd = DRIVE_STOP;
    carStop();
    laserOn = false;
  } else if (c == "auto") {
    autoMode = true;
    driveCmd = DRIVE_STOP;
    carStop();
    lastSeenMs = 0;
  } else if (c == "manual") {
    autoMode = false;
    driveCmd = DRIVE_STOP;
    carStop();
  } else if (c == "laser") {
    laserOn = false; // laser output intentionally disabled in this public version
  } else if (c == "panL") {
    if (!autoMode) {
      panAngle = constrain(panAngle + PAN_STEP_MANUAL, PAN_MIN, PAN_MAX);
      panServo.write((int)panAngle);
    }
  } else if (c == "panR") {
    if (!autoMode) {
      panAngle = constrain(panAngle - PAN_STEP_MANUAL, PAN_MIN, PAN_MAX);
      panServo.write((int)panAngle);
    }
  } else if (c == "tiltU") {
    if (!autoMode) {
      tiltAngle = constrain(tiltAngle - TILT_STEP_MANUAL, TILT_MIN, TILT_MAX);
      tiltServo.write((int)tiltAngle);
    }
  } else if (c == "tiltD") {
    if (!autoMode) {
      tiltAngle = constrain(tiltAngle + TILT_STEP_MANUAL, TILT_MIN, TILT_MAX);
      tiltServo.write((int)tiltAngle);
    }
  }

  digitalWrite(LASER_PIN, LOW); // safety: laser output disabled
  server.send(200, "text/plain", "OK");
}

// ============== SETUP =====================
void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, LINK_RX, LINK_TX);

  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);
  pinMode(ENA, OUTPUT); pinMode(ENB, OUTPUT);
  carStop();

  pinMode(LASER_PIN, OUTPUT);
  digitalWrite(LASER_PIN, LOW);

  panServo.attach(PAN_PIN);
  tiltServo.attach(TILT_PIN);
  panServo.write((int)panAngle);
  tiltServo.write((int)tiltAngle);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/cmd", HTTP_GET, handleCmd);
  server.begin();

  lastWebCommandMs = millis();

  Serial.println();
  Serial.println("=================================");
  Serial.println(" TURRETCAR WEB CONTROLLER READY");
  Serial.println("=================================");
  Serial.print("Wi-Fi SSID : "); Serial.println(AP_SSID);
  Serial.print("Password   : "); Serial.println(AP_PASS);
  Serial.print("Open       : http://"); Serial.println(WiFi.softAPIP());
}

// ============== LOOP =======================
void loop() {
  server.handleClient();

  // Read camera tracking UART continuously.
  while (Serial2.available()) {
    char c = Serial2.read();

    if (c == '\n') {
      if (uartLine.length() > 0) processTrackingLine(uartLine);
      uartLine = "";
    } else if (c != '\r') {
      if (uartLine.length() < 60) uartLine += c;
      else uartLine = "";
    }
  }

  // Web watchdog: browser must keep refreshing held movement.
  if (!autoMode && driveCmd != DRIVE_STOP &&
      millis() - lastWebCommandMs > WEB_TIMEOUT_MS) {
    driveCmd = DRIVE_STOP;
    carStop();
  }

  // AUTO search when target is lost: drive forward slowly while pan sweeps.
  // When the object is found, processTrackingLine() stops the car.
  if (autoMode) {
    if (millis() - lastSeenMs > LOST_TIMEOUT_MS) {
      laserOn = false;
      driveCmd = DRIVE_FORWARD;
      carForward(AUTO_SPEED_STRAIGHT);

      if (millis() - lastSweepMs > SWEEP_INTERVAL_MS) {
        lastSweepMs = millis();
        panAngle += sweepDirection * 1;

        if (panAngle >= PAN_MAX) {
          panAngle = PAN_MAX;
          sweepDirection = -1;
        } else if (panAngle <= PAN_MIN) {
          panAngle = PAN_MIN;
          sweepDirection = 1;
        }

        panServo.write((int)panAngle);
      }
    }
  }

  digitalWrite(LASER_PIN, LOW); // safety: laser output disabled
}