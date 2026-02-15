#include <Servo.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ================= تنظیمات پایه‌ها =================
const byte TRIG_PIN = 7;
const byte ECHO_PIN = 8;
const byte SERVO_PIN = 9;

// سنسورهای IR جای پارک (با INPUT_PULLUP: LOW یعنی اشغال)
const byte IR_PINS[] = {A0, A1, A2};
const byte TOTAL_SLOTS = sizeof(IR_PINS) / sizeof(IR_PINS[0]);

// RGB LED (پایه‌های PWM)
const byte RGB_R_PIN = 3;
const byte RGB_G_PIN = 5;
const byte RGB_B_PIN = 6;

// LCD I2C 16x2
const byte LCD_ADDRESS = 0x27;

// ================= تنظیمات منطقی پروژه =================
const int OPEN_DISTANCE_CM = 4;        // اگر خودرو حداکثر 4 سانتی‌متر بود، گیت باز شود
const int PASS_DISTANCE_CM = 12;       // وقتی فاصله دوباره بیشتر از این شد، یعنی ماشین رد شده
const unsigned long PASS_CONFIRM_MS = 800;     // تایید عبور برای جلوگیری از نویز
const unsigned long MAX_GATE_OPEN_MS = 10000;  // ایمنی: حداکثر زمان باز ماندن گیت

const int GATE_CLOSED_ANGLE = 0;
const int GATE_OPEN_ANGLE = 90;

const unsigned long LCD_REFRESH_MS = 300;

Servo gateServo;
LiquidCrystal_I2C lcd(LCD_ADDRESS, 16, 2);

bool gateIsOpen = false;
unsigned long gateOpenAt = 0;
unsigned long passCandidateAt = 0;
unsigned long lastLcdUpdate = 0;

// خواندن فاصله به سانتی‌متر با سنسور اولتراسونیک
int readDistanceCm() {
  long total = 0;
  byte validReads = 0;

  for (byte i = 0; i < 3; i++) {
    digitalWrite(TRIG_PIN, LOW);
    delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);

    long duration = pulseIn(ECHO_PIN, HIGH, 25000); // حدود 4 متر تایم‌اوت
    if (duration > 0) {
      int cm = duration * 0.0343 / 2.0;
      total += cm;
      validReads++;
    }
    delay(5);
  }

  if (validReads == 0) return -1;
  return total / validReads;
}

byte countFreeSlots() {
  byte freeCount = 0;
  for (byte i = 0; i < TOTAL_SLOTS; i++) {
    bool occupied = (digitalRead(IR_PINS[i]) == LOW);
    if (!occupied) freeCount++;
  }
  return freeCount;
}

void setRGB(byte r, byte g, byte b) {
  analogWrite(RGB_R_PIN, r);
  analogWrite(RGB_G_PIN, g);
  analogWrite(RGB_B_PIN, b);
}

void updateParkingLed(byte freeSlots) {
  if (freeSlots == 0) {
    // قرمز: ظرفیت پر
    setRGB(255, 0, 0);
  } else if (freeSlots == TOTAL_SLOTS) {
    // سبز: همه جاها خالی
    setRGB(0, 255, 0);
  } else {
    // زرد: بخشی از ظرفیت پر شده
    setRGB(255, 180, 0);
  }
}

void updateLcd(byte freeSlots, int distance) {
  unsigned long now = millis();
  if (now - lastLcdUpdate < LCD_REFRESH_MS) return;
  lastLcdUpdate = now;

  lcd.setCursor(0, 0);
  if (freeSlots == 0) {
    lcd.print("Parking: FULL   ");
  } else {
    lcd.print("Free:");
    lcd.print(freeSlots);
    lcd.print("/");
    lcd.print(TOTAL_SLOTS);
    lcd.print("       ");
  }

  lcd.setCursor(0, 1);
  lcd.print("Gate:");
  lcd.print(gateIsOpen ? "OPEN " : "CLOSED");

  if (distance > 0) {
    lcd.print(" D:");
    lcd.print(distance);
    lcd.print("cm ");
  } else {
    lcd.print(" D:--cm");
  }
}

void openGate() {
  gateServo.write(GATE_OPEN_ANGLE);
  gateIsOpen = true;
  gateOpenAt = millis();
  passCandidateAt = 0;
  Serial.println("Gate opened");
}

void closeGate() {
  gateServo.write(GATE_CLOSED_ANGLE);
  gateIsOpen = false;
  passCandidateAt = 0;
  Serial.println("Gate closed");
}

void setup() {
  Serial.begin(9600);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  for (byte i = 0; i < TOTAL_SLOTS; i++) {
    pinMode(IR_PINS[i], INPUT_PULLUP);
  }

  pinMode(RGB_R_PIN, OUTPUT);
  pinMode(RGB_G_PIN, OUTPUT);
  pinMode(RGB_B_PIN, OUTPUT);

  gateServo.attach(SERVO_PIN);
  gateServo.write(GATE_CLOSED_ANGLE);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Parking System");
  lcd.setCursor(0, 1);
  lcd.print("Starting...     ");

  setRGB(0, 0, 0);
  delay(1000);
}

void loop() {
  int distance = readDistanceCm();
  byte freeSlots = countFreeSlots();
  updateParkingLed(freeSlots);

  // باز شدن گیت وقتی خودرو در فاصله <= 4cm دیده شود
  if (!gateIsOpen && distance > 0 && distance <= OPEN_DISTANCE_CM) {
    openGate();
  }

  if (gateIsOpen) {
    unsigned long now = millis();

    // اگر فاصله به اندازه‌ای زیاد شد، کاندید عبور ثبت شود
    if (distance < 0 || distance >= PASS_DISTANCE_CM) {
      if (passCandidateAt == 0) {
        passCandidateAt = now;
      }
      // اگر به مدت کافی این وضعیت پایدار بود، یعنی خودرو عبور کرده
      if (now - passCandidateAt >= PASS_CONFIRM_MS) {
        closeGate();
      }
    } else {
      // هنوز خودرو جلوی سنسور است
      passCandidateAt = 0;
    }

    // ایمنی: اگر به هر دلیل تشخیص عبور نشد، بعد از زمان مشخص ببند
    if (gateIsOpen && (now - gateOpenAt >= MAX_GATE_OPEN_MS)) {
      closeGate();
    }
  }

  updateLcd(freeSlots, distance);

  Serial.print("Distance(cm): ");
  Serial.print(distance);
  Serial.print(" | Free slots: ");
  Serial.println(freeSlots);

  delay(80);
}
