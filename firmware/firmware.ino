#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <AccelStepper.h>

#define LED 2

// ======================================================
// Пины
// ======================================================

#define BTN1 D0
#define POT_PIN A0

// Мотор 1: D1-D4
#define M1_IN1 D4
#define M1_IN2 D3
#define M1_IN3 D2
#define M1_IN4 D1

// Мотор 2: D5-D8
#define M2_IN1 D5
#define M2_IN2 D6
#define M2_IN3 D7
#define M2_IN4 D8

// ======================================================
// Wi-Fi
// ======================================================

const char* ssid = "your_ssid";
const char* password = "your_password";

// ======================================================
// MQTT
// ======================================================

const char* mqtt_server = "your_mqtt_server";
const int mqtt_port = 0;
const char* mqtt_user = "user";
const char* mqtt_password = "password";
const char* mqtt_client_id = "ESP8266_Dual_Motor_Client";

// MQTT топики
const char* TOPIC_STATUS = "esp/status";
const char* TOPIC_DEBUG  = "esp/debug";

const char* TOPIC_M1_SET     = "bedroom/blind-1/set";
const char* TOPIC_M1_PERCENT = "bedroom/blind-1/percent";

const char* TOPIC_M2_SET     = "bedroom/blind-2/set";
const char* TOPIC_M2_PERCENT = "bedroom/blind-2/percent";

WiFiClient espClient;
PubSubClient client(espClient);

// ======================================================
// Моторы 28BYJ-48 + ULN2003
// ======================================================

AccelStepper motor1(
  AccelStepper::HALF4WIRE,
  M1_IN1,
  M1_IN3,
  M1_IN2,
  M1_IN4
);

AccelStepper motor2(
  AccelStepper::HALF4WIRE,
  M2_IN1,
  M2_IN3,
  M2_IN2,
  M2_IN4
);

// ======================================================
// Настройки
// ======================================================

const float CALIBRATION_SPEED = 600.0;
const float MAX_SPEED = 1050.0;
const float ACCELERATION = 300.0;

// Нажатая кнопка = LOW
const unsigned long LONG_PRESS_TIME = 800;
const unsigned long DOUBLE_CLICK_TIME = 450;

// ======================================================
// Позиции моторов
// ======================================================

long m1MinPosition = 0;
long m1MaxPosition = 0;
bool m1Calibrated = false;

long m2MinPosition = 0;
long m2MaxPosition = 0;
bool m2Calibrated = false;

// ======================================================
// Калибровка потенциометра
// ======================================================

int potMinRaw = 0;
int potMaxRaw = 1023;
bool potCalibrated = false;

// ======================================================
// Таймеры
// ======================================================

unsigned long lastStatusPublish = 0;
const unsigned long STATUS_INTERVAL = 1000;

// ======================================================
// SETUP
// ======================================================

void setup() {
  pinMode(LED, OUTPUT);
  digitalWrite(LED, LOW);

  pinMode(BTN1, INPUT);

  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("====================================");
  Serial.println("ESP8266 DUAL 28BYJ-48 MQTT CONTROL");
  Serial.println("BTN D0: 1 click / 2 clicks / long press");
  Serial.println("WITH POT MIN/MAX CALIBRATION");
  Serial.println("====================================");

  motor1.setMaxSpeed(MAX_SPEED);
  motor1.setAcceleration(ACCELERATION);

  motor2.setMaxSpeed(MAX_SPEED);
  motor2.setAcceleration(ACCELERATION);

  connectWiFi();

  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(MQTTcallback);
  client.setBufferSize(512);

  reconnectMQTT();

  client.publish(TOPIC_STATUS, "start calibration");

  calibrateAll();

  client.publish(TOPIC_STATUS, "ready");

  Serial.println("Main loop started");
}

// ======================================================
// LOOP
// ======================================================

void loop() {
  if (!client.connected()) {
    reconnectMQTT();
  }

  client.loop();

  motor1.run();
  motor2.run();

  handleMainButton();

  unsigned long now = millis();

  if (now - lastStatusPublish >= STATUS_INTERVAL) {
    lastStatusPublish = now;

    publishMotor1Percent();
    publishMotor2Percent();
  }
}

