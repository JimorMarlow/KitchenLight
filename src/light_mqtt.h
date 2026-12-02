#pragma once
/**
 * @file light_mqtt.h
 * @brief Мост между настройками лампы и MQTT-брокером (wqtt.ru / Алиса)
 *
 * Логика синхронизации:
 * - команда в `.../set` применяется к железу с источником `mqtt`;
 * - любое изменение настроек с другим источником (webui, кнопка) уходит в `.../state`;
 * - изменения с источником `mqtt` обратно в брокер не публикуются — иначе эхо.
 */

#include "etl/etl_defines.h"
#include "etl/etl_memory.h"
#include "etl/etl_optional.h"
#include "etl/etl_mqtt.h"
#include "etl/etl_settings.h"

#include "light_control.h"
#include "secret.h"

#if defined(ETL_ESP8266) || defined(ETL_ESP32)

namespace klight
{
    class mqtt_bridge
    {
    public:
        explicit mqtt_bridge(light_control& light);
        virtual ~mqtt_bridge();

        bool begin();
        void tick();

        bool is_connected() const;
        etl::mqtt::status_t status() const;

        // Топик доступности: брокер публикует will, если устройство пропадёт
        static const char* will_topic();

    private:
        light_control& m_light;

        etl::shared_ptr<etl::mqtt::manager> m_mgr;
        etl::optional<etl::settings::subscription> m_settings_sub;
        etl::optional<etl::settings::subscription> m_status_sub;

        bool m_topics_subscribed = false;

        static void message_trampoline(void* ctx, const char* topic,
                                       const uint8_t* payload, size_t len);
        void on_message(const char* topic, const uint8_t* payload, size_t len);

        void on_settings_changed(etl::settings::sender_id source);
        void on_mqtt_status(etl::mqtt::status_t status);

        void subscribe_topics();
        void publish_all();
        void publish_power();
        void publish_brightness();
    };

    // Для /api/status: подключён ли MQTT (без зависимости webui от light_mqtt)
    bool mqtt_is_connected();

} // namespace klight

#endif