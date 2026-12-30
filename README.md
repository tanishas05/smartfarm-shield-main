# SmartFarm Shield

**An IoT-based livestock monitoring and farm automation prototype built with ESP32, React, and Firebase.**

SmartFarm Shield brings essential farm-monitoring features into a single dashboard. The web application displays animal records, sensor readings, device states, alerts, and activity history. An ESP32 firmware project provides the hardware-side sensing and actuator control, with Firebase Realtime Database used to exchange telemetry and control commands.

## Features

- **Automated Feeding:** Monitors food availability using an ultrasonic sensor and controls a servo-operated feeder.
- **Water Monitoring and Pump Control:** Reads an analog water-level sensor and supports pump automation and manual commands.
- **Smart Lighting:** Uses an LDR reading to automate lighting based on ambient brightness.
- **Safety Monitoring:** Uses IR-based intrusion detection and a flame sensor, with buzzer alerts.
- **RFID Scanning:** Reads RFID card/tag UIDs and applies the authorization logic configured in the firmware.
- **Farm Dashboard:** Provides overview information, feeding and water controls, environmental/safety monitoring, animal records, and activity history.
- **Cloud Communication:** Uses Firebase Realtime Database for device telemetry, command requests, animal records, and historical readings.
- **Manual Controls:** Allows supported device actions to be requested from the dashboard.

## Technology Stack

| Layer | Technologies |
|---|---|
| Web Application | React, JavaScript, Vite, Tailwind CSS |
| Charts and Icons | Recharts, Lucide React |
| Backend Services | Firebase Authentication, Firebase Realtime Database |
| Firmware | ESP32, Arduino IDE, C++ |
| Hardware Interfaces | Ultrasonic Sensor, Analog Water-Level Sensor, LDR, IR Sensor, Flame Sensor, Servo Motor, Relay, Buzzer, RC522 RFID Reader |

## System Architecture

```text
Sensors and Actuators
        |
        v
   ESP32 Firmware
        |
        | Sensor Telemetry / Device States
        | Pending Control Commands
        v
 Firebase Realtime Database
        ^
        | Readings, Records, Alerts, Command Requests
        |
  React Web Dashboard
```

The ESP32 publishes device information under the configured device telemetry path and checks the command queue for supported actions. The dashboard reads Firebase data and creates command requests for the device.

Refer to `INTEGRATION.md` for setup details, database expectations, and hardware precautions.

## Getting Started

### 1. Prerequisites

- Node.js and npm
- A Firebase project with Realtime Database enabled
- An ESP32 development board
- Arduino IDE with ESP32 board support

### 2. Run the Web Dashboard

Clone the repository:

```bash
git clone https://github.com/tanishas05/smartfarm-shield-main
cd smartfarm-shield-main
```

Install dependencies:

```bash
npm ci
```

Create a local environment file:

```bash
cp .env.example .env
```

Add the Firebase web-app configuration values to `.env`.

Start the development server:

```bash
npm run dev
```

Open the local URL printed by Vite in your terminal.

### 3. Configure the ESP32 Firmware

1. Open `firmware/SmartFarmShield/SmartFarmShield.ino` in Arduino IDE.
2. Install the required libraries, including ESP32Servo, MFRC522, FirebaseClient, and ArduinoJson.
3. Install Blynk only if enabling the optional Blynk integration.
4. Configure Wi-Fi and Firebase device settings in `firmware/SmartFarmShield/CloudConfig.h`.
5. Configure Firebase Authentication and Realtime Database access.
6. Upload and test the firmware while following the hardware safety precautions.

## Hardware and Safety Notes

- Calibrate water-level and light thresholds according to the sensors and installation.
- The HC-SR04 ultrasonic sensor's ECHO signal must be reduced to a safe 3.3 V level before connecting it to an ESP32 GPIO.
- Power servos and pumps using suitable external power supplies.
- Maintain a common ground with the ESP32 where required.
- The RC522 RFID reader must be powered at 3.3 V.
- Test relays, pumps, servos, and other actuators carefully before operating them with food, water, or animals present.
- RFID UID checking is not secure identity authentication and should not be the sole security mechanism in a real deployment.

## Project Structure

```text
smartfarm-shield/
├── firmware/
│   └── SmartFarmShield/
│       ├── CloudConfig.h
│       └── SmartFarmShield.ino
├── public/
├── src/
│   ├── assets/
│   ├── components/
│   ├── data/
│   ├── pages/
│   ├── App.jsx
│   ├── App.css
│   ├── firebase.js
│   └── main.jsx
├── .env.example
├── INTEGRATION.md
├── package.json
└── README.md
```

## Available Scripts

```bash
npm run dev      # Start the Vite development server
npm run build    # Create a production build
npm run preview  # Preview the production build locally
npm run lint     # Run ESLint
```


## Contributors

Built as a collaborative smart-farming and IoT project with Tavleen Kaur, Urvi Dixit and Devanshi.