// ======================================================
// Wi-Fi
// ======================================================

void connectWiFi() {
  Serial.print("Connecting to WiFi: ");
  Serial.println(ssid);

  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    yield();
  }

  Serial.println();
  Serial.println("WiFi connected");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
}

// ======================================================
// MQTT
// ======================================================

void reconnectMQTT() {
  while (!client.connected()) {
    Serial.print("Attempting MQTT connection... ");

    if (client.connect(mqtt_client_id, mqtt_user, mqtt_password)) {
      Serial.println("connected");

      client.subscribe(TOPIC_M1_SET);
      client.subscribe(TOPIC_M2_SET);

      client.publish(TOPIC_STATUS, "mqtt connected");
      client.publish(TOPIC_DEBUG, "subscribed to motor topics");

      Serial.println("Subscribed:");
      Serial.println(TOPIC_M1_SET);
      Serial.println(TOPIC_M2_SET);
    } else {
      Serial.print("failed, rc=");
      Serial.println(client.state());

      delay(3000);
      yield();
    }
  }
}

// ======================================================
// Общая калибровка
// ======================================================

void calibrateAll() {
  m1Calibrated = false;
  m2Calibrated = false;
  potCalibrated = false;

  Serial.println();
  Serial.println("========== CALIBRATION START ==========");
  client.publish(TOPIC_STATUS, "calibration started");

  calibrateMotor1Min();
  calibrateMotor2Min();
  calibratePotMin();

  calibrateMotor1Max();
  calibrateMotor2Max();
  calibratePotMax();

  m1Calibrated = true;
  m2Calibrated = true;
  potCalibrated = true;

  Serial.println();
  Serial.println("========== CALIBRATION DONE ==========");
  Serial.print("M1 min: ");
  Serial.print(m1MinPosition);
  Serial.print(" | M1 max: ");
  Serial.println(m1MaxPosition);

  Serial.print("M2 min: ");
  Serial.print(m2MinPosition);
  Serial.print(" | M2 max: ");
  Serial.println(m2MaxPosition);

  Serial.print("POT min raw: ");
  Serial.print(potMinRaw);
  Serial.print(" | POT max raw: ");
  Serial.println(potMaxRaw);

  String msg = "calibration done; potMin=" + String(potMinRaw) + "; potMax=" + String(potMaxRaw);
  client.publish(TOPIC_DEBUG, msg.c_str());
  client.publish(TOPIC_STATUS, "calibration done");

  delay(500);

  moveMotor1ToPercent(0);
  moveMotor2ToPercent(0);
}

// ======================================================
// Калибровка минимума мотора 1
// ======================================================

void calibrateMotor1Min() {
  Serial.println();
  Serial.println("========== MOTOR 1 MIN CALIBRATION ==========");
  Serial.println("Press BTN1 to start moving motor 1 to MIN");
  client.publish(TOPIC_STATUS, "motor1 min calibration");
  client.publish(TOPIC_DEBUG, "M1 MIN: press BTN1 to start moving");

  waitSimpleButtonClick();

  Serial.println("M1 moving to MIN. Press BTN1 when MIN reached");
  client.publish(TOPIC_DEBUG, "M1 moving to MIN, press BTN1 to save");

  motor1.setSpeed(-CALIBRATION_SPEED);

  while (!simpleButtonClicked()) {
    client.loop();
    motor1.runSpeed();
    motor2.run();
    yield();
  }

  motor1.setSpeed(0);
  motor1.setCurrentPosition(0);

  m1MinPosition = 0;

  Serial.println("M1 MIN saved as 0");
  client.publish(TOPIC_DEBUG, "M1 MIN saved as 0");

  delay(500);
}

// ======================================================
// Калибровка минимума мотора 2
// ======================================================

