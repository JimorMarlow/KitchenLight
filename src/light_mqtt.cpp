#include "light_mqtt.h"

#if defined(ETL_ESP8266) || defined(ETL_ESP32)

namespace klight
{
    static mqtt_bridge* s_bridge = nullptr;

    mqtt_bridge::mqtt_bridge(light_control& light)
        : m_light(light)
    {
        s_bridge = this;
    }

    mqtt_bridge::~mqtt_bridge()
    {
        if (m_settings_sub.has_value()) {
            m_light.settings().unsubscribe(*m_settings_sub);
        }
        if (s_bridge == this) s_bridge = nullptr;
    }

    bool mqtt_bridge::begin()
    {
#ifdef HAS_MQTT_SECRETS
        etl::mqtt::config_t cfg;
        strncpy(cfg.broker_host, MQTT_BROKER_HOST, sizeof(cfg.broker_host) - 1);
        cfg.broker_port = MQTT_BROKER_PORT;
        strncpy(cfg.username, MQTT_USERNAME, sizeof(cfg.username) - 1);
        strncpy(cfg.password, MQTT_PASSWORD, sizeof(cfg.password) - 1);
        strncpy(cfg.client_id, MQTT_CLIENT_ID, sizeof(cfg.client_id) - 1);
        cfg.enabled = true;

        m_mgr = etl::make_shared<etl::mqtt::manager>(cfg);
        // Will вместо отдельного топика доступности: дашборд и Алиса читают только
        // состояние, и «нет питания» для лампы означает «не горит» — публикуем 0
        m_mgr->set_will(::mqtt::topic::kitchen::workarea::power::state, "0", 1, true);
        m_mgr->set_message_callback(this, &mqtt_bridge::message_trampoline);

        // Статус MQTT нужен, чтобы подписаться на топики именно после CONNACK
        m_status_sub = m_mgr->subscribe_member<mqtt_bridge, &mqtt_bridge::on_mqtt_status>(this);

        // Изменения настроек от webui/кнопки уходят в брокер
        m_settings_sub = m_light.settings().subscribe_member<mqtt_bridge, &mqtt_bridge::on_settings_changed>(this);

        return m_mgr->begin();
#else
        Serial.println(F("[MQTT] secrets not provided, bridge disabled"));
        return false;
#endif
    }

    void mqtt_bridge::tick()
    {
        if (m_mgr) m_mgr->tick();
    }

    bool mqtt_bridge::is_connected() const
    {
        return m_mgr && m_mgr->is_connected();
    }

    etl::mqtt::status_t mqtt_bridge::status() const
    {
        return m_mgr ? m_mgr->get_status() : etl::mqtt::status_t::disconnected;
    }

    void mqtt_bridge::message_trampoline(void* ctx, const char* topic,
                                         const uint8_t* payload, size_t len)
    {
        static_cast<mqtt_bridge*>(ctx)->on_message(topic, payload, len);
    }

    void mqtt_bridge::on_message(const char* topic, const uint8_t* payload, size_t len)
    {
        if (!topic || !payload) return;

        // Payload приходит без завершающего нуля — копируем в буфер
        char value[16] = {0};
        if (len >= sizeof(value)) len = sizeof(value) - 1;
        memcpy(value, payload, len);

        Serial.printf("[MQTT] %s = %s\n", topic, value);

        if (strcmp(topic, ::mqtt::topic::kitchen::workarea::power::set) == 0) {
            const bool on = (value[0] == '1') || (strcasecmp(value, "true") == 0)
                         || (strcasecmp(value, "on") == 0);
            m_light.set_active(on, etl::settings::sender_id::mqtt);
            publish_power();
            return;
        }

        if (strcmp(topic, ::mqtt::topic::kitchen::workarea::brightness::set) == 0) {
            float percent = atof(value);
            if (percent < 1.0f) percent = 1.0f;
            if (percent > 100.0f) percent = 100.0f;
            m_light.set_brightness_percent(percent, etl::settings::sender_id::mqtt);
            publish_brightness();
            return;
        }
    }

    void mqtt_bridge::on_settings_changed(etl::settings::sender_id source)
    {
        // Свои же команды из MQTT обратно в брокер не шлём
        if (source == etl::settings::sender_id::mqtt) return;

        Serial.printf("[MQTT] settings changed by %d, publishing state\n", static_cast<int>(source));
        publish_all();
    }

    void mqtt_bridge::on_mqtt_status(etl::mqtt::status_t status)
    {
        if (status == etl::mqtt::status_t::connected) {
            subscribe_topics();
            publish_all();
        } else {
            m_topics_subscribed = false;
        }
    }

    void mqtt_bridge::subscribe_topics()
    {
        if (m_topics_subscribed || !m_mgr) return;

        m_mgr->subscribe(::mqtt::topic::kitchen::workarea::power::set, 0);
        m_mgr->subscribe(::mqtt::topic::kitchen::workarea::brightness::set, 0);
        m_topics_subscribed = true;

        Serial.println(F("[MQTT] subscribed to power/brightness set topics"));
    }

    void mqtt_bridge::publish_power()
    {
        if (!m_mgr || !m_mgr->is_connected()) return;
        m_mgr->publish(::mqtt::topic::kitchen::workarea::power::state,
                       m_light.is_active() ? "1" : "0", true);
    }

    void mqtt_bridge::publish_brightness()
    {
        if (!m_mgr || !m_mgr->is_connected()) return;

        char value[8];
        snprintf(value, sizeof(value), "%.0f", (double)m_light.brightness_percent());
        m_mgr->publish(::mqtt::topic::kitchen::workarea::brightness::state, value, true);
    }

    void mqtt_bridge::publish_all()
    {
        publish_power();
        publish_brightness();
    }

    bool mqtt_is_connected()
    {
        return s_bridge && s_bridge->is_connected();
    }

} // namespace klight

#endif