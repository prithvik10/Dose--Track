#define BLYNK_TEMPLATE_ID   "TMPL3oUM5JZLx"
#define BLYNK_TEMPLATE_NAME "Smart Medication Reminder system"
#define BLYNK_AUTH_TOKEN    "FDa4nMwBfD_sbQJ6egtXwdHU2zpl2H0k"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include "RTClib.h"
#include <ESP32Servo.h>

char ssid[] = "Naimisha Shree M N";
char pass[] = "Na@270906";

RTC_DS3231 rtc;
Servo servoA, servoB, servoC;

// ── Pins ──────────────────────────────────────────────────────
#define BUTTON_A  14
#define BUTTON_B  12
#define BUTTON_C  26
#define BUZZER    18
#define SERVO_A   13
#define SERVO_B   27
#define SERVO_C   25

// ── Pill Slot ─────────────────────────────────────────────────
struct PillSlot {
  const char* name;
  uint8_t  alarmHour   = 0;
  uint8_t  alarmMinute = 0;
  bool     scheduled   = false;
  bool     alertActive = false;
  bool     missedSent  = false;
  bool     takenToday  = false;
  unsigned long alertStart = 0;
  int      vHour, vMin, vStatus;
  const char* evReminder;
  const char* evTaken;
  const char* evMissed;
};

PillSlot pills[3] = {
  { "A", 0,0,false,false,false,false,0, 0,1,6, "pill_a_reminder","pill_a_taken","pill_a_missed" },
  { "B", 0,0,false,false,false,false,0, 2,3,7, "pill_b_reminder","pill_b_taken","pill_b_missed" },
  { "C", 0,0,false,false,false,false,0, 4,5,8, "pill_c_reminder","pill_c_taken","pill_c_missed" }
};

Servo* servos[3]  = { &servoA, &servoB, &servoC };
int    buttons[3] = { BUTTON_A, BUTTON_B, BUTTON_C };

#define MISSED_WINDOW_MS  30000UL
#define RETRY_DELAY_MS    60000UL

int lastDay = -1;  // will be seeded in setup()

// ── Blynk Virtual Pin Handlers ────────────────────────────────
BLYNK_WRITE(V0) { pills[0].alarmHour   = param.asInt(); pills[0].scheduled = true; Serial.printf("Pill A Hour: %d\n", pills[0].alarmHour); }
BLYNK_WRITE(V1) { pills[0].alarmMinute = param.asInt(); Serial.printf("Pill A Min: %d\n",  pills[0].alarmMinute); }
BLYNK_WRITE(V2) { pills[1].alarmHour   = param.asInt(); pills[1].scheduled = true; Serial.printf("Pill B Hour: %d\n", pills[1].alarmHour); }
BLYNK_WRITE(V3) { pills[1].alarmMinute = param.asInt(); Serial.printf("Pill B Min: %d\n",  pills[1].alarmMinute); }
BLYNK_WRITE(V4) { pills[2].alarmHour   = param.asInt(); pills[2].scheduled = true; Serial.printf("Pill C Hour: %d\n", pills[2].alarmHour); }
BLYNK_WRITE(V5) { pills[2].alarmMinute = param.asInt(); Serial.printf("Pill C Min: %d\n",  pills[2].alarmMinute); }

// ── Serial input handler ──────────────────────────────────────
void printHelp() {
  Serial.println("────────────────────────────────────");
  Serial.println("  A=HH:MM  → Set Pill A alarm time  ");
  Serial.println("  B=HH:MM  → Set Pill B alarm time  ");
  Serial.println("  C=HH:MM  → Set Pill C alarm time  ");
  Serial.println("  STATUS   → Show current config    ");
  Serial.println("  RESET    → Clear today taken flags ");
  Serial.println("────────────────────────────────────");
}

void printStatus(DateTime& now) {
  Serial.printf("RTC Time : %02d:%02d:%02d\n",
                now.hour(), now.minute(), now.second());
  for (auto& p : pills) {
    if (p.scheduled)
      Serial.printf("Pill %s   : %02d:%02d  taken=%s\n",
                    p.name, p.alarmHour, p.alarmMinute,
                    p.takenToday ? "YES" : "NO");
    else
      Serial.printf("Pill %s   : NOT SET\n", p.name);
  }
}

bool parseScheduleInput(String input, PillSlot& slot) {
  if (input.length() < 7) return false;
  int eqPos = input.indexOf('=');
  int coPos = input.indexOf(':');
  if (eqPos < 0 || coPos < 0) return false;

  int h = input.substring(eqPos + 1, coPos).toInt();
  int m = input.substring(coPos + 1).toInt();
  if (h < 0 || h > 23 || m < 0 || m > 59) {
    Serial.println("❌ Invalid time. Use HH:MM (e.g. 08:30)");
    return false;
  }
  slot.alarmHour   = h;
  slot.alarmMinute = m;
  slot.scheduled   = true;
  slot.takenToday  = false;
  slot.alertActive = false;
  slot.missedSent  = false;
  Serial.printf("✅ Pill %s alarm set to %02d:%02d\n", slot.name, h, m);
  return true;
}

// ── Helpers ───────────────────────────────────────────────────
void buzzBeep(int n = 3) {
  for (int i = 0; i < n; i++) {
    digitalWrite(BUZZER, HIGH); delay(300);
    digitalWrite(BUZZER, LOW);  delay(200);
  }
}

void dispense(Servo& sv) {
  sv.write(90); delay(1000); sv.write(0);
}