void calibrateMotor2Min() {
  Serial.println();
  Serial.println("========== MOTOR 2 MIN CALIBRATION ==========");
  Serial.println("Press BTN1 to start moving motor 2 to MIN");
  client.publish(TOPIC_STATUS, "motor2 min calibration");
  client.publish(TOPIC_DEBUG, "M2 MIN: press BTN1 to start moving");

  waitSimpleButtonClick();

  Serial.println("M2 moving to MIN. Press BTN1 when MIN reached");
  client.publish(TOPIC_DEBUG, "M2 moving to MIN, press BTN1 to save");

  motor2.setSpeed(-CALIBRATION_SPEED);

  while (!simpleButtonClicked()) {
    client.loop();
    motor1.run();
    motor2.runSpeed();
    yield();
  }

  motor2.setSpeed(0);
  motor2.setCurrentPosition(0);

  m2MinPosition = 0;

  Serial.println("M2 MIN saved as 0");
  client.publish(TOPIC_DEBUG, "M2 MIN saved as 0");

  delay(500);
}

// ======================================================
// Калибровка минимума потенциометра
// ======================================================

void calibratePotMin() {
  Serial.println();
  Serial.println("========== POTENTIOMETER MIN CALIBRATION ==========");
  Serial.println("Turn potentiometer to MIN position, then press BTN1");
  client.publish(TOPIC_STATUS, "pot min calibration");
  client.publish(TOPIC_DEBUG, "Turn POT to MIN, then press BTN1");

  waitSimpleButtonClick();

  delay(100);

  potMinRaw = analogRead(POT_PIN);

  Serial.print("POT MIN saved: ");
  Serial.println(potMinRaw);

  String msg = "POT MIN saved: " + String(potMinRaw);
  client.publish(TOPIC_DEBUG, msg.c_str());

  delay(500);
}

// ======================================================
// Калибровка максимума мотора 1
// ======================================================

void calibrateMotor1Max() {
  Serial.println();
  Serial.println("========== MOTOR 1 MAX CALIBRATION ==========");
  Serial.println("Press BTN1 to start moving motor 1 to MAX");
  client.publish(TOPIC_STATUS, "motor1 max calibration");
  client.publish(TOPIC_DEBUG, "M1 MAX: press BTN1 to start moving");

  waitSimpleButtonClick();

  Serial.println("M1 moving to MAX. Press BTN1 when MAX reached");
  client.publish(TOPIC_DEBUG, "M1 moving to MAX, press BTN1 to save");

  motor1.setSpeed(CALIBRATION_SPEED);

  while (!simpleButtonClicked()) {
    client.loop();
    motor1.runSpeed();
    motor2.run();
    yield();
  }

  motor1.setSpeed(0);

  m1MaxPosition = motor1.currentPosition();

  Serial.print("M1 MAX saved: ");
  Serial.println(m1MaxPosition);

  String msg = "M1 MAX saved: " + String(m1MaxPosition);
  client.publish(TOPIC_DEBUG, msg.c_str());

  delay(500);
}

// ======================================================
// Калибровка максимума мотора 2
// ======================================================

void calibrateMotor2Max() {
  Serial.println();
  Serial.println("========== MOTOR 2 MAX CALIBRATION ==========");
  Serial.println("Press BTN1 to start moving motor 2 to MAX");
  client.publish(TOPIC_STATUS, "motor2 max calibration");
  client.publish(TOPIC_DEBUG, "M2 MAX: press BTN1 to start moving");

  waitSimpleButtonClick();

  Serial.println("M2 moving to MAX. Press BTN1 when MAX reached");
  client.publish(TOPIC_DEBUG, "M2 moving to MAX, press BTN1 to save");

  motor2.setSpeed(CALIBRATION_SPEED);

  while (!simpleButtonClicked()) {
    client.loop();
    motor1.run();
    motor2.runSpeed();
    yield();
  }

  motor2.setSpeed(0);

  m2MaxPosition = motor2.currentPosition();

  Serial.print("M2 MAX saved: ");
  Serial.println(m2MaxPosition);

  String msg = "M2 MAX saved: " + String(m2MaxPosition);
  client.publish(TOPIC_DEBUG, msg.c_str());

  delay(500);
}

// ======================================================
// Калибровка максимума потенциометра
// ======================================================

