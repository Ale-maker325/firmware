#include "RelayModule.h"
#include "Channels.h"
#include "MeshService.h"
#include "NodeDB.h"
#include "configuration.h"
#include "main.h"

#include <algorithm>
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <strings.h>

#ifdef RELAY_RESTORE_ON_REBOOT
#include "FSCommon.h"
#include "SPILock.h"
#include "SafeFile.h"
#include "sleep.h"

#define RELAY_STATE_FILE "/relay_state.bin"
#define RELAY_STATE_MAGIC 0xA5

// Стан виходів, записаний перед програмним перезавантаженням
struct RelaySavedState {
    uint8_t magic;
    uint8_t relay[RELAY_COUNT];
#ifdef RELAY_PCA9685
    int16_t servo[RELAY_COUNT];
#endif
#ifdef RELAY_AUX_PINS
    uint8_t aux[RELAY_AUX_COUNT];
#endif
    uint8_t pwr;
};
#endif

#ifdef RELAY_PCA9685
#include <Wire.h>

// Регістри PCA9685 (даташит NXP, розд. 7.3)
#define PCA_MODE1 0x00
#define PCA_LED0 0x06 // ON_L, ON_H, OFF_L, OFF_H — по 4 байти на вихід
#define PCA_ALL_LED 0xFA
#define PCA_PRESCALE 0xFE
#define PCA_FULL 0x10                      // біт «повністю ввімкнено / вимкнено» в ON_H / OFF_H
#define PCA_PRESCALE_50HZ 121              // 25 МГц / (4096 × 50 Гц) − 1
#define PCA_PERIOD_US 20000

static bool pcaWrite(uint8_t reg, const uint8_t *data, uint8_t len)
{
    Wire1.beginTransmission(RELAY_PCA9685);
    Wire1.write(reg);
    Wire1.write(data, len);
    return Wire1.endTransmission() == 0;
}

static bool pcaWriteByte(uint8_t reg, uint8_t value)
{
    return pcaWrite(reg, &value, 1);
}

static void pcaSetChannel(uint8_t ch, uint16_t on, uint16_t off)
{
    const uint8_t regs[4] = {(uint8_t)on, (uint8_t)(on >> 8), (uint8_t)off, (uint8_t)(off >> 8)};
    pcaWrite(PCA_LED0 + 4 * ch, regs, 4);
}

static bool activeLow(uint8_t)
{
    return RELAY_ACTIVE_LOW != 0;
}

static void writeOutput(uint8_t idx, bool high)
{
    if (high)
        pcaSetChannel(idx, PCA_FULL << 8, 0);
    else
        pcaSetChannel(idx, 0, PCA_FULL << 8);
}

void relayHardwareInit()
{
    Wire1.begin();
    // Сон (потрібен для зміни частоти), ALLCALL вимкнено: інакше відгук на 0x70 сканер прийме за датчик SHTC3
    if (!pcaWriteByte(PCA_MODE1, 0x10)) {
        LOG_ERROR("PCA9685 not found at 0x%x", RELAY_PCA9685);
        return;
    }
    pcaWriteByte(PCA_PRESCALE, PCA_PRESCALE_50HZ);
    pcaWriteByte(PCA_ALL_LED + 0, 0);
    pcaWriteByte(PCA_ALL_LED + 1, 0);
    pcaWriteByte(PCA_ALL_LED + 2, 0);
    pcaWriteByte(PCA_ALL_LED + 3, PCA_FULL);
    pcaWriteByte(PCA_MODE1, 0x20); // автоінкремент адреси, вихід зі сну
    delay(1);
    for (uint8_t i = 0; i < RELAY_COUNT; i++)
        writeOutput(i, activeLow(i));
    LOG_INFO("PCA9685 at 0x%x: %u outputs", RELAY_PCA9685, RELAY_COUNT);
}

