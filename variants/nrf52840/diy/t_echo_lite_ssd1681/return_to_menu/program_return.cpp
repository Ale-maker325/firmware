/*
 * Возврат в меню: находит на диске ECHO-DISK файл меню и записывает его.
 *
 * Файловую систему FAT16 читаем сами, без библиотеки: нужен только один файл в
 * корне диска, зато код маленький и поместится в любую прошивку.
 */
#include "EchoProgram.h"
#include "flash_lines.h"

static const uint32_t DISK_SECTORS = 8192; // 4 МБ по 512 байтов
static const char MENU_NAME_ENDING[] = "menu.uf2"; // так кончается имя файла меню
static const uint32_t NAME_SIZE = 261;              // самое длинное имя - 255 букв

// Где что лежит на диске, в секторах
struct DiskMap
{
    uint32_t tableStart;     // таблица FAT: каким кластером продолжается файл
    uint32_t directoryStart; // список файлов
    uint32_t directorySectors;
    uint32_t dataStart;      // сами файлы
    uint32_t clusterSectors; // секторов в кластере (кусочке файла)
    uint32_t clusterCount;
};

static uint32_t number16(const uint8_t *bytes)
{
    return bytes[0] | (bytes[1] << 8);
}
static uint32_t number32(const uint8_t *bytes)
{
    return number16(bytes) | (number16(bytes + 2) << 16);
}

static void readSector(uint32_t sector, uint8_t *buffer)
{
    flashStartReading(sector * FILE_BLOCK_SIZE);
    for (uint32_t shift = 0; shift < FILE_BLOCK_SIZE; shift++)
    {
        buffer[shift] = flashExchangeByte(0);
    }
    flashStopReading();
}

static bool readDiskMap(DiskMap &map, uint8_t *sector)
{
    readSector(0, sector); // нулевой сектор - описание диска
    uint32_t sectorSize = number16(sector + 11);
    uint32_t tableCount = sector[16];
    uint32_t directoryRows = number16(sector + 17);
    uint32_t allSectors = number16(sector + 19);
    uint32_t tableSectors = number16(sector + 22);
    map.clusterSectors = sector[13];
    if (sector[510] != 0x55 || sector[511] != 0xAA || sectorSize != FILE_BLOCK_SIZE ||
        map.clusterSectors == 0 || allSectors > DISK_SECTORS)
    {
        return false;
    }
    map.tableStart = number16(sector + 14);
    map.directoryStart = map.tableStart + tableCount * tableSectors;
    map.directorySectors = directoryRows / 16; // строка занимает 32 байта
    map.dataStart = map.directoryStart + map.directorySectors;
    if (map.dataStart >= allSectors)
    {
        return false;
    }
    map.clusterCount = (allSectors - map.dataStart) / map.clusterSectors;
    return map.clusterCount >= 4085; // меньше бывает только у другого вида, FAT12
}

