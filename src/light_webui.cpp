#include "light_webui.h"

#include <ArduinoJson.h>
#include "light_mqtt.h"

#if defined(ETL_ESP8266) || defined(ETL_ESP32)

namespace klight
{
    // Статический указатель для callback'ов (лямбда без захвата не хранит this)
    static web_manager* s_manager = nullptr;

    static void on_settings_requested()
    {
        if (s_manager) s_manager->request_settings();
    }

    static void on_content_requested()
    {
        if (s_manager) s_manager->request_content();
    }

    // Конфигурация по умолчанию: имя хоста и точка доступа под проект,
    // а не библиотечные espdevice / ESP_Device_AP
    static etl::webui::server_config_t make_default_config()
    {
        etl::webui::server_config_t cfg;
        cfg.set_hostname("kitchenlight");
        strncpy(cfg.ap_ssid, "KitchenLight", sizeof(cfg.ap_ssid) - 1);
        return cfg;
    }

    etl::webui::device_info_t make_device_info()
    {
        etl::webui::device_info_t info;
        info.name = "Кухня, рабочая зона";
        info.description = String("v") + KL_VERSION_STRING;
        info.icon_svg = LIGHT_DEVICE_ICON_SVG;
        return info;
    }

    // ============================================================================
    // light_server
    // ============================================================================

    light_server::light_server(light_control& light,
                               const etl::optional<etl::webui::server_config_t>& cfg)
        : etl::webui::web_server_base_t(cfg)
        , m_light(light)
    {
    }

    void light_server::start_http_server()
    {
        Serial.println(F("[Light] starting HTTP server"));

        m_server = etl::make_shared<etl_web_server_t>(get_port());
        setup_http_routes();
        m_server->begin();

        Serial.printf("[Light] HTTP started on port %u\n", (unsigned)get_port());
    }

    void light_server::stop_http_only()
    {
        // Wi-Fi не трогаем: точка доступа и соединение остаются
        if (m_server) {
            m_server->stop();
            m_server.reset();
        }
        m_initialized = false;
        Serial.println(F("[Light] HTTP stopped, WiFi kept"));
    }

    void light_server::start_http_only()
    {
        start_http_server();
        m_initialized = true;
        Serial.printf("[Light] HTTP re-started, heap=%u\n", (unsigned)ESP.getFreeHeap());
    }

    void light_server::stop()
    {
        if (m_subscription.has_value()) {
            m_light.settings().unsubscribe(*m_subscription);
            m_subscription.reset();
        }

        stop_http_only();
        etl::webui::web_server_base_t::stop();
    }

    void light_server::on_settings_changed(etl::settings::sender_id source)
    {
        // Своё изменение не применяем повторно — иначе получим «эхо»
        if (source == etl::settings::sender_id::webui) return;

        Serial.printf("[Light] settings changed by source %d, applying\n", static_cast<int>(source));
        m_light.apply_from_settings();
        m_update_ui = true;
        m_update_ui_at = millis();
    }

    void light_server::setup_http_routes()
    {
        m_server->on("/", HTTP_GET, [this]() { handle_root(); });
        m_server->on("/api/status", HTTP_GET, [this]() { handle_api_status(); });
        m_server->on("/api/state", HTTP_GET, [this]() { handle_api_state(); });
        m_server->on("/api/control", HTTP_POST, [this]() { handle_api_control(); });
        m_server->on("/api/settings", HTTP_POST, [this]() { handle_api_settings(); });
        m_server->on("/api/config", HTTP_GET, [this]() { handle_api_config(); });
        m_server->on("/api/device_info", HTTP_GET, [this]() { handle_api_device_info(); });
        m_server->on("/api/ui_config", HTTP_GET, [this]() { handle_api_ui_config(); });

        // Браузер сам просит иконки — отвечаем «нет контента», чтобы не сыпать 404
        auto no_content = [this]() { m_server->send(204, "text/plain", ""); };
        m_server->on("/favicon.ico", HTTP_GET, no_content);
        m_server->on("/apple-touch-icon.png", HTTP_GET, no_content);
        m_server->on("/apple-touch-icon-precomposed.png", HTTP_GET, no_content);
    }

    void light_server::handle_root()
    {
        m_server->sendHeader("Cache-Control", "no-cache");
        m_server->send_P(200, "text/html", LIGHT_WEBUI_HTML);
    }

