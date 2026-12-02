/*
    Главный класс управления светом
*/

#pragma once 
#include "Arduino.h"
#include "etl/etl_led.h"
#include "etl/etl_memory.h"
#include "etl/etl_settings.h"
#include "settings.h"

class light_control
{
public:
    light_control(etl::shared_ptr<etl::led> led, uint32_t fade_toggle_duration = 1000);
    virtual ~light_control() = default;

    virtual bool init(int pwm_channel, uint32_t frequency, uint8_t resolution);
    virtual bool restore();   // применить сохранённые настройки: питание и яркость
    virtual bool tick();      // call in loop(), true - fade timer finished

    virtual bool is_active() const;
    virtual void set_active(bool state, etl::settings::sender_id source = etl::settings::sender_id::system);

    virtual float brightness() const;            // 0..1 — для плавного изменения
    virtual float brightness_percent() const;    // 0..100 — как в веб-интерфейсе и топиках
    virtual void set_brightness(float brightness_value, etl::settings::sender_id source = etl::settings::sender_id::system);      // 0..1
    virtual void set_brightness_percent(float percent, etl::settings::sender_id source = etl::settings::sender_id::system);       // 0..100

    virtual bool power_on_start() const;          // восстанавливать питание после перезагрузки
    virtual void set_power_on_start(bool value);

    // Доступ к настройкам: нужен веб-интерфейсу и MQTT для подписки на изменения
    etl::settings::data<settings::kitchen_light_t>& settings() { return _settings; }

    // Применить настройки к железу без записи в файл (внешнее изменение)
    virtual void apply_from_settings();

    virtual void welcome_blink(); // отладочное мигание 

protected:
    virtual void fade_to(float brightness); // Плавное изменение яркости от текущего значения до указанного

private:
    bool    _state = false;    // Включен свет или нет
    etl::settings::data<settings::kitchen_light_t> _settings;   // Сохранение настроек в постоянной памяти

    etl::shared_ptr<etl::led> _led;
    uint32_t    _fade_toggle_duration = 1000; // ms, Время полного цикла переключения
};
