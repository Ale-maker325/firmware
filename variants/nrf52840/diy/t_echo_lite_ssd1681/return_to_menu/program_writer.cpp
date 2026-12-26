/*
 * Запись программы во внутреннюю память контроллера.
 * ОСТОРОЖНО: это единственное место проекта, которое её стирает.
 */
#include "EchoProgram.h"
#include "flash_lines.h"

// section(".data...") - положить код рядом с переменными, то есть в оперативную
//   память. Остальные слова запрещают компилятору вынести часть кода обратно.
#define RUN_FROM_RAM                                                      \
    __attribute__((noinline, section(".data.run_from_ram,\"awx\",%progbits@"), \
                   optimize("no-tree-loop-distribute-patterns")))

// Светодиод A - на порту P1, им показываем, что запись идёт
static_assert(PIN_LED_A >= 32, "LED A must be on port P1");
static const uint32_t LED_BIT = 1UL << (PIN_LED_A - 32);

// Внутренняя память стирается только страницами по 4096 байт
static const uint32_t PAGE_SIZE = PROGRAM_PAGE_SIZE;
static const uint32_t PAGE_WORDS = PAGE_SIZE / 4;
static const uint32_t BLOCKS_IN_PAGE = PAGE_SIZE / PROGRAM_PART_SIZE;

// Загрузчик и настройки программ не должны попасть в область записи, даже
// если кто-то ошибётся в board_config.h
static const uint32_t BLUETOOTH_END = 0x26000;
static const uint32_t SETTINGS_START = 0xED000;
static const uint32_t BOOTLOADER_START = 0xF4000;
static_assert(PROGRAM_AREA_START == BLUETOOTH_END && PROGRAM_AREA_END <= SETTINGS_START &&
                  PROGRAM_AREA_START % PAGE_SIZE == 0 && PROGRAM_AREA_END % PAGE_SIZE == 0,
              "Wrong program area in board_config.h");

// Метка для загрузчика LILYGO: увидев это число здесь, он открывает диск
static const uint32_t MARK_ADDRESS = PROGRAM_AREA_START + 0x200;
static const uint32_t MARK_VALUE = 0x87EEB07C;
// Просьба загрузчику открыть диск NRF52BOOT после перезапуска
static const uint32_t OPEN_DISK_REQUEST = 0x57;

static const int ATTEMPTS = 3;            // сколько раз пробовать записать страницу

// Прочитать страницу новой программы с диска в page. Если программа
// кончилась раньше страницы, остаток заполняется числами 0xFF, как чистая память.
RUN_FROM_RAM static void readPage(ProgramFile *program, uint32_t pageNumber)
{
    uint8_t *bytes = (uint8_t *)program->page;
    for (uint32_t part = 0; part < BLOCKS_IN_PAGE; part++)
    {
        uint32_t number = pageNumber * BLOCKS_IN_PAGE + part;
        bool exists = number < program->blockCount;
        if (exists)
        {
            // Сразу начинаем с байтов программы, служебную часть блока пропускаем
            flashStartReading(program->sectors[number] * FILE_BLOCK_SIZE + PROGRAM_PART_SHIFT);
        }
        for (uint32_t shift = 0; shift < PROGRAM_PART_SIZE; shift++)
        {
            bytes[part * PROGRAM_PART_SIZE + shift] = exists ? flashExchangeByte(0) : 0xFF;
        }
        flashStopReading();
    }
}

// ---------------------------------------------------------------------------
//  Внутренняя память контроллера. Ею управляет блок NVMC.
// ---------------------------------------------------------------------------

INSIDE_CALLER void waitMemory()
{
    while (NRF_NVMC->READY == 0)
    {
    }
}