void handlePill(PillSlot& p, Servo& sv, int btn, DateTime& now) {
  if (!p.scheduled || p.takenToday) return;
  unsigned long ms = millis();

  // Fire alarm
  if (!p.alertActive && !p.missedSent) {
    if (now.hour() == p.alarmHour && now.minute() == p.alarmMinute) {
      Serial.printf("⏰ Pill %s time!\n", p.name);
      buzzBeep(3);
      if (Blynk.connected())
        Blynk.logEvent(p.evReminder, String("Time for Pill ") + p.name);
      p.alertActive = true;
      p.alertStart  = ms;
    }
    return;
  }

  // Button → taken
  if (p.alertActive && digitalRead(btn) == LOW) {
    delay(200);
    digitalWrite(BUZZER, LOW);
    dispense(sv);
    p.takenToday  = true;
    p.alertActive = false;
    p.missedSent  = false;
    if (Blynk.connected()) {
      Blynk.virtualWrite(p.vStatus, 1);
      Blynk.logEvent(p.evTaken, String("Pill ") + p.name + " taken ✅");
    }
    Serial.printf("✅ Pill %s TAKEN\n", p.name);
    return;
  }

  // Missed
  if (p.alertActive && !p.missedSent && ms - p.alertStart > MISSED_WINDOW_MS) {
    digitalWrite(BUZZER, LOW);
    p.missedSent  = true;
    p.alertActive = false;
    if (Blynk.connected())
      Blynk.logEvent(p.evMissed, String("Pill ") + p.name + " missed ⚠️");
    Serial.printf("⚠️  Pill %s MISSED\n", p.name);
    return;
  }

  // Retry
  if (p.missedSent && ms - p.alertStart > RETRY_DELAY_MS) {
    buzzBeep(5);
    p.alertActive = true;
    p.missedSent  = false;
    p.alertStart  = ms;
    Serial.printf("🔄 Retry Pill %s\n", p.name);
  }
}

// ── Setup ─────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(1000);
  printHelp();

  // WiFi
  WiFi.begin(ssid, pass);
  Serial.print("Connecting WiFi");
  unsigned long t = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - t > 15000) { Serial.println("\n⚠️ Timeout"); break; }
    delay(500); Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED)
    Serial.println("\n✅ WiFi: " + WiFi.localIP().toString());

  // Blynk
  Blynk.config(BLYNK_AUTH_TOKEN, "blynk.cloud", 80);
  Blynk.connect(3000);
  Serial.println(Blynk.connected() ? "✅ Blynk OK" : "⚠️ Blynk Failed");

  // RTC
  Wire.begin(21, 22);
  if (!rtc.begin()) { Serial.println("❌ RTC fail"); while(1); }

  // FIX 1: sync to compile time on upload
  rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  Serial.println("✅ RTC synced to compile time");

  // FIX 2: year sanity guard
  DateTime bootTime = rtc.now();
  if (bootTime.year() < 2020 || bootTime.year() > 2100) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    Serial.println("⚠️ RTC garbage — force adjusted");
    bootTime = rtc.now();
  }

  // FIX 3: seed lastDay at boot — prevents midnight spam on first loop
  lastDay = bootTime.day();

  Serial.printf("🕐 RTC: %02d:%02d:%02d %02d/%02d/%04d\n",
    bootTime.hour(), bootTime.minute(), bootTime.second(),
    bootTime.day(), bootTime.month(), bootTime.year());
  Serial.println("✅ RTC OK");

  // Pins
  pinMode(BUTTON_A, INPUT_PULLUP);
  pinMode(BUTTON_B, INPUT_PULLUP);
  pinMode(BUTTON_C, INPUT_PULLUP);
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);

  servoA.attach(SERVO_A); servoA.write(0);
  servoB.attach(SERVO_B); servoB.write(0);
  servoC.attach(SERVO_C); servoC.write(0);
}

// ── Loop ──────────────────────────────────────────────────────
void loop() {
  if (WiFi.status() == WL_CONNECTED) Blynk.run();

  DateTime now = rtc.now();

  // RTC sanity check
  if (now.year() < 2020 || now.year() > 2100) {
    Serial.println("⚠️ RTC invalid — check coin cell!");
    delay(2000);
    return;
  }

  // FIX 4: guard day range + seeded lastDay = no more spam
  int currentDay = now.day();
  if (currentDay >= 1 && currentDay <= 31 && currentDay != lastDay) {
    lastDay = currentDay;
    for (auto& p : pills) {
      p.takenToday  = false;
      p.alertActive = false;
      p.missedSent  = false;
      if (Blynk.connected()) Blynk.virtualWrite(p.vStatus, 0);
    }
    Serial.println("🌅 New day — reset all pills");
  }

  // Serial input
  if (Serial.available()) {
    String input = Serial.readStringUntil('\n');
    input.trim();
    input.toUpperCase();

    if      (input.startsWith("A=")) parseScheduleInput(input, pills[0]);
    else if (input.startsWith("B=")) parseScheduleInput(input, pills[1]);
    else if (input.startsWith("C=")) parseScheduleInput(input, pills[2]);
    else if (input == "STATUS")      printStatus(now);
    else if (input == "RESET") {
      for (auto& p : pills) {
        p.takenToday  = false;
        p.alertActive = false;
        p.missedSent  = false;
      }
      Serial.println("🔄 All taken flags reset manually");
    }
    else printHelp();
  }

  // Alarm logic for all 3 pills
  for (int i = 0; i < 3; i++)
    handlePill(pills[i], *servos[i], buttons[i], now);

  delay(500);
}