/*
 * Чтение флеш-памяти 4 МБ без драйверов: линиями управляем вручную.
 *
 * Так сделано, потому что этим кодом программа прошивает саму себя: в это
 * время все остальные функции уже стёрты. Поэтому каждая функция здесь
 * INSIDE_CALLER: компилятор вставляет её код прямо туда, где она вызвана.
 */
#pragma once

#include "EchoProgram.h"

// Проверка при сборке: все линии флеш-памяти сидят на порту P0
static_assert(PIN_FLASH_CS < 32 && PIN_FLASH_SCLK < 32 && PIN_FLASH_MOSI < 32 && PIN_FLASH_MISO < 32,
              "Flash pins must be on port P0");

static const uint8_t COMMAND_READ = 0x03; // команда микросхеме "читать с адреса"

// Передать байт и одновременно принять байт
INSIDE_CALLER uint8_t flashExchangeByte(uint8_t output)
{
    uint8_t input = 0;
    for (int bit = 7; bit >= 0; bit--)
    {
        if (output & (1 << bit))
        {
            NRF_P0->OUTSET = 1UL << PIN_FLASH_MOSI;
        }
        else
        {
            NRF_P0->OUTCLR = 1UL << PIN_FLASH_MOSI;
        }
        NRF_P0->OUTSET = 1UL << PIN_FLASH_SCLK;
        __NOP(); // дать микросхеме время выставить бит
        __NOP();
        input = (input << 1) | ((NRF_P0->IN >> PIN_FLASH_MISO) & 1);
        NRF_P0->OUTCLR = 1UL << PIN_FLASH_SCLK;
    }
    return input;
}

// Выбрать микросхему и попросить её отдавать байты, начиная с address
INSIDE_CALLER void flashStartReading(uint32_t address)
{
    uint32_t command = ((uint32_t)COMMAND_READ << 24) | address;
    NRF_P0->OUTCLR = 1UL << PIN_FLASH_CS;
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        flashExchangeByte(command >> shift);
    }
}

INSIDE_CALLER void flashStopReading()
{
    NRF_P0->OUTSET = 1UL << PIN_FLASH_CS;
}

// Забрать линии у блока SPI. Возвращает число для flashGiveLines().
static inline uint32_t flashTakeLines()
{
    uint32_t spiWasEnabled = NRF_SPIM3->ENABLE;
    NRF_SPIM3->ENABLE = 0;
    digitalWrite(PIN_FLASH_CS, HIGH);
    digitalWrite(PIN_FLASH_SCLK, LOW);
    pinMode(PIN_FLASH_CS, OUTPUT);
    pinMode(PIN_FLASH_SCLK, OUTPUT);
    pinMode(PIN_FLASH_MOSI, OUTPUT);
    pinMode(PIN_FLASH_MISO, INPUT);
    return spiWasEnabled;
}

// Вернуть линии блоку SPI
static inline void flashGiveLines(uint32_t spiWasEnabled)
{
    NRF_SPIM3->ENABLE = spiWasEnabled;
}
