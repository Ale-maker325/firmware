/*
  Copyright (c) 2014-2015 Arduino LLC.  All right reserved.
  Copyright (c) 2016 Sandeep Mistry All right reserved.
  Copyright (c) 2018, Adafruit Industries (adafruit.com)

  This library is free software; you can redistribute it and/or
  modify it under the terms of the GNU Lesser General Public
  License as published by the Free Software Foundation; either
  version 2.1 of the License, or (at your option) any later version.

  This library is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
  See the GNU Lesser General Public License for more details.

  You should have received a copy of the GNU Lesser General Public
  License along with this library; if not, write to the Free Software
  Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include "variant.h"
#include "Arduino.h"
#include "nrf.h"
#include "wiring_constants.h"
#include "wiring_digital.h"
#ifdef BATTERY_2S_3S_AUTO
#include "configuration.h"
#endif

const uint32_t g_ADigitalPinMap[] = {
    // P0
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,

    // P1
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47};

#ifdef KEYBOARD_BOOT_DELAY_MS
// Викликається з setup() до пошуку пристроїв I2C: чекаємо, поки контролер клавіатури RP2350 підніме I2C
void earlyInitVariant()
{
    delay(KEYBOARD_BOOT_DELAY_MS);
}
#endif

void initVariant()
{
    // 3V3 Power Rail
    pinMode(PIN_3V3_EN, OUTPUT);
    digitalWrite(PIN_3V3_EN, HIGH);

#ifdef PIN_GPS_EN
    // Вхід EN стабілізатора живлення GPS (RT9080) не можна залишати плаваючим (даташит, п. 18.1).
    // Поки прошивка сама не увімкне GPS (режими Enabled/Disabled), тримаємо EN у нулі (GPS знеструмлений).
    pinMode(PIN_GPS_EN, OUTPUT);
    digitalWrite(PIN_GPS_EN, LOW);
#endif
}

#ifdef BATTERY_2S_3S_AUTO
// Викликається ще до main() (глобальні об'єкти ядра копіюють OCV_ARRAY), тому тут не можна delay() і логи
static bool batteryIs3S()
{
    static int8_t is3S = -1;
    if (is3S >= 0)
        return is3S;

    analogReference(VBAT_AR_INTERNAL);
    analogReadResolution(BATTERY_SENSE_RESOLUTION_BITS);

    // Чекаємо, поки напруга після ввімкнення перестане зростати (не довше ~300 мс)
    uint32_t mv = 0;
    for (uint8_t attempt = 0; attempt < 15; attempt++) {
        uint32_t raw = 0;
        for (uint8_t i = 0; i < 16; i++)
            raw += analogRead(BATTERY_PIN);
        const uint32_t previous = mv;
        mv = VBAT_RAW_TO_SCALED(raw / 16);
        if (previous > 4000 && mv <= previous + 50)
            break;
        delayMicroseconds(20000);
    }

    is3S = mv >= BATTERY_AUTO_THRESHOLD_MV;
    return is3S;
}

uint16_t variantBatteryOcv(uint8_t point)
{
    static const uint16_t table2S[] = {OCV_TABLE_2S};
    static const uint16_t table3S[] = {OCV_TABLE_3S};
    return batteryIs3S() ? table3S[point] : table2S[point];
}

void lateInitVariant()
{
    LOG_INFO("Battery auto-detect: %s", batteryIs3S() ? "3S" : "2S");
}
#endif
