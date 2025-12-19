#include <Wire.h>
#include <RTClib.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>

// Константы
#define PUMP_DURATION_SECONDS 30
#define DEBOUNCE_DELAY 5
#define DISPLAY_UPDATE_INTERVAL 1000
#define LCD_ADDRESS 0x27  // Адрес I2C LCD дисплея (может быть 0x3F)

// Пины
#define BUTTON_SET_PIN 2
#define BUTTON_UP_PIN 3
#define BUTTON_DOWN_PIN 4
#define PUMP_PIN 5

// Адреса EEPROM
#define EEPROM_WATERING_HOUR 0
#define EEPROM_WATERING_MINUTE 1
#define EEPROM_LAST_WATERING_DAY 2

// Режимы работы
enum Mode {
  MAIN_SCREEN,
  SET_TIME,
  SET_WATERING_TIME
};

// Состояние настройки времени
enum TimeSettingField {
  SET_HOURS,
  SET_MINUTES
};

// Объекты
RTC_DS1307 rtc;
LiquidCrystal_I2C lcd(LCD_ADDRESS, 16, 2);

// Переменные состояния
Mode currentMode = MAIN_SCREEN;
TimeSettingField timeSettingField = SET_HOURS;
bool pumpActive = false;
unsigned long pumpStartTime = 0;
int lastWateringDay = -1;
int wateringHour = 8;  // По умолчанию 8:00
int wateringMinute = 0;

// Переменные для настройки времени
int settingHours = 0;
int settingMinutes = 0;

// Состояния кнопок
bool lastButtonSetState = false;
bool lastButtonUpState = false;
bool lastButtonDownState = false;

// Таймеры
unsigned long lastDisplayUpdate = 0;
unsigned long lastSecondCheck = 0;

void setup() {
  Serial.begin(9600);
  
  // Инициализация пинов
  pinMode(BUTTON_SET_PIN, INPUT_PULLUP);
  pinMode(BUTTON_UP_PIN, INPUT_PULLUP);
  pinMode(BUTTON_DOWN_PIN, INPUT_PULLUP);
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);
  
  // Инициализация I2C
  Wire.begin();
  
  // Инициализация RTC
  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    while (1);
  }
  
  // Если RTC не запущен, установить время компиляции
  if (!rtc.isrunning()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
  
  // Инициализация LCD
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Auto Watering");
  lcd.setCursor(0, 1);
  lcd.print("System Ready");
  delay(2000);
  
  // Загрузка времени полива из EEPROM
  loadWateringTimeFromEEPROM();
  
  // Загрузка последнего дня полива
  lastWateringDay = EEPROM.read(EEPROM_LAST_WATERING_DAY);
  if (lastWateringDay > 31 || lastWateringDay < 1) {
    lastWateringDay = -1; // Некорректное значение. Считаем, что полив не производился
  }
  
  lcd.clear();
}

void loop() {
  unsigned long currentMillis = millis();
  
  // Обработка кнопок
  handleButtons();
  
  // Обновление дисплея
  if (currentMillis - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    updateDisplay();
    lastDisplayUpdate = currentMillis;
  }
  
  // Проверка времени полива (каждую секунду)
  if (currentMillis - lastSecondCheck >= 1000) {
    checkWateringTime();
    lastSecondCheck = currentMillis;
  }
  
  // Управление помпой
  controlPump();
}

// Функция обработки антидребезга кнопки
// Возвращает стабильное состояние кнопки после задержки
bool debounce(uint8_t pin) {
  bool reading = !digitalRead(pin); // Инвертировано из-за INPUT_PULLUP
  delay(DEBOUNCE_DELAY); // Задержка для устранения дребезга
  bool reading2 = !digitalRead(pin);
  // Если состояние не изменилось после задержки, возвращаем его
  return (reading == reading2) ? reading : false;
}

void handleButtons() {
  // Обработка кнопки Set
  bool currentSetState = debounce(BUTTON_SET_PIN);
  if (currentSetState && !lastButtonSetState) {
    onButtonSetPressed();
  }
  lastButtonSetState = currentSetState;
  
  // Обработка кнопки Up
  bool currentUpState = debounce(BUTTON_UP_PIN);
  if (currentUpState && !lastButtonUpState) {
    onButtonUpPressed();
  }
  lastButtonUpState = currentUpState;
  
  // Обработка кнопки Down
  bool currentDownState = debounce(BUTTON_DOWN_PIN);
  if (currentDownState && !lastButtonDownState) {
    onButtonDownPressed();
  }
  lastButtonDownState = currentDownState;
}