    void light_server::handle_api_status()
    {
        JsonDocument doc;

        // Поля названы так, как их ожидает страница: wifi = ap/sta, mqtt = connected/...
        doc["wifi"] = is_connected() ? "sta" : "ap";
        doc["mqtt"] = klight::mqtt_is_connected() ? "connected" : "disconnected";
        doc["mode"] = get_mode();
        doc["ip"] = get_ip_address();
        doc["hostname"] = get_hostname();
        doc["uptime_ms"] = millis();

        String response;
        serializeJson(doc, response);
        m_server->send(200, "application/json", response);
    }

    void light_server::handle_api_state()
    {
        m_server->sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");

        JsonDocument doc;
        // Флаг «было внешнее изменение» живёт не дольше 5 с: если клиент не опросил
        // состояние, флаг не должен запирать отправку навсегда
        const bool update_pending = m_update_ui && (millis() - m_update_ui_at < 5000);
        m_update_ui = false;

        doc["power"] = m_light.is_active();
        doc["brightness"] = m_light.brightness_percent();
        doc["update"] = update_pending;

        String response;
        serializeJson(doc, response);
        m_server->send(200, "application/json", response);
    }

    void light_server::handle_api_control()
    {
        if (!m_server->hasArg("plain")) {
            send_error_response("No data provided");
            return;
        }

        JsonDocument doc;
        if (deserializeJson(doc, m_server->arg("plain"))) {
            send_error_response("Invalid JSON");
            return;
        }

        // Значения пишутся в настройки с источником webui:
        // подписчик на свои же изменения не срабатывает
        if (doc["power"].is<bool>()) {
            m_light.set_active(doc["power"].as<bool>(), etl::settings::sender_id::webui);
        }

        if (doc["brightness"].is<float>() || doc["brightness"].is<int>()) {
            m_light.set_brightness_percent(doc["brightness"].as<float>(), etl::settings::sender_id::webui);
        }

        JsonDocument resp;
        resp["success"] = true;
        resp["power"] = m_light.is_active();
        resp["brightness"] = m_light.brightness_percent();

        String response;
        serializeJson(resp, response);
        m_server->send(200, "application/json", response);
    }

    void light_server::handle_api_settings()
    {
        // Сначала отвечаем клиенту, потом переключаем сервер из tick()
        send_success_response("Switching to settings server");
        schedule_settings_cb();
    }

    void light_server::handle_api_config()
    {
        JsonDocument doc;

        doc["device_name"] = m_device_info.name;
        doc["device_description"] = m_device_info.description;

        if (m_config.has_value()) {
            doc["hostname"] = m_config->get_hostname();
            doc["ap_ssid"] = m_config->get_ap_ssid();
            doc["port"] = m_config->port;
        }

        doc["ui_config_initialized"] = m_ui_config.has_value();
        if (m_ui_config.has_value()) {
            doc["language"] = m_ui_config->get_language();
            doc["dark_theme"] = m_ui_config->is_dark_theme();
            doc["large_font"] = m_ui_config->is_large_font();
            doc["use_bold_values"] = m_ui_config->is_use_bold_values();
        }

        String response;
        serializeJson(doc, response);
        m_server->send(200, "application/json", response);
    }

    void light_server::handle_api_device_info()
    {
        JsonDocument doc;
        doc["name"] = m_device_info.name;
        doc["description"] = m_device_info.description;
        doc["icon_svg"] = LIGHT_DEVICE_ICON_SVG;

        String response;
        serializeJson(doc, response);
        m_server->send(200, "application/json", response);
    }

    void light_server::handle_api_ui_config()
    {
        JsonDocument doc;

        if (m_ui_config.has_value()) {
            doc["language"] = m_ui_config->get_language();
            doc["dark_theme"] = m_ui_config->is_dark_theme();
            doc["large_font"] = m_ui_config->is_large_font();
            doc["use_bold_values"] = m_ui_config->is_use_bold_values();
        }

        String response;
        serializeJson(doc, response);
        m_server->send(200, "application/json", response);
    }

    // ============================================================================
    // light_settings_server
    // ============================================================================

    light_settings_server::light_settings_server(const etl::webui::server_config_t& cfg)
        : etl::webui::server_setup(cfg)
    {
    }

    void light_settings_server::stop_http_only()
    {
        if (m_server) {
            m_server->stop();
            m_server.reset();
        }
        m_initialized = false;
        Serial.println(F("[Setup] HTTP stopped, WiFi kept"));
    }

