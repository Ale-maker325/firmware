// Налаштування плати Radio Zero v2, які вмикаються у variant.h: затримка для клавіатури, вентилятор,
// потужність Bluetooth і Wi-Fi. Змінювати цей файл не потрібно.

#include "configuration.h"

#include "concurrency/OSThread.h"
#include <WiFi.h>
#include <esp_bt.h>

#ifdef KEYBOARD_BOOT_DELAY_MS
// Викликається до пошуку пристроїв I2C: чекаємо, поки запуститься контролер клавіатури
void earlyInitVariant()
{
    delay(KEYBOARD_BOOT_DELAY_MS);
}
#endif

#if defined(ESP32_BLE_TX_POWER) || defined(ESP32_WIFI_TX_POWER)
// Meshtastic сама задає потужність під час запуску Bluetooth, тому перевіряємо її періодично
class VariantTxPower : public concurrency::OSThread
{
  public:
    VariantTxPower() : OSThread("VariantTxPower", 1000) {}

  protected:
    int32_t runOnce() override
    {
#ifdef ESP32_BLE_TX_POWER
        static_assert(ESP32_BLE_TX_POWER == 20 ||
                          (ESP32_BLE_TX_POWER >= -24 && ESP32_BLE_TX_POWER <= 18 && ESP32_BLE_TX_POWER % 3 == 0),
                      "ESP32_BLE_TX_POWER: дозволені -24...18 з кроком 3 або 20");
        const auto level = (esp_power_level_t)(ESP32_BLE_TX_POWER == 20 ? 15 : (ESP32_BLE_TX_POWER + 24) / 3);
        if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED &&
            esp_ble_tx_power_get(ESP_BLE_PWR_TYPE_DEFAULT) != level) {
            esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, level);
            esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, level);
            LOG_INFO("BLE TX power set to %d dBm", ESP32_BLE_TX_POWER);
        }
#endif
#ifdef ESP32_WIFI_TX_POWER
        if (WiFi.getMode() == WIFI_OFF)
            wifiPowerSet = false;
        else if (!wifiPowerSet && WiFi.setTxPower(ESP32_WIFI_TX_POWER)) {
            wifiPowerSet = true;
            LOG_INFO("Wi-Fi TX power set to %.1f dBm", WiFi.getTxPower() / 4.0f);
        }
#endif
        return 5000;
    }

  private:
    bool wifiPowerSet = false;
};
#endif

// Викликається після запуску радіомодема
void lateInitVariant()
{
#ifdef RF95_FAN_EN
    // Ядро вмикає вентилятор лише з модемом E32, тут — з будь-яким
    pinMode(RF95_FAN_EN, OUTPUT);
    digitalWrite(RF95_FAN_EN, HIGH);
#endif
#if defined(ESP32_BLE_TX_POWER) || defined(ESP32_WIFI_TX_POWER)
    static VariantTxPower txPower;
#endif
}
