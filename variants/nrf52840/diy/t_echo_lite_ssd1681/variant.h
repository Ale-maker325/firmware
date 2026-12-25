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

#ifndef _VARIANT_T_ECHO_LITE_SSD1681_
#define _VARIANT_T_ECHO_LITE_SSD1681_

/*
 * LILYGO T-Echo Lite (433 МГц) с экраном 1.54" 200x200 SSD1681, без GPS.
 * Переделано из variants/nrf52840/t-echo-lite/variant.h.
 *
 * КАК ЧИТАТЬ НОМЕРА ВЫВОДОВ: (0 + 24) - это P0.24, (32 + 4) - это P1.04.
 * Модель и размер экрана задаются в platformio.ini рядом с этим файлом.
 */

#define VARIANT_MCK (64000000ul) // Частота процессора: 64 МГц
#define USE_LFXO                 // На плате есть часовой кварц 32,768 кГц

#include "WVariant.h"

#ifdef __cplusplus
extern "C" {
#endif

// Сколько выводов описано в таблице g_ADigitalPinMap (файл variant.cpp)
#define PINS_COUNT (48)
#define NUM_DIGITAL_PINS (48)
#define NUM_ANALOG_INPUTS (1)
#define NUM_ANALOG_OUTPUTS (0)

// ------------------------------- Светодиоды -------------------------------
#define PIN_LED1 (32 + 7)  // P1.07, зелёный
#define PIN_LED2 (32 + 5)  // P1.05, синий
#define PIN_LED3 (32 + 14) // P1.14, красный, под экраном. Прошивка его не использует

#define LED_RED PIN_LED3
#define LED_BLUE PIN_LED2
#define LED_GREEN PIN_LED1

#define BLE_LED LED_BLUE // Показывает работу Bluetooth
#define LED_STATE_ON 0   // Светодиод горит, когда на выводе низкий уровень

// --------------------------------- Кнопки ---------------------------------
#define PIN_BUTTON1 (0 + 24) // P0.24, кнопка BOOT - главная кнопка Meshtastic
#define PIN_BUTTON2 (0 + 18) // P0.18, подписана RESET, но в загрузчике настроена как обычный вывод
#define BUTTON_CLICK_MS 400  // Самое долгое нажатие, которое считается коротким, мс

// -------------------------------- Батарея ---------------------------------
#define PIN_A0 (0 + 2) // P0.02, сюда приходит половина напряжения батареи
#define BATTERY_PIN PIN_A0
static const uint8_t A0 = PIN_A0;

#define ADC_CTRL (0 + 31)     // P0.31 подключает делитель напряжения...
#define ADC_CTRL_ENABLED HIGH // ...высоким уровнем
#define ADC_MULTIPLIER (2.0F) // Делитель уменьшает напряжение вдвое, здесь умножаем обратно
#define ADC_RESOLUTION 14
#define BATTERY_SENSE_RESOLUTION_BITS 12 // Точность измерения: 12 бит, то есть 4096 ступеней
#define BATTERY_SENSE_RESOLUTION 4096.0
#undef AREF_VOLTAGE
#define AREF_VOLTAGE 3.0 // Самое большое напряжение, которое измеряет АЦП, В
#define VBAT_AR_INTERNAL AR_INTERNAL_3_0

// ----------------------------------- NFC ----------------------------------
#define PIN_NFC1 (9)
#define PIN_NFC2 (10)

// ------------------------------ Шина I2C ----------------------------------
// Сюда подключаются датчики. ICM20948 (компас) прошивка находит сама.
#define WIRE_INTERFACES_COUNT 1
#define PIN_WIRE_SDA (32 + 4) // P1.04
#define PIN_WIRE_SCL (32 + 2) // P1.02

// -------------------- Внешняя флеш-память ZD25WQ32CEIGR --------------------
#define PIN_QSPI_SCK (0 + 4)
#define PIN_QSPI_CS (0 + 12)
#define PIN_QSPI_IO0 (0 + 6)
#define PIN_QSPI_IO1 (0 + 8)
#define PIN_QSPI_IO2 (32 + 9)
#define PIN_QSPI_IO3 (0 + 26)
#define EXTERNAL_FLASH_DEVICES ZD25WQ32CEIGR
#define EXTERNAL_FLASH_USE_QSPI

// ------------------------------ Радио LoRa --------------------------------
#define USE_SX1262
#define SX126X_CS (0 + 11)
#define SX126X_DIO1 (32 + 8) // Радио сообщает: пакет принят или отправлен
#define SX126X_DIO2 (0 + 5)
#define SX126X_BUSY (0 + 14)
#define SX126X_RESET (0 + 7)
#define SX126X_RXEN (32 + 1) // Антенна на приём
#define SX126X_TXEN (0 + 27) // Антенна на передачу
// Питание точного кварца внутри радиомодуля, В. Как в официальном варианте Meshtastic.
// LILYGO в своих примерах указывает 3.0. Если радио не запустится, проверить это первым.
#define SX126X_DIO3_TCXO_VOLTAGE 1.8

// Шина SPI радио
#define SPI_INTERFACES_COUNT 2
#define PIN_SPI_MISO (0 + 17)
#define PIN_SPI_MOSI (0 + 15)
#define PIN_SPI_SCK (0 + 13)

// ---------------------------------- Экран ---------------------------------
#define VEXT_ENABLE (32 + 12) // P1.12, вывод BS1 экрана: низкий уровень = обычный 4-проводной SPI
#define VEXT_ON_VALUE LOW
#define PIN_EINK_CS (0 + 22)
#define PIN_EINK_BUSY (0 + 3) // Высокий уровень: экран занят
#define PIN_EINK_DC (0 + 21)
#define PIN_EINK_RES (0 + 28)
#define PIN_EINK_SCLK (0 + 19)
#define PIN_EINK_MOSI (0 + 20)

// Шина SPI экрана
#define PIN_SPI1_MISO (-1) // Экран только принимает данные
#define PIN_SPI1_MOSI PIN_EINK_MOSI
#define PIN_SPI1_SCK PIN_EINK_SCLK

// Питание 3,3 В для экрана, радио и датчиков
#define PIN_POWER_EN (0 + 30)

// ----------------------------------- GPS ----------------------------------
// GPS-модуля на плате нет, но HAS_GPS должен быть 1: при 0 Meshtastic вместе с GPS
// убирает и страницы с КОМПАСОМ. Сам GPS остаётся выключенным: строка
// GPS_DEFAULT_NOT_PRESENT записывает в настройки "GPS отсутствует" (NOT_PRESENT).
#define HAS_GPS 1
#define GPS_DEFAULT_NOT_PRESENT 1

// Выводы GPS, как в официальном варианте. К ним ничего не подключено, они нужны только
// для калибровки компаса: её меню открывается, лишь когда режим GPS не NOT_PRESENT.
// Поэтому на время калибровки ставим режим GPS "DISABLED", потом возвращаем "NOT_PRESENT".
#define GPS_RX_PIN (0 + 29)  // P0.29, приём
#define GPS_TX_PIN (32 + 10) // P1.10, передача

// Последовательный порт. Прошивке нужно знать его выводы, даже если он не используется.
// В плате с GPS к этим выводам подключён GPS-модуль.
#define PIN_SERIAL1_RX (32 + 10) // P1.10
#define PIN_SERIAL1_TX (0 + 29)  // P0.29

#define SERIAL_PRINT_PORT 0 // Журнал работы выводить через USB

#ifdef __cplusplus
}
#endif

#endif