#else
static const uint8_t relayPins[RELAY_COUNT] = RELAY_PINS;
static const bool relayActiveLow[RELAY_COUNT] = RELAY_ACTIVE_LOWS;

static bool activeLow(uint8_t idx)
{
    return relayActiveLow[idx];
}

static void writeOutput(uint8_t idx, bool high)
{
    digitalWrite(relayPins[idx], high ? HIGH : LOW);
}

void relayHardwareInit()
{
    for (uint8_t i = 0; i < RELAY_COUNT; i++) {
        // Спочатку рівень «вимкнено», потім вихід — щоб реле не клацнуло під час налаштування піна
        writeOutput(i, activeLow(i));
        pinMode(relayPins[i], OUTPUT);
        writeOutput(i, activeLow(i));
    }
}
#endif

#ifdef RELAY_AUX_PINS
static const uint8_t auxPins[RELAY_AUX_COUNT] = RELAY_AUX_PINS;
#endif

void relayAuxInit()
{
#ifdef RELAY_AUX_PINS
    for (uint8_t pin : auxPins) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    }
#endif
#ifdef RELAY_PWR_PIN
    pinMode(RELAY_PWR_PIN, OUTPUT);
    digitalWrite(RELAY_PWR_PIN, RELAY_PWR_DEFAULT ? HIGH : LOW);
#endif
}

RelayModule::RelayModule() : SinglePortModule("relay", meshtastic_PortNum_TEXT_MESSAGE_APP)
{
#ifdef RELAY_PCA9685
    for (int16_t &a : servoAngle)
        a = -1;
#endif
#ifdef RELAY_RESTORE_ON_REBOOT
    rebootObserver.observe(&notifyReboot);
    restoreState();
#endif
}

#ifdef RELAY_RESTORE_ON_REBOOT
// Викликається з Power::reboot() — зміна налаштувань у застосунку, команда reboot
int RelayModule::beforeReboot(void *)
{
    RelaySavedState s = {};
    s.magic = RELAY_STATE_MAGIC;
    for (uint8_t i = 0; i < RELAY_COUNT; i++) {
        s.relay[i] = state[i];
#ifdef RELAY_PCA9685
        s.servo[i] = servoAngle[i];
#endif
    }
#ifdef RELAY_AUX_PINS
    for (uint8_t i = 0; i < RELAY_AUX_COUNT; i++)
        s.aux[i] = auxState[i];
#endif
#ifdef RELAY_PWR_PIN
    s.pwr = pwrState;
#endif
    auto f = SafeFile(RELAY_STATE_FILE, false);
    spiLock->lock();
    f.write((const uint8_t *)&s, sizeof(s));
    spiLock->unlock();
    if (!f.close())
        LOG_ERROR("Relay state not saved");
    return 0;
}

// Файл стану читається один раз і одразу видаляється; відновлюємо лише після програмного скидання,
// тож після вимкнення живлення, кнопки скидання чи збою всі виходи лишаються вимкненими
void RelayModule::restoreState()
{
    RelaySavedState s;
    bool ok = false;
    {
        concurrency::LockGuard g(spiLock);
        if (!FSCom.exists(RELAY_STATE_FILE))
            return;
        auto f = FSCom.open(RELAY_STATE_FILE, FILE_O_READ);
        if (f) {
            ok = f.size() == sizeof(s) && f.read((uint8_t *)&s, sizeof(s)) == (int)sizeof(s) && s.magic == RELAY_STATE_MAGIC;
            f.close();
        }
        FSCom.remove(RELAY_STATE_FILE);
    }
    if (!ok || !(readResetReason() & POWER_RESETREAS_SREQ_Msk))
        return;

    // Спочатку входи реле, потім живлення колодки GPS — як під час звичайного ввімкнення
    for (uint8_t i = 0; i < RELAY_COUNT; i++) {
        if (s.relay[i])
            setRelay(i, true);
#ifdef RELAY_PCA9685
        if (s.servo[i] >= 0 && s.servo[i] <= 180)
            setServo(i, s.servo[i]);
#endif
    }
#ifdef RELAY_AUX_PINS
    for (uint8_t i = 0; i < RELAY_AUX_COUNT; i++)
        if (s.aux[i])
            setAux(i, true);
#endif
#ifdef RELAY_PWR_PIN
    if (s.pwr)
        setPower(true);
#endif
    LOG_INFO("Relay state restored after reboot");
}
#endif