// Стереть страницу. false - адрес чужой, ничего не сделано.
INSIDE_CALLER bool erasePage(uint32_t address)
{
    if (address < PROGRAM_AREA_START || address >= PROGRAM_AREA_END || address % PAGE_SIZE != 0)
    {
        return false;
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Een; // разрешить стирание
    waitMemory();
    NRF_NVMC->ERASEPAGE = address;
    waitMemory();
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren; // снова только чтение
    waitMemory();
    return true;
}

// Записать 4 байта в стёртое место. Чужой адрес пропускается.
INSIDE_CALLER void writeWord(uint32_t address, uint32_t value)
{
    if (address < PROGRAM_AREA_START || address >= PROGRAM_AREA_END)
    {
        return;
    }
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen; // разрешить запись
    waitMemory();
    *(volatile uint32_t *)address = value;
    waitMemory();
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren;
    waitMemory();
}

// Записать страницу во внутреннюю память и сверить. true - записано без ошибок.
RUN_FROM_RAM static bool writePage(uint32_t address, const uint32_t *page)
{
    for (int attempt = 0; attempt < ATTEMPTS; attempt++)
    {
        if (!erasePage(address))
        {
            return false;
        }
        bool same = true;
        for (uint32_t word = 0; word < PAGE_WORDS; word++)
        {
            writeWord(address + word * 4, page[word]);
            same = same && *(volatile uint32_t *)(address + word * 4) == page[word];
        }
        if (same)
        {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
//  Прошивка целиком
// ---------------------------------------------------------------------------

RUN_FROM_RAM static bool writeAll(ProgramFile *program)
{
    uint32_t pageCount = (program->blockCount + BLOCKS_IN_PAGE - 1) / BLOCKS_IN_PAGE;

    // Первую страницу стираем сразу и ставим в неё метку для загрузчика, а
    // записываем последней. Метка исчезнет, только когда всё остальное готово.
    if (!erasePage(PROGRAM_AREA_START))
    {
        return false;
    }
    writeWord(MARK_ADDRESS, MARK_VALUE);

    for (uint32_t number = 1; number < pageCount; number++)
    {
        NRF_P1->OUT ^= LED_BIT; // мигаем: работа идёт
        readPage(program, number);
        if (!writePage(PROGRAM_AREA_START + number * PAGE_SIZE, program->page))
        {
            return false;
        }
    }

    // Контрольная сумма всей программы: начало ещё в program->page, остальное на месте
    readPage(program, 0);
    uint32_t checksum = 0xFFFFFFFF;
    uint32_t programSize = program->blockCount * PROGRAM_PART_SIZE;
    for (uint32_t shift = 0; shift < programSize; shift++)
    {
        const volatile uint8_t *place = shift < PAGE_SIZE
                                            ? (const volatile uint8_t *)program->page + shift
                                            : (const volatile uint8_t *)(PROGRAM_AREA_START + shift);
        checksum = checksumAdd(checksum, *place);
    }
    if (checksum != program->checksum)
    {
        return false;
    }
    return writePage(PROGRAM_AREA_START, program->page);
}

RUN_FROM_RAM static void writeAndRestart(ProgramFile *program)
{
    __disable_irq(); // обработчики прерываний лежат в программе, которую стираем
    if (!writeAll(program))
    {
        NRF_POWER->GPREGRET = OPEN_DISK_REQUEST; // не вышло: пусть откроется NRF52BOOT
    }
    // Перезапуск контроллера. NVIC_SystemReset() вызвать нельзя: она уже стёрта
    __DSB();
    SCB->AIRCR = (0x5FAUL << SCB_AIRCR_VECTKEY_Pos) | SCB_AIRCR_SYSRESETREQ_Msk;
    while (true)
    {
    }
}

// ---------------------------------------------------------------------------
//  Функции для программы. Они лежат в обычной памяти.
// ---------------------------------------------------------------------------

bool programBoardIsKnown()
{
    // По этому адресу библиотека Bluetooth хранит, где она заканчивается
    uint32_t bluetoothEnd = *(const volatile uint32_t *)0x3008;
    // А здесь контроллер хранит адрес загрузчика
    uint32_t bootloaderStart = NRF_UICR->NRFFW[0];
    return bluetoothEnd == BLUETOOTH_END && bootloaderStart == BOOTLOADER_START;
}

uint32_t programReadTest(ProgramFile &program)
{
    uint32_t spiWasEnabled = flashTakeLines();
    uint32_t checksum = 0xFFFFFFFF;
    for (uint32_t number = 0; number < program.blockCount; number++)
    {
        if (number % BLOCKS_IN_PAGE == 0)
        {
            readPage(&program, number / BLOCKS_IN_PAGE);
        }
        const uint8_t *part = (const uint8_t *)program.page + number % BLOCKS_IN_PAGE * PROGRAM_PART_SIZE;
        for (uint32_t shift = 0; shift < PROGRAM_PART_SIZE; shift++)
        {
            checksum = checksumAdd(checksum, part[shift]);
        }
    }
    flashGiveLines(spiWasEnabled);
    return checksum;
}

void programWrite(ProgramFile &program)
{
    // Последняя проверка: за край области программ запись выйти не должна
    if (program.blockCount == 0 || program.blockCount > PROGRAM_MAX_BLOCKS || !programBoardIsKnown())
    {
        return;
    }
    flashTakeLines();
    writeAndRestart(&program);
}