    void light_settings_server::start_http_only()
    {
        start_http_server();
        m_initialized = true;
        Serial.println(F("[Setup] HTTP started"));
    }

    // ============================================================================
    // web_manager
    // ============================================================================

    web_manager::web_manager(light_control& light, const etl::webui::device_info_t& device_info)
        : m_light(light)
        , m_device_info(device_info)
    {
        s_manager = this;
    }

    web_manager::~web_manager()
    {
        if (s_manager == this) s_manager = nullptr;
    }

    void web_manager::ensure_servers()
    {
        if (m_content && m_settings) return;

        etl::webui::server_config_t cfg = make_default_config();
        if (auto saved = etl::webui::settings::load_wifi_config(); saved) {
            cfg = *saved;
        }

        m_content = etl::make_shared<light_server>(m_light, cfg);
        m_content->set_device_info(m_device_info);
        m_content->set_on_settings_callback(&on_settings_requested);

        m_settings = etl::make_shared<light_settings_server>(cfg);
        m_settings->set_device_info(m_device_info);   // иначе страница настроек покажет "ESP Device v1.0.0"
        m_settings->set_on_content_callback(&on_content_requested);

        if (m_wifi) {
            m_content->set_wifi_manager(m_wifi);
            m_settings->set_wifi_manager(m_wifi);
        }
    }

    bool web_manager::start(bool settings_mode)
    {
        // Хранилище настроек webui нужно инициализировать ДО менеджера Wi-Fi:
        // иначе он не увидит файл и возьмёт библиотечные имена espdevice / ESP_Device_AP
        etl::webui::settings::init_wifi_config(make_default_config(), false);

        // Настройки интерфейса тоже нужно создать, иначе страница настроек пустая,
        // а сохранение темы/языка молча ничего не делает
        etl::webui::ui_config_t ui_defaults;
        ui_defaults.set_language("ru");
        etl::webui::settings::init_ui_config(ui_defaults, false);

        etl::webui::server_config_t cfg = make_default_config();
        if (auto saved = etl::webui::settings::load_wifi_config(); saved) {
            cfg = *saved;
        }

        if (strncmp(cfg.ap_ssid, "ESP_Device_", 11) == 0 || cfg.ap_ssid[0] == '\0') {
            cfg.set_hostname("kitchenlight");
            strncpy(cfg.ap_ssid, "KitchenLight", sizeof(cfg.ap_ssid) - 1);
            etl::webui::settings::save_wifi_config(cfg);
            Serial.println(F("[WebManager] AP name and hostname set to project defaults"));
        }

        if (!m_wifi) {
            etl::webui::server_config_t cfg;
            if (auto saved = etl::webui::settings::load_wifi_config(); saved) {
                cfg = *saved;
            }
            m_wifi = etl::make_shared<etl::wifi::manager>(cfg);
        }

        if (!m_wifi->begin()) {
            Serial.println(F("[WebManager] WiFi manager begin() failed"));
            return false;
        }

        ensure_servers();

        if (settings_mode) {
            activate_settings();
        } else {
            activate_content();
        }
        return true;
    }

    void web_manager::tick()
    {
        if (m_wifi) m_wifi->tick();

        handle_pending_switch();

        if (m_settings_active) {
            if (m_settings) m_settings->tick();
        } else if (m_content) {
            m_content->tick();
        }
    }

    void web_manager::request_settings() { m_settings_requested = true; }
    void web_manager::request_content()  { m_content_requested = true; }

    void web_manager::handle_pending_switch()
    {
        if (m_settings_requested) {
            m_settings_requested = false;
            activate_settings();
        } else if (m_content_requested) {
            m_content_requested = false;
            activate_content();
        }
    }

    void web_manager::activate_content()
    {
        if (!m_content) return;

        if (m_settings_active && m_settings) {
            m_settings->stop_http_only();
            delay(100);   // дать сокету закрыться, прежде чем занять порт заново
        }

        m_content->load_settings();
        m_content->start_http_only();

        m_settings_active = false;
        Serial.println(F("[WebManager] content server active"));
    }

    void web_manager::activate_settings()
    {
        if (!m_settings) return;

        if (!m_settings_active && m_content) {
            m_content->stop_http_only();
            delay(100);
        }

        m_settings->load_settings();
        m_settings->start_http_only();

        m_settings_active = true;
        Serial.println(F("[WebManager] settings server active"));
    }

} // namespace klight

#endif