void RelayModule::setRelay(uint8_t idx, bool on)
{
    state[idx] = on;
#ifdef RELAY_PCA9685
    servoAngle[idx] = -1;
#endif
    writeOutput(idx, on != activeLow(idx));
    LOG_INFO("Relay R%u -> %s", idx + 1, on ? "ON" : "OFF");
}

#ifdef RELAY_PCA9685
void RelayModule::setServo(uint8_t idx, uint8_t angle)
{
    state[idx] = false;
    servoAngle[idx] = angle;
    uint32_t us = SERVO_MIN_US + (uint32_t)(SERVO_MAX_US - SERVO_MIN_US) * angle / 180;
    pcaSetChannel(idx, 0, us * 4096 / PCA_PERIOD_US);
    LOG_INFO("Servo S%u -> %u deg (%u us)", idx + 1, angle, us);
}
#endif

#ifdef RELAY_AUX_PINS
void RelayModule::setAux(uint8_t idx, bool on)
{
    auxState[idx] = on;
    digitalWrite(auxPins[idx], on ? HIGH : LOW);
    LOG_INFO(RELAY_AUX_NAME "%u -> %s", idx + 1, on ? "ON" : "OFF");
}
#endif

#ifdef RELAY_PWR_PIN
void RelayModule::setPower(bool on)
{
    pwrState = on;
    digitalWrite(RELAY_PWR_PIN, on ? HIGH : LOW);
    LOG_INFO("PWR -> %s", on ? "ON" : "OFF");
}
#endif

bool RelayModule::isAllowed(NodeNum from) const
{
#ifdef RELAY_ALLOWED_NODES
    static const NodeNum allowed[] = RELAY_ALLOWED_NODES;
    for (NodeNum n : allowed)
        if (n == from)
            return true;
    return false;
#else
    return true;
#endif
}

// Текст відповіді з обмеженням довжини корисного навантаження пакета
struct RelayReply {
    char text[meshtastic_Constants_DATA_PAYLOAD_LEN] = "";
    size_t len = 0;

    void add(const char *fmt, ...) __attribute__((format(printf, 2, 3)))
    {
        if (len >= sizeof(text) - 1)
            return;
        va_list ap;
        va_start(ap, fmt);
        int r = vsnprintf(text + len, sizeof(text) - len, fmt, ap);
        va_end(ap);
        if (r > 0)
            len = std::min(len + (size_t)r, sizeof(text) - 1);
    }
};

// Назва піна nRF52840: 33 → "P1.01"
static const char *pinName(uint8_t pin)
{
    static char buf[4][8];
    static uint8_t next;
    char *b = buf[next++ % 4];
    snprintf(b, sizeof(buf[0]), "P%d.%02d", pin / 32, pin % 32);
    return b;
}

static void addRelay(RelayReply &r, uint8_t idx)
{
#ifdef RELAY_PCA9685
    r.add("R%d (PCA %d)", idx + 1, idx);
#else
    r.add("R%d (%s)", idx + 1, pinName(relayPins[idx]));
#endif
}

