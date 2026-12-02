#pragma once
// Настройки проекта с сохранением в постоянной памяти (LittleFS через etl::settings::data)
//
// Значения специально совпадают с форматом топиков wqtt.ru / Алисы:
//   power      — 0/1
//   brightness — 0..100 (float, шаг 1.0)

#include <Arduino.h>
#include <FileData.h>
#include <LittleFS.h>

namespace settings
{
    const String kitchen_light_path = "/kitchen_light.cfg";
    const uint16_t kitchen_light_update_delay = 30000;  // 30s

    struct kitchen_light_t
    {
        bool  power                  = false;   // Состояние питания: false - выключено
        float brightness             = 100.0f;  // Яркость, 0..100 %
        bool  restore_power_on_start = true;    // Восстанавливать питание после перезагрузки

        // Сброс к значениям по умолчанию
        void clear() {
            power = false;
            brightness = 100.0f;
            restore_power_on_start = true;
        }

        void trace() {
            Serial.println("=== kitchen_light_t settings ===");
            Serial.printf("power                  = %s\n", power ? "ON" : "OFF");
            Serial.printf("brightness             = %g %%\n", brightness);
            Serial.printf("restore_power_on_start = %s\n", restore_power_on_start ? "YES" : "NO");
            Serial.println("========================");
        }
    };
}// settings