void calibratePotMax() {
  Serial.println();
  Serial.println("========== POTENTIOMETER MAX CALIBRATION ==========");
  Serial.println("Turn potentiometer to MAX position, then press BTN1");
  client.publish(TOPIC_STATUS, "pot max calibration");
  client.publish(TOPIC_DEBUG, "Turn POT to MAX, then press BTN1");

  waitSimpleButtonClick();

  delay(100);

  potMaxRaw = analogRead(POT_PIN);

  Serial.print("POT MAX saved: ");
  Serial.println(potMaxRaw);

  String msg = "POT MAX saved: " + String(potMaxRaw);
  client.publish(TOPIC_DEBUG, msg.c_str());

  if (abs(potMaxRaw - potMinRaw) < 10) {
    Serial.println("WARNING: POT min and max are too close!");
    client.publish(TOPIC_DEBUG, "WARNING: POT min and max are too close");
  }

  delay(500);
}

// ======================================================
// Основная кнопка
// 1 клик     -> мотор 1
// 2 клика    -> мотор 2
// долгое     -> оба мотора
// ======================================================

void handleMainButton() {
  int action = readButtonAction();

  if (action == 0) {
    return;
  }

  int percent = readPotPercent();

  if (action == 1) {
    Serial.print("Single click: motor 1 -> ");
    Serial.print(percent);
    Serial.println("%");

    client.publish(TOPIC_STATUS, "single click: motor1");
    moveMotor1ToPercent(percent);
  }

  if (action == 2) {
    Serial.print("Double click: motor 2 -> ");
    Serial.print(percent);
    Serial.println("%");

    client.publish(TOPIC_STATUS, "double click: motor2");
    moveMotor2ToPercent(percent);
  }

  if (action == 3) {
    Serial.print("Long press: both motors -> ");
    Serial.print(percent);
    Serial.println("%");

    client.publish(TOPIC_STATUS, "long press: both motors");

    moveMotor1ToPercent(percent);
    moveMotor2ToPercent(percent);
  }
}

// Возвращает:
// 0 — ничего
// 1 — одно короткое нажатие
// 2 — два коротких нажатия
// 3 — долгое нажатие
int readButtonAction() {
  if (digitalRead(BTN1) == HIGH) {
    return 0;
  }

  delay(40);

  if (digitalRead(BTN1) == HIGH) {
    return 0;
  }

  unsigned long pressStart = millis();

  // Ждем отпускания первого нажатия
  while (digitalRead(BTN1) == LOW) {
    client.loop();

    motor1.run();
    motor2.run();

    yield();
  }

  unsigned long pressTime = millis() - pressStart;

  delay(50);

  // Долгое нажатие
  if (pressTime >= LONG_PRESS_TIME) {
    return 3;
  }

  // Если было короткое нажатие — ждем возможный второй клик
  unsigned long waitStart = millis();

  while (millis() - waitStart < DOUBLE_CLICK_TIME) {
    client.loop();

    motor1.run();
    motor2.run();

    yield();

    if (digitalRead(BTN1) == LOW) {
      delay(40);

      if (digitalRead(BTN1) == LOW) {
        while (digitalRead(BTN1) == LOW) {
          client.loop();

          motor1.run();
          motor2.run();

          yield();
        }

        delay(50);
        return 2;
      }
    }
  }

  return 1;
}

// ======================================================
// Простое нажатие для калибровки
// ======================================================

bool simpleButtonClicked() {
  static bool wasPressed = false;

  bool isPressed = digitalRead(BTN1) == LOW;

  if (isPressed && !wasPressed) {
    delay(50);

    if (digitalRead(BTN1) == LOW) {
      wasPressed = true;

      Serial.println("BTN1 CLICK");

      while (digitalRead(BTN1) == LOW) {
        client.loop();

        motor1.run();
        motor2.run();

        yield();
      }

      delay(50);
      return true;
    }
  }

  if (!isPressed) {
    wasPressed = false;
  }

  return false;
}

void waitSimpleButtonClick() {
  Serial.println("Waiting for BTN1 click...");

  while (!simpleButtonClicked()) {
    client.loop();

    motor1.run();
    motor2.run();

    yield();
  }

  Serial.println("BTN1 detected");
}

// ======================================================
// Управление мотором 1
// ======================================================