// Повний стан: кожен вихід окремим рядком, наприклад "R1 (P1.01): ON"; з PCA9685 — стисло, бо виходів 16
void RelayModule::sendStatus(const meshtastic_MeshPacket &req)
{
    RelayReply r;
#ifdef RELAY_PCA9685
    r.add("R1-R%d = PCA9685 0x%x, outputs 0-%d\n", RELAY_COUNT, RELAY_PCA9685, RELAY_COUNT - 1);
    bool any = false;
    for (uint8_t i = 0; i < RELAY_COUNT; i++)
        if (state[i]) {
            r.add(any ? " R%d" : "ON: R%d", i + 1);
            any = true;
        }
    r.add(any ? "\n" : "R: ALL OFF\n");
    for (uint8_t i = 0; i < RELAY_COUNT; i++)
        if (servoAngle[i] >= 0)
            r.add("S%d=%d ", i + 1, servoAngle[i]);
#else
    for (uint8_t i = 0; i < RELAY_COUNT; i++) {
        addRelay(r, i);
        r.add(": %s\n", state[i] ? "ON" : "OFF");
    }
#endif
#ifdef RELAY_AUX_PINS
    for (uint8_t i = 0; i < RELAY_AUX_COUNT; i++)
        r.add(RELAY_AUX_NAME "%d (%s): %s\n", i + 1, pinName(auxPins[i]), auxState[i] ? "ON" : "OFF");
#endif
#ifdef RELAY_PWR_PIN
    r.add("PWR (%s): %s\n", pinName(RELAY_PWR_PIN), pwrState ? "ON" : "OFF");
#endif
    while (r.len && (r.text[r.len - 1] == '\n' || r.text[r.len - 1] == ' '))
        r.text[--r.len] = '\0';
    sendText(req, r.text, r.len);
}

void RelayModule::sendText(const meshtastic_MeshPacket &req, const char *text, size_t len)
{
    meshtastic_MeshPacket *p = allocDataPacket();
    setReplyTo(p, req);
    p->decoded.request_id = 0; // звичайне текстове повідомлення, а не відповідь на запит
    if (isBroadcast(req.to)) {
        // Команда прийшла в канал керування — відповідаємо в той самий канал
        p->to = NODENUM_BROADCAST;
        p->want_ack = false;
    }
    p->decoded.payload.size = len;
    memcpy(p->decoded.payload.bytes, text, len);
    service->sendToMesh(p);
}

// Канал керування: назва починається з RELAY_CHANNEL_PREFIX (регістр не важливий) і має власний ключ, а не стандартний
bool RelayModule::isRelayChannel(uint8_t chIndex) const
{
    if (chIndex >= MAX_NUM_CHANNELS)
        return false;
    const meshtastic_Channel &ch = channels.getByIndex(chIndex);
    if (ch.role == meshtastic_Channel_Role_DISABLED || ch.settings.psk.size < 16)
        return false;
    return strncasecmp(ch.settings.name, RELAY_CHANNEL_PREFIX, strlen(RELAY_CHANNEL_PREFIX)) == 0;
}

// Розбиває текст на слова з латинських літер і числа; решта символів — роздільники: "r12on" → R 12 ON, "s3 90" → S 3 90
static uint8_t tokenize(const uint8_t *src, size_t len, char tok[][8], uint8_t maxTok)
{
    uint8_t n = 0, l = 0, prev = 0;
    for (size_t i = 0; i <= len; i++) {
        uint8_t c = i < len ? src[i] : 0;
        uint8_t cls = isalpha(c) ? 1 : isdigit(c) ? 2 : 0;
        if (cls != prev && l) {
            tok[n++][l] = '\0';
            l = 0;
            if (n == maxTok)
                break;
        }
        if (cls && l < 7)
            tok[n][l++] = toupper(c);
        prev = cls;
    }
    return n;
}

