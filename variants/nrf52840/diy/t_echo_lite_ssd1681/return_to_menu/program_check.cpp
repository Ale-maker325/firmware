/*
 * Проверка файла .uf2 перед прошивкой.
 */
#include "EchoProgram.h"

// Начало блока .uf2. Все числа хранятся с младшего байта, как и в процессоре.
struct BlockHeader
{
    uint32_t magicFirst;  // подпись файла .uf2
    uint32_t magicSecond; // ещё одна
    uint32_t flags;       // признаки
    uint32_t address;     // куда записать
    uint32_t size;        // сколько байтов программы в блоке
    uint32_t number;      // номер блока
    uint32_t count;       // сколько всего блоков
    uint32_t family;      // для какого контроллера
};

static const uint32_t MAGIC_FIRST = 0x0A324655;
static const uint32_t MAGIC_SECOND = 0x9E5D5157;
static const uint32_t MAGIC_LAST = 0x0AB16F30;        // подпись в конце блока
static const uint32_t FLAG_FAMILY = 0x2000;           // вид контроллера указан
static const uint32_t FAMILY_NRF52840 = 0xADA52840;   // программа для nRF52840
static const uint32_t FAMILY_BOOTLOADER = 0xD663823C; // замена загрузчика!

// Прочитать число из любого места блока
static uint32_t numberAt(const uint8_t *block, uint32_t shift)
{
    uint32_t number;
    memcpy(&number, block + shift, sizeof(number));
    return number;
}

const char *programCheckBlock(const uint8_t *block, uint32_t number, uint32_t blockCount)
{
    BlockHeader header;
    memcpy(&header, block, sizeof(header));

    if (header.magicFirst != MAGIC_FIRST || header.magicSecond != MAGIC_SECOND ||
        numberAt(block, FILE_BLOCK_SIZE - 4) != MAGIC_LAST)
    {
        return number == 0 ? "Not a UF2 file" : "File is damaged";
    }
    if (header.family == FAMILY_BOOTLOADER)
    {
        return "BOOTLOADER! STOP";
    }
    if (header.flags != FLAG_FAMILY || header.family != FAMILY_NRF52840)
    {
        return "Not for nRF52840";
    }
    // Блоки обязаны идти подряд, без пропусков, от начала области программ.
    // Так ни один адрес не попадёт ни в загрузчик, ни в библиотеку Bluetooth.
    if (header.address != PROGRAM_AREA_START + number * PROGRAM_PART_SIZE)
    {
        return "Wrong address";
    }
    if (header.size != PROGRAM_PART_SIZE || header.number != number || header.count != blockCount)
    {
        return "File is damaged";
    }
    if (number == 0)
    {
        // Программа начинается с двух адресов: где в оперативной памяти
        // хранить временные данные и с какой команды начать работу
        uint32_t stackAddress = numberAt(block, PROGRAM_PART_SHIFT);
        uint32_t startAddress = numberAt(block, PROGRAM_PART_SHIFT + 4);
        uint32_t programEnd = PROGRAM_AREA_START + blockCount * PROGRAM_PART_SIZE;
        bool stackCorrect = stackAddress > 0x20000000 && stackAddress <= 0x20040000;
        bool startCorrect = startAddress > PROGRAM_AREA_START && startAddress < programEnd;
        if (!stackCorrect || !startCorrect)
        {
            return "Not a program";
        }
    }
    return nullptr;
}