// Добавить к имени файла кусочек длинного имени. Оно хранится перед самим
// файлом: в каждой строке по 13 букв, строки идут от конца имени к началу.
static void addLongName(const uint8_t *row, char *name)
{
    static const uint8_t LETTER_PLACES[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    if (row[0] & 0x40) // признак: началось новое имя
    {
        memset(name, 0, NAME_SIZE);
    }
    uint32_t order = row[0] & 0x1F; // какая это часть имени, считая с 1
    for (uint32_t number = 0; number < 13 && order >= 1; number++)
    {
        uint32_t place = (order - 1) * 13 + number;
        uint32_t letter = number16(row + LETTER_PLACES[number]);
        if (place < NAME_SIZE - 1 && letter != 0xFFFF) // 0xFFFF - пустое место
        {
            name[place] = letter < 128 ? letter : '?'; // русские буквы нам не нужны
        }
    }
}

// Короткое имя: 8 символов имени и 3 расширения, свободные места - пробелы
static void readShortName(const uint8_t *row, char *name)
{
    uint32_t length = 0;
    for (int number = 0; number < 11; number++)
    {
        if (number == 8)
        {
            name[length++] = '.';
        }
        if (row[number] != ' ')
        {
            name[length++] = row[number];
        }
    }
    name[length] = 0;
}

// Подходит любое имя, которое кончается на menu.uf2, например
// 19_program_menu.uf2. С точки начинаются служебные файлы, их пропускаем.
static bool isMenuName(const char *name)
{
    size_t length = strlen(name), endingLength = strlen(MENU_NAME_ENDING);
    return length >= endingLength && name[0] != '.' &&
           strcasecmp(name + length - endingLength, MENU_NAME_ENDING) == 0;
}

// Найти меню в списке файлов. name - место для имени, NAME_SIZE байтов.
static bool findMenu(const DiskMap &map, uint8_t *sector, char *name, uint32_t &firstCluster, uint32_t &fileSize)
{
    memset(name, 0, NAME_SIZE);
    for (uint32_t number = 0; number < map.directorySectors; number++)
    {
        readSector(map.directoryStart + number, sector);
        for (uint32_t shift = 0; shift < FILE_BLOCK_SIZE; shift += 32)
        {
            const uint8_t *row = sector + shift;
            uint8_t kind = row[11];
            if (row[0] == 0)
            {
                return false; // дальше список пуст
            }
            if (row[0] != 0xE5 && kind == 0x0F) // это часть длинного имени
            {
                addLongName(row, name);
                continue;
            }
            // 0xE5 - файл удалён, 0x08 - имя диска, 0x10 - папка
            if (row[0] != 0xE5 && (kind & 0x18) == 0)
            {
                if (name[0] == 0)
                {
                    readShortName(row, name);
                }
                if (isMenuName(name))
                {
                    firstCluster = number16(row + 26);
                    fileSize = number32(row + 28);
                    return true;
                }
            }
            name[0] = 0; // имя относилось к этому файлу, к следующему - нет
        }
    }
    return false;
}

// Проверить файл меню и записать в program, где лежит каждый его блок
static const char *openMenu(ProgramFile &program)
{
    // Место для работы: program.page пока свободна
    uint8_t *sector = (uint8_t *)program.page;
    char *name = (char *)sector + FILE_BLOCK_SIZE;
    DiskMap map;
    if (!readDiskMap(map, sector))
    {
        return "No ECHO-DISK";
    }
    uint32_t cluster, fileSize;
    if (!findMenu(map, sector, name, cluster, fileSize))
    {
        return "No menu file";
    }
    program.blockCount = fileSize / FILE_BLOCK_SIZE;
    if (fileSize == 0 || fileSize % FILE_BLOCK_SIZE != 0 || program.blockCount > PROGRAM_MAX_BLOCKS)
    {
        return "Not a UF2 file";
    }

    program.checksum = 0xFFFFFFFF;
    for (uint32_t number = 0; number < program.blockCount; number++)
    {
        uint32_t sectorInCluster = number % map.clusterSectors;
        if (number > 0 && sectorInCluster == 0)
        {
            // Следующий кусочек файла. В одном секторе таблицы 256 записей
            readSector(map.tableStart + cluster / 256, sector);
            cluster = number16(sector + cluster % 256 * 2);
        }
        if (cluster < 2 || cluster >= map.clusterCount + 2) // кластеры считаются с 2
        {
            return "File is damaged";
        }
        program.sectors[number] = map.dataStart + (cluster - 2) * map.clusterSectors + sectorInCluster;

        readSector(program.sectors[number], sector);
        const char *error = programCheckBlock(sector, number, program.blockCount);
        if (error != nullptr)
        {
            return error;
        }
        for (uint32_t shift = 0; shift < PROGRAM_PART_SIZE; shift++)
        {
            program.checksum = checksumAdd(program.checksum, sector[PROGRAM_PART_SHIFT + shift]);
        }
    }
    return nullptr;
}

// Подать питание на микросхему памяти и дождаться, пока она проснётся
static void wakeFlash()
{
    // WP - запрет записи, HOLD - пауза обмена. Оба действуют при LOW.
    const uint8_t pins[] = {PIN_POWER_3V3, PIN_FLASH_WP, PIN_FLASH_HOLD};
    for (uint8_t pin : pins)
    {
        digitalWrite(pin, HIGH);
        pinMode(pin, OUTPUT);
    }
    NRFX_DELAY_US(20000);
}

const char *programReturnToMenu()
{
    if (!programBoardIsKnown())
    {
        return "Unknown board";
    }
    // Память берём на время: если возврат не понадобится, она останется свободной
    ProgramFile *program = (ProgramFile *)malloc(sizeof(ProgramFile));
    if (program == nullptr)
    {
        return "Not enough RAM";
    }

    wakeFlash();
    uint32_t spiWasEnabled = flashTakeLines();
    const char *error = openMenu(*program);
    if (error == nullptr && programReadTest(*program) != program->checksum)
    {
        error = "Read error";
    }
    if (error == nullptr)
    {
        NRF_USBD->USBPULLUP = 0; // для компьютера плата "отключилась"
        programWrite(*program);  // отсюда программа не возвращается
        error = "Not started";
    }
    flashGiveLines(spiWasEnabled);
    free(program);
    return error;
}

const char *programReturnIfAsked()
{
    // Только после кнопки RST: при пробуждении или обычном включении кнопка
    // BOOT может быть нажата совсем для другого
    if ((readResetReason() & POWER_RESETREAS_RESETPIN_Msk) == 0)
    {
        return nullptr;
    }
    pinMode(PIN_BUTTON, INPUT_PULLUP);
    NRFX_DELAY_US(1000);
    if (digitalRead(PIN_BUTTON) == HIGH)
    {
        return nullptr;
    }
    // Светодиод горит при LOW: показываем, что кнопку заметили
    digitalWrite(PIN_LED_A, LOW);
    pinMode(PIN_LED_A, OUTPUT);

    // delay() здесь нельзя: в чужой прошивке эту функцию вызывают ещё до того,
    // как заработает система времени
    for (int passed = 0; passed < PROGRAM_RETURN_HOLD_MS; passed += 10)
    {
        if (digitalRead(PIN_BUTTON) == HIGH)
        {
            digitalWrite(PIN_LED_A, HIGH);
            return nullptr; // отпустили раньше времени
        }
        NRFX_DELAY_US(10000);
    }
    const char *error = programReturnToMenu();
    digitalWrite(PIN_LED_A, HIGH);
    return error;
}
