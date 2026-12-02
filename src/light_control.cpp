#include "light_control.h"
#include "etl/etl_utility.h"

light_control::light_control(etl::shared_ptr<etl::led> led, uint32_t fade_toggle_duration /*= 1000*/)
: _settings(settings::kitchen_light_path, settings::kitchen_light_update_delay)
, _led(led)
, _fade_toggle_duration(fade_toggle_duration)
{
}

bool light_control::init(int pwm_channel, uint32_t frequency, uint8_t resolution)
{
    _settings.init();
    if(_led)
    {
        _led->init_pwm(pwm_channel, frequency, resolution);
        return true;
    }
    return false;
}

bool light_control::restore()
{
    // power_on_start == false — после перезагрузки свет всегда выключен
    auto saved = _settings.get();
    _state = saved.restore_power_on_start ? saved.power : false;

    fade_to(is_active() ? brightness() : 0.0);
    return true;
}

bool light_control::tick() // true - fade timer finished
{
    _settings.tick();

    if(_led) return _led->tick();
    return false;
}

bool light_control::is_active() const { return _state; }

void light_control::set_active(bool state, etl::settings::sender_id source) 
{ 
    _state = state;

    // Питание сохраняем вместе с яркостью: это же значение уходит в топик state
    auto data = _settings.get();
    data.power = state;
    _settings.set(data, source);

    // включить свет до уровня brightness()
    fade_to(is_active() ? brightness() : 0.0);
}

float light_control::brightness() const { 
    return _settings.get().brightness / 100.0f;
}

float light_control::brightness_percent() const {
    return _settings.get().brightness;
}

void light_control::set_brightness(float brightness_value, etl::settings::sender_id source)
{
    set_brightness_percent(brightness_value * 100.0f, source);
}

void light_control::set_brightness_percent(float percent, etl::settings::sender_id source)
{
    auto data = _settings.get();
    data.brightness = etl::clamp<float>(percent, 0.0f, 100.0f);
    _settings.set(data, source);

    if(is_active()) {
        fade_to(brightness());
    }
}

bool light_control::power_on_start() const {
    return _settings.get().restore_power_on_start;
}

void light_control::set_power_on_start(bool value) {
    auto data = _settings.get();
    data.restore_power_on_start = value;
    _settings.set(data);
}

void light_control::apply_from_settings()
{
    // Внешнее изменение (webui/MQTT уже записали настройки) — только применить к железу
    auto saved = _settings.get();
    _state = saved.power;

    fade_to(is_active() ? brightness() : 0.0);
}

void light_control::fade_to(float brightness)
{
     // Плавное изменение яркости от текущего значения до указанного
     if(_led)
     {
        float cur_brightness = _led->get_brightness();
        float delta = fabsf(brightness - cur_brightness);
        uint32_t duration = static_cast<uint32_t>(_fade_toggle_duration * delta);

        etl::vector<etl::led::fade_t> brigtness_points;
        brigtness_points.push_back({0, cur_brightness});
        brigtness_points.push_back({int(duration), brightness});
        _led->fade(brigtness_points);
     }
}

void light_control::welcome_blink() // отладочное мигание 
{
    if(_led)
    {
        float cur = _led->get_brightness();
        etl::led::fade_t welcome_blink[] = {{0, cur}, {500, 1.0}, {1000, 0.0}, {2000, cur}};
        _led->fade(welcome_blink);
    }
}
