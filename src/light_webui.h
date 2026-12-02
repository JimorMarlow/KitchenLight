#pragma once
/**
 * @file light_webui.h
 * @brief Веб-интерфейс KitchenLight: сервер контента, сервер настроек и менеджер
 *
 * Схема взята из Moonshine: Wi-Fi поднимает один `etl::wifi::manager`,
 * а переключение content <-> settings делается только по HTTP
 * (`stop_http_only()` / `start_http_only()`), без переинициализации сети.
 */

#include "etl/etl_defines.h"   // ETL_ESP32 / ETL_ESP8266
#include "etl/etl_webui.h"     // server_setup, etl_web_server_t
#include "etl/etl_webui_base.h"
#include "etl/etl_settings.h"
#include "etl/etl_memory.h"
#include "etl/etl_optional.h"

#include "light_control.h"
#include "light_webui_html.h"
#include "version.h"

#if defined(ETL_ESP8266) || defined(ETL_ESP32)

namespace klight
{
    // Информация об устройстве для страницы и API
    etl::webui::device_info_t make_device_info();

    /**
     * @brief Сервер контента: страница управления лампой и её API
     */
    class light_server : public etl::webui::web_server_base_t
    {
    public:
        explicit light_server(light_control& light,
                              const etl::optional<etl::webui::server_config_t>& cfg = {});
        virtual ~light_server() = default;

        /**
         * @brief Остановить только HTTP, Wi-Fi не трогать
         */
        void stop_http_only();

        /**
         * @brief Поднять только HTTP (Wi-Fi уже работает)
         */
        void start_http_only();

        bool is_http_started() const { return m_initialized; }

    protected:
        void start_http_server() override;
        void stop() override;

        void setup_http_routes();
        void handle_root();
        void handle_api_status();
        void handle_api_state();
        void handle_api_control();
        void handle_api_settings();
        void handle_api_config();
        void handle_api_device_info();
        void handle_api_ui_config();

    private:
        light_control& m_light;

        // Подписка на изменения настроек: нужно, чтобы внешние изменения
        // (позже MQTT) применялись к железу, а UI узнавал, что пора обновиться
        etl::optional<etl::settings::subscription> m_subscription;
        volatile bool m_update_ui = false;
        uint32_t m_update_ui_at = 0;   ///< когда было внешнее изменение (для таймаута флага)

        void on_settings_changed(etl::settings::sender_id source);
    };

    /**
     * @brief Сервер настроек: библиотечный server_setup + управление только HTTP
     */
    class light_settings_server : public etl::webui::server_setup
    {
    public:
        explicit light_settings_server(const etl::webui::server_config_t& cfg);
        virtual ~light_settings_server() = default;

        void stop_http_only();
        void start_http_only();

        bool is_http_started() const { return m_initialized; }
    };

    /**
     * @brief Менеджер серверов: держит Wi-Fi и переключает content <-> settings
     */
    class web_manager
    {
    public:
        web_manager(light_control& light, const etl::webui::device_info_t& device_info);
        virtual ~web_manager();

        /**
         * @brief Поднять Wi-Fi и первый сервер
         * @param settings_mode true — сразу сервер настроек (кнопка при старте)
         */
        bool start(bool settings_mode = false);

        /**
         * @brief Вызывать в loop(): обслуживание Wi-Fi, клиентов и отложенных переключений
         */
        void tick();

        void request_settings();
        void request_content();
        void handle_pending_switch();

        etl::shared_ptr<light_server> content() const { return m_content; }
        etl::shared_ptr<light_settings_server> settings() const { return m_settings; }
        bool is_settings_active() const { return m_settings_active; }

    private:
        light_control& m_light;
        etl::webui::device_info_t m_device_info;

        etl::shared_ptr<etl::wifi::manager> m_wifi;
        etl::shared_ptr<light_server> m_content;
        etl::shared_ptr<light_settings_server> m_settings;

        bool m_settings_active = false;
        volatile bool m_settings_requested = false;
        volatile bool m_content_requested = false;

        void ensure_servers();
        void activate_content();
        void activate_settings();
    };

} // namespace klight

#endif