void onButtonSetPressed() {
  switch (currentMode) {
    case MAIN_SCREEN:
      // Переход в режим настройки времени
      currentMode = SET_TIME;
      DateTime now = rtc.now();
      settingHours = now.hour();
      settingMinutes = now.minute();
      timeSettingField = SET_HOURS;
      break;
      
    case SET_TIME:
      // Переключение между часами и минутами, или сохранение
      if (timeSettingField == SET_HOURS) {
        timeSettingField = SET_MINUTES;
      } else {
        // Сохранение времени в RTC
        DateTime dt(rtc.now().year(), rtc.now().month(), rtc.now().day(),
                    settingHours, settingMinutes, 0);
        rtc.adjust(dt);
        // Переход в режим настройки времени полива
        currentMode = SET_WATERING_TIME;
        settingHours = wateringHour;
        settingMinutes = wateringMinute;
        timeSettingField = SET_HOURS;
      }
      break;
      
    case SET_WATERING_TIME:
      // Переключение между часами и минутами, или сохранение
      if (timeSettingField == SET_HOURS) {
        timeSettingField = SET_MINUTES;
      } else {
        // Сохранение времени полива
        wateringHour = settingHours;
        wateringMinute = settingMinutes;
        saveWateringTimeToEEPROM();
        // Возврат в основной режим
        currentMode = MAIN_SCREEN;
      }
      break;
  }
}

void onButtonUpPressed() {
  if (currentMode == SET_TIME || currentMode == SET_WATERING_TIME) {
    if (timeSettingField == SET_HOURS) {
      settingHours++;
      if (settingHours > 23) settingHours = 0;
    } else {
      settingMinutes++;
      if (settingMinutes > 59) settingMinutes = 0;
    }
  }
}

void onButtonDownPressed() {
  if (currentMode == SET_TIME || currentMode == SET_WATERING_TIME) {
    if (timeSettingField == SET_HOURS) {
      settingHours--;
      if (settingHours < 0) settingHours = 23;
    } else {
      settingMinutes--;
      if (settingMinutes < 0) settingMinutes = 59;
    }
  }
}

void updateDisplay() {
  lcd.clear();
  
  switch (currentMode) {
    case MAIN_SCREEN:
      {
        DateTime now = rtc.now();
        // Первая строка: текущее время
        lcd.setCursor(0, 0);
        char timeStr[9];
        sprintf(timeStr, "%02d:%02d:%02d", now.hour(), now.minute(), now.second());
        lcd.print(timeStr);
        
        // Вторая строка: время полива и статус
        lcd.setCursor(0, 1);
        if (pumpActive) {
          unsigned long elapsed = (millis() - pumpStartTime) / 1000;
          unsigned long remaining = PUMP_DURATION_SECONDS - elapsed;
          lcd.print("Pump: ");
          lcd.print(remaining);
          lcd.print("s");
        } else {
          char wateringStr[16];
          sprintf(wateringStr, "Water: %02d:%02d", wateringHour, wateringMinute);
          lcd.print(wateringStr);
        }
      }
      break;
      
    case SET_TIME:
      {
        lcd.setCursor(0, 0);
        lcd.print("Set Time:");
        lcd.setCursor(0, 1);
        char timeStr[9];
        sprintf(timeStr, "%02d:%02d", settingHours, settingMinutes);
        lcd.print(timeStr);
        // Мигающий курсор на редактируемом поле
        if (timeSettingField == SET_HOURS) {
          lcd.setCursor(0, 1);
          lcd.blink();
        } else {
          lcd.setCursor(3, 1);
          lcd.blink();
        }
      }
      break;
      
    case SET_WATERING_TIME:
      {
        lcd.setCursor(0, 0);
        lcd.print("Set Watering:");
        lcd.setCursor(0, 1);
        char timeStr[9];
        sprintf(timeStr, "%02d:%02d", settingHours, settingMinutes);
        lcd.print(timeStr);
        // Мигающий курсор на редактируемом поле
        if (timeSettingField == SET_HOURS) {
          lcd.setCursor(0, 1);
          lcd.blink();
        } else {
          lcd.setCursor(3, 1);
          lcd.blink();
        }
      }
      break;
  }
}

void checkWateringTime() {
  if (pumpActive) {
    return; // Помпа уже работает
  }
  
  DateTime now = rtc.now();
  int currentDay = now.day();
  
  // Проверка, что сегодня еще не поливали
  if (lastWateringDay == currentDay) {
    return;
  }
  
  // Проверка времени
  if (now.hour() == wateringHour && now.minute() == wateringMinute && now.second() == 0) {
    // Время полива наступило
    pumpActive = true;
    pumpStartTime = millis();
    lastWateringDay = currentDay;
    EEPROM.write(EEPROM_LAST_WATERING_DAY, lastWateringDay);
    digitalWrite(PUMP_PIN, HIGH);
  }
}

void controlPump() {
  if (pumpActive) {
    unsigned long elapsed = (millis() - pumpStartTime) / 1000;
    if (elapsed >= PUMP_DURATION_SECONDS) {
      // Время работы помпы истекло
      pumpActive = false;
      digitalWrite(PUMP_PIN, LOW);
    }
  }
}

void saveWateringTimeToEEPROM() {
  EEPROM.write(EEPROM_WATERING_HOUR, wateringHour);
  EEPROM.write(EEPROM_WATERING_MINUTE, wateringMinute);
}

void loadWateringTimeFromEEPROM() {
  wateringHour = EEPROM.read(EEPROM_WATERING_HOUR);
  wateringMinute = EEPROM.read(EEPROM_WATERING_MINUTE);
  
  // Проверка корректности значений
  if (wateringHour > 23 || wateringHour < 0) {
    wateringHour = 8; // Значение по умолчанию
  }
  if (wateringMinute > 59 || wateringMinute < 0) {
    wateringMinute = 0; // Значение по умолчанию
  }
}
