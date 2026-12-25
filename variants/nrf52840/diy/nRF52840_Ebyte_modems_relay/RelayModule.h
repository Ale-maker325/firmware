#pragma once
#include "Observer.h"
#include "SinglePortModule.h"
#include "variant.h"

#ifndef RELAY_CHANNEL_PREFIX
#define RELAY_CHANNEL_PREFIX "relay"
#endif

#ifdef RELAY_PCA9685
// Запуск PCA9685 і виходи «вимкнено» — з earlyInitVariant(), до сканування I2C
void relayHardwareInit();
#endif
// Виходи P1.06/P1.07 і ключ живлення колодки GPS (вимкнено) — з initVariant()
void relayAuxInit();

// Керування реле текстовими командами (R1 ON, R1 LOW / HIGH / REVERSE, M1 ON / OUT1 ON, PWR ON, ALL OFF, S1 90, STATUS)
// в особистих повідомленнях або в каналі керування
class RelayModule : public SinglePortModule
{
  public:
    RelayModule();

  protected:
    ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;

  private:
    bool state[RELAY_COUNT] = {};
#ifdef RELAY_PCA9685
    int16_t servoAngle[RELAY_COUNT]; // -1 — вихід працює як реле
#endif
#ifdef RELAY_AUX_PINS
    bool auxState[RELAY_AUX_COUNT] = {};
#endif
#ifdef RELAY_PWR_PIN
    bool pwrState = RELAY_PWR_DEFAULT;
#endif

    void setRelay(uint8_t idx, bool on);
#ifdef RELAY_PCA9685
    void setServo(uint8_t idx, uint8_t angle);
#endif
#ifdef RELAY_AUX_PINS
    void setAux(uint8_t idx, bool on);
#endif
#ifdef RELAY_PWR_PIN
    void setPower(bool on);
#endif
    bool isAllowed(const meshtastic_MeshPacket &mp, bool viaChannel) const;
    bool isRelayChannel(uint8_t chIndex) const;
    void sendStatus(const meshtastic_MeshPacket &req);
    void sendHelp(const meshtastic_MeshPacket &req);
    void sendText(const meshtastic_MeshPacket &req, const char *text, size_t len);
#ifdef RELAY_RESTORE_ON_REBOOT
    void restoreState();
    int beforeReboot(void *);
    CallbackObserver<RelayModule, void *> rebootObserver =
        CallbackObserver<RelayModule, void *>(this, &RelayModule::beforeReboot);
#endif
};