void moveMotor1ToPercent(int percent) {
  if (!m1Calibrated) {
    Serial.println("M1 not calibrated");
    client.publish(TOPIC_DEBUG, "M1 not calibrated");
    return;
  }

  percent = constrain(percent, 0, 100);

  long target = map(percent, 0, 100, m1MinPosition, m1MaxPosition);

  Serial.print("M1 move to ");
  Serial.print(percent);
  Serial.print("%, target: ");
  Serial.println(target);

  String msg = "M1 moving to " + String(percent) + "%";
  client.publish(TOPIC_STATUS, msg.c_str());

  motor1.moveTo(target);
}

int getMotor1Percent() {
  if (!m1Calibrated || m1MaxPosition == m1MinPosition) {
    return 0;
  }

  long current = motor1.currentPosition();
  current = constrain(current, m1MinPosition, m1MaxPosition);

  int percent = map(current, m1MinPosition, m1MaxPosition, 0, 100);
  return constrain(percent, 0, 100);
}

void publishMotor1Percent() {
  if (!m1Calibrated) return;

  int percent = getMotor1Percent();

  char buffer[8];
  snprintf(buffer, sizeof(buffer), "%d", percent);

  client.publish(TOPIC_M1_PERCENT, buffer);
}

// ======================================================
// Управление мотором 2
// ======================================================

void moveMotor2ToPercent(int percent) {
  if (!m2Calibrated) {
    Serial.println("M2 not calibrated");
    client.publish(TOPIC_DEBUG, "M2 not calibrated");
    return;
  }

  percent = constrain(percent, 0, 100);

  long target = map(percent, 0, 100, m2MinPosition, m2MaxPosition);

  Serial.print("M2 move to ");
  Serial.print(percent);
  Serial.print("%, target: ");
  Serial.println(target);

  String msg = "M2 moving to " + String(percent) + "%";
  client.publish(TOPIC_STATUS, msg.c_str());

  motor2.moveTo(target);
}

int getMotor2Percent() {
  if (!m2Calibrated || m2MaxPosition == m2MinPosition) {
    return 0;
  }

  long current = motor2.currentPosition();
  current = constrain(current, m2MinPosition, m2MaxPosition);

  int percent = map(current, m2MinPosition, m2MaxPosition, 0, 100);
  return constrain(percent, 0, 100);
}

void publishMotor2Percent() {
  if (!m2Calibrated) return;

  int percent = getMotor2Percent();

  char buffer[8];
  snprintf(buffer, sizeof(buffer), "%d", percent);

  client.publish(TOPIC_M2_PERCENT, buffer);
}

// ======================================================
// Потенциометр
// ======================================================

int readPotPercent() {
  int raw = analogRead(POT_PIN);

  int percent;

  if (!potCalibrated || abs(potMaxRaw - potMinRaw) < 10) {
    percent = map(raw, 0, 1023, 0, 100);
  } else {
    percent = map(raw, potMinRaw, potMaxRaw, 0, 100);
  }

  percent = constrain(percent, 0, 100);

  Serial.print("Pot raw: ");
  Serial.print(raw);
  Serial.print(" | potMin: ");
  Serial.print(potMinRaw);
  Serial.print(" | potMax: ");
  Serial.print(potMaxRaw);
  Serial.print(" | percent: ");
  Serial.println(percent);

  return percent;
}

// ======================================================
// MQTT callback
// ======================================================

void MQTTcallback(char* topic, byte* payload, unsigned int length) {
  Serial.println();
  Serial.println("====== MQTT MESSAGE RECEIVED ======");
  Serial.print("Topic: ");
  Serial.println(topic);

  String message = "";

  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  message.trim();

  Serial.print("Message: ");
  Serial.println(message);

  int percent = message.toInt();
  percent = constrain(percent, 0, 100);

  String topicStr = String(topic);

  if (topicStr == TOPIC_M1_SET) {
    Serial.print("MQTT motor1 -> ");
    Serial.print(percent);
    Serial.println("%");

    moveMotor1ToPercent(percent);
  }

  if (topicStr == TOPIC_M2_SET) {
    Serial.print("MQTT motor2 -> ");
    Serial.print(percent);
    Serial.println("%");

    moveMotor2ToPercent(percent);
  }
}