ProcessMessage RelayModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    // Особисті повідомлення або загальні повідомлення в каналі керування; решта каналів ігнорується
    bool viaChannel = isBroadcast(mp.to) && isRelayChannel(mp.channel);
    if (!(isToUs(&mp) || viaChannel) || isFromUs(&mp) || !isAllowed(mp.from))
        return ProcessMessage::CONTINUE;

    // Регістр, пробіли та розділові знаки не мають значення: "r1 on", "R1ON", "Status." — усе одне
    char tok[4][8];
    uint8_t n = tokenize(mp.decoded.payload.bytes, mp.decoded.payload.size, tok, 4);

    if (n == 1 && strcmp(tok[0], "STATUS") == 0) {
        sendStatus(mp);
        return ProcessMessage::CONTINUE;
    }

    if ((n == 1 && strcmp(tok[0], "ALLOFF") == 0) || (n == 2 && strcmp(tok[0], "ALL") == 0 && strcmp(tok[1], "OFF") == 0)) {
        // Ключ живлення PWR не чіпаємо: від нього можуть живитися датчики
        for (uint8_t i = 0; i < RELAY_COUNT; i++)
            setRelay(i, false);
#ifdef RELAY_AUX_PINS
        for (uint8_t i = 0; i < RELAY_AUX_COUNT; i++)
            setAux(i, false);
#endif
        sendStatus(mp);
        return ProcessMessage::CONTINUE;
    }

    RelayReply r;

#ifdef RELAY_PWR_PIN
    if (n == 2 && strcmp(tok[0], "PWR") == 0 && (strcmp(tok[1], "ON") == 0 || strcmp(tok[1], "OFF") == 0)) {
        bool on = strcmp(tok[1], "ON") == 0;
        r.add("%s: PWR (%s)", on ? "ON" : "OFF", pinName(RELAY_PWR_PIN));
#ifdef RELAY_PWR_FIRST
        // Реле без живлення не можуть бути ввімкнені — вимикаємо їх разом із PWR
        if (!on)
            for (uint8_t i = RELAY_PWR_FIRST; i < RELAY_COUNT; i++)
                if (state[i]) {
                    setRelay(i, false);
                    r.add(", ");
                    addRelay(r, i);
                }
#endif
        setPower(on);
        sendText(mp, r.text, r.len);
        return ProcessMessage::CONTINUE;
    }
#endif

    // R<номер> ON|OFF, M<номер> ON|OFF, S<номер> <кут 0–180>
    if (n != 3 || !isdigit((unsigned char)tok[1][0]))
        return ProcessMessage::CONTINUE;
    int idx = atoi(tok[1]) - 1;
    bool on = strcmp(tok[2], "ON") == 0;
    bool onOff = on || strcmp(tok[2], "OFF") == 0;

    if (strcmp(tok[0], "R") == 0 && onOff && idx >= 0 && idx < RELAY_COUNT) {
        setRelay(idx, on);
        r.add("%s: ", on ? "ON" : "OFF");
        addRelay(r, idx);
#ifdef RELAY_PWR_FIRST
        // R3/R4 живляться від колодки GPS — подаємо живлення разом з реле
        if (on && idx >= RELAY_PWR_FIRST && !pwrState) {
            setPower(true);
            r.add(", PWR (%s)", pinName(RELAY_PWR_PIN));
        }
#endif
    }
#ifdef RELAY_AUX_PINS
    else if (strcmp(tok[0], RELAY_AUX_NAME) == 0 && onOff && idx >= 0 && idx < (int)RELAY_AUX_COUNT) {
        setAux(idx, on);
        r.add("%s: " RELAY_AUX_NAME "%d (%s)", on ? "ON" : "OFF", idx + 1, pinName(auxPins[idx]));
    }
#endif
#ifdef RELAY_PCA9685
    else if (strcmp(tok[0], "S") == 0 && idx >= 0 && idx < RELAY_COUNT && isdigit((unsigned char)tok[2][0]) &&
             atoi(tok[2]) <= 180) {
        setServo(idx, atoi(tok[2]));
        r.add("S%d (PCA %d): %d deg", idx + 1, idx, atoi(tok[2]));
    }
#endif
    else
        return ProcessMessage::CONTINUE;

    sendText(mp, r.text, r.len);
    return ProcessMessage::CONTINUE;
}
