# История работ: переход KitchenLight на ETL 2.x и core 3.x

Заполняется по ходу выполнения задачи `task_upgrade_to_etl2x.md`.

## 2026-12-02

### Этап 0. Исходное состояние (до правок)

Сборка `pio run` на состоянии до изменений — SUCCESS:

- platform: `espressif32` **без версии**, фактически разрешилась в **8.0.0** (Arduino core 3.3.12);
- `lib_deps`: `https://github.com/JimorMarlow/etl@^1.1.5`, в `.pio/libdeps/esp32c3/ETL`
  фактически **ETL 1.1.5**;
- RAM: 15 444 байт (4.7%), Flash: 331 120 байт (25.3%);
- версия проекта: `version.h` = 0.2.2, `package.json` = 0.2.2, README — история до 0.2.2.

**Важное уточнение к плану.** План исходил из `etl@^0.9.8` и core 2.x. Фактически проект уже
был на ETL 1.1.5 и на core 3.3.12: caret `^0.9.8` в своё время не разрешался (в репозитории
не было тегов), и PlatformIO брал HEAD ветки. Поэтому переход — 1.1.5 → 2.0.0, без «прыжка
через поколения», а платформу достаточно закрепить явно.

### Этап 1. Платформа

- `platform = espressif32` → `espressif32 @ ^8.0.0` в `[env:esp32c3]`.
- Сборка: SUCCESS, размеры не изменились (платформа и так была 8.0.0).

### Этап 2. ETL 2.0.0

- `https://github.com/JimorMarlow/etl@^1.1.5` → `https://github.com/JimorMarlow/ETL@^2.0.0`.
- Сборка: **SUCCESS без единой правки кода**. В `.pio/libdeps/esp32c3/ETL/src/etl/etl_version.h`
  подтверждено 2.0.0.
- Почему правок не потребовалось: проект использует только `etl::settings::data<T>`
  (`init`/`tick`/`get`/`set`), `etl::led`, `etl::shared_ptr`, `etl::clamp`, `etl::vector` —
  все они в 2.0.0 сохранили сигнатуры. Подписок (`subscribe`/`sender_id`) в проекте нет,
  а именно их и задел рефакторинг `notify`.

Размеры после перехода (совпадают с исходными):

- RAM: 15 444 байт (4.7%), Flash: 331 120 байт (25.3%).

### Этап 3. Настройки и файловая система

- `etl::settings::data<kitchen_light_t>`: `init()`, `tick()`, `get()`, `set(data)` — сигнатуры
  в 2.0.0 те же, правок не потребовалось.
- `FileData`/`LittleFS` подключаются как раньше, через `etl_settings.h` и `FileData.h`.
- Формат `/kitchen_light.cfg` не менялся (структура `kitchen_light_t` — один `float`).

### Этап 4. PWM и плата

- `etl::led::init_pwm(LIGHT_CHANNEL, LIGHT_FREQUENCY, LIGHT_RESOLUTION)` собирается на core 3.x:
  внутри ETL используется `ledcAttach`/`ledcWrite`/`ledcDetach`.
- Проверка на живой плате: светодиодная лента и кнопка пока не подключены, поэтому проверено
  только, что прошивка стартует и не падает.

### Этап 5. Приёмка

- `src/version.h`: 0.2.2 → **0.2.3** (PATCH: изменения только в зависимостях, поведение то же),
  `sync_version.py` обновил `package.json`.
- Сборка `esp32c3`: SUCCESS, RAM 15 444 (4.7%), Flash 331 120 (25.3%).
- Раздел `#### 0.2.3` добавлен в README.

### Открытые вопросы

- Светодиодная лента и кнопка не подключены — проверка яркости, плавности и `welcome_blink()`
  остаётся на потом, когда появится аппарат.
- Датчик VL53L0X: в `setup()` при отсутствии сенсора печатается «Failed to detect and initialize
  sensor!», но `startContinuous()` вызывается в любом случае — поведение прежнее, не менялось.

## Задача Б, этап Б0. Инвентаризация light_* в ETLTest (2026-12-02)

### Состав кода

| Файл | Размер | Роль |
|---|---|---|
| `light_webui.h` | 10.7 КБ | `kitchen_light_t` (power, brightness 1..100, restore_power_on_start), `data::app()`, `light_control_server` |
| `light_webui.cpp` | 25.1 КБ | 586 строк: `begin()`, подключение WiFi, HTTP-обработчики, mDNS |
| `light_webui_html.h` | 22.4 КБ | страница в PROGMEM (CSS + JS + разметка), слайдер яркости `min=5 max=100` |
| `light_webui_mgr.h` | 8.5 КБ | `web_manager`: создание content/settings серверов, factory reset |
| `light_mqtt.h/.cpp` | 14.5 КБ | MQTT wqtt.ru + Алиса (черновик, в Б1 не входит) |

### Маршруты

`/`, `/favicon.ico`, `/apple-touch-icon.png`, `/apple-touch-icon-precomposed.png`,
`/api/status`, `/api/config`, `/api/device_info`, `/api/ui_config`, `/api/state`,
`/api/control` (POST), `/api/settings` (POST). Заглушек и TODO в обработчиках нет —
все реализованы.

### Что выяснено (проблемы для Б1)

1. **Своя модель WiFi.** Сервер сам вызывает `WiFi.begin()` с блокирующим циклом до 10 с,
   при неудаче поднимает AP (`connect_from_saved_config`, строки 196–253). В Moonshine та же
   задача решена через `etl::wifi::manager` — неблокирующе и без переинициализации.
2. **Переключение серверов рвёт Wi-Fi.** `light_webui_mgr` вызывает базовые
   `start_settings()` / `start_content()`, а они переинициализируют Wi-Fi. В Moonshine это
   обошли (`web-ui.cpp:60-87`: свои `activate_*` через `*_http_only()`), потому что иначе
   точка доступа гаснет и клиент отваливается.
3. **«Эхо» — рабочий, но хрупкий.** `m_update_UI` ставится в `on_settings_changed`, отдаётся
   в `/api/state` полем `update` и сбрасывается при чтении. Таймаута нет: если клиент не
   опросит состояние, флаг останется стоять.
4. **Единицы яркости.** В UI — проценты 5..100, в `light_control` KitchenLight — доли 0..1
   (`fade_to`). На границе нужно преобразование, иначе яркость будет битой.
5. **`kitchen_light_t::operator=`** написан вручную — это источник `-Wdeprecated-copy`,
   который виден в сборках.
6. **mDNS** инициализируется вручную в `start_http_server`, а в ETL 2.0 базовый
   `web_server_base_t` делает это сам через `wifi::manager` — двойная инициализация.

### Вывод

Переносить как есть нельзя: вместе со страницей и API перетащим известную проблему
с разрывом Wi-Fi при переключении на сервер настроек. Для Б1 берём **страницу, API и
сервер контента**, а сетевую часть приводим к модели Moonshine (`etl::wifi::manager`,
неблокирующее переключение через `*_http_only()`).
## Задача Б, шаг Б1.1. Сохранение настроек (2026-12-02)

- В `light_control.h` `USE_SETTINGS` был закомментирован — настройки не сохранялись вообще
  (яркость жила в `_brightness`, питания в настройках не было). Включено.
- `settings::kitchen_light_t`: `power`, `brightness` (0..100 %, как в топиках wqtt.ru и Алисы),
  `restore_power_on_start`; ручной `operator=` убран — он был источником `-Wdeprecated-copy`.
- `light_control`: хранение в процентах, `fade_to` в долях; `set_active()` сохраняет питание;
  добавлены `restore()`, `brightness_percent()`, `set_brightness_percent()`,
  `power_on_start()` / `set_power_on_start()`.
- `main.cpp`: вместо `light.set_brightness(1.0)` вызывается `light.restore()`.
- Сборка: RAM 15 684 (+240 к 15 444), Flash 377 972 (+46.8 КБ — подтянулись FileData/LittleFS).
- На плате: стартует, `restore()` применил яркость 100 % и питание OFF, `/kitchen_light.cfg` создаётся.
- Версия: 0.2.3 → **0.3.0** (MINOR, новая функция).
## Задача Б, шаг Б1.2. Перенос webui (2026-12-02)

Перенесено из ETLTest, но с переписанной сетевой частью:

- `src/light_webui_html.h` — страница перенесена как есть, кроме одной правки:
  `LIGHT_DEVICE_ICON_SVG` стал `inline const char* const`, иначе при включении заголовка
  в два .cpp получалось `multiple definition`.
- `src/light_webui.{h,cpp}` — новое: `klight::light_server` (страница + API),
  `klight::light_settings_server` (обёртка над `server_setup`), `klight::web_manager`.
  Модель сети — как в Moonshine: один `etl::wifi::manager`, переключение
  `stop_http_only()` / `start_http_only()`, Wi-Fi не переинициализируется.
- API: `/`, `/api/status`, `/api/state`, `/api/control` (POST), `/api/settings` (POST),
  `/api/config`, `/api/device_info`, `/api/ui_config`, иконки отвечают 204.
- Настройки пишутся через `light_control::set_active()` / `set_brightness_percent()`;
  подписка на изменения извне (`on_settings_changed`) применяет их к железу и ставит
  флаг для UI — заготовка под защиту от «эха» (Б3).
- `light_control`: добавлены `settings()` (доступ для подписки) и `apply_from_settings()`.
- Имя по умолчанию: точка доступа `KitchenLight`, mDNS `kitchenlight.local`.

### Проблема с размером прошивки

С webui прошивка выросла с 377 972 до 1 261 845 байт: подтянулись `WebServer`, mDNS и TLS.
В штатной схеме разделов (app 1.25 МБ) оставалось 4 % — на MQTT не хватило бы.
Добавлена схема `partitions/esp32c3_spiffs.csv` (как в ETLTest): app 1.9 МБ, LittleFS 320 КБ.

Итог сборки: RAM 41 008 (12.5%), Flash 1 261 845 (66.4%).

### Проверка на плате

Прошито. В консоли: `AP started, IP: 192.168.4.1`, `mDNS initialized`,
`[Light] HTTP started on port 80`, `[WebManager] content server active`.
Проверка страницы с телефона — за пользователем (Б2).
### Имена точки доступа и mDNS

Первые прогоны поднимали `ESP_Device_AP` / `espdevice`: менеджер Wi-Fi читает конфиг из LittleFS
сам, а хранилище `etl::webui::settings` не было инициализировано, поэтому и чтение, и запись
возвращали пусто. Исправлено: в `web_manager::start()` сначала `init_wifi_config(...)`, затем
чтение конфига; если `ap_ssid` остался библиотечным (`ESP_Device_*`), имя хоста и SSID
переписываются на `kitchenlight` / `KitchenLight`. Wi-Fi креды не трогаются.

Проверено в консоли: `start_ap() SSID: KitchenLight`, `init_mdns() hostname: kitchenlight`.
### Исправление после проверки 0.4.0 (2026-12-02)

Замечания пользователя и причины:

1. Страница настроек показывала «ESP Device v1.0.0», без иконки и описания проекта.
   Причина: `server_setup` берёт свой `device_info_t` с библиотечными значениями
   (`etl_webui_settings.h:45`), а мы задавали устройство только серверу контента.
   Исправлено: `m_settings->set_device_info(m_device_info)`.
2. Настройки интерфейса (язык, тема, шрифт) не отображались, пока не переключишь EN/RU.
   Причина: хранилище `ui_config` не инициализировалось — чтение возвращало пусто.
   Исправлено: `init_ui_config(ui_defaults, false)` в начале `web_manager::start()`,
   язык по умолчанию — `ru`.
3. Тема/шрифт/жирность не сохранялись после перезагрузки — следствие пункта 2:
   запись в неинициализированное хранилище молча не работала.

Проверено в консоли после перепрошивки:
`init_wifi_config() result: OK`, `init_ui_config() result: OK`, `ap_ssid = KitchenLight`,
`wifi_ssid = FIREFLY` (устройство уходит в локальную сеть), `mDNS hostname: kitchenlight`.
## Задача Б, шаг Б3. Защита от «эха» (2026-12-02)

Что уже было в странице: `lastExternalUpdate` + `EXTERNAL_LOCK_MS = 300` — после внешнего
изменения страница 300 мс не отправляет своё состояние. Плюс опрос раз в 2 с сравнивает
значения и обновляет UI только при расхождении.

Что добавлено на сервере:

- подписка на настройки игнорирует источник `webui` — собственные изменения страницы
  не возвращаются к ней как «внешние»;
- флаг `update` в `/api/state` живёт не дольше 5 секунд (`m_update_ui_at`), чтобы
  «забытый» флаг не запирал отправку;
- `/api/status` отдаёт `wifi` (`ap`/`sta`) и `mqtt` — ровно те имена, что читает страница;
- `/api/device_info` отдаёт `icon_svg`, иначе на странице управления не было иконки.

Версия 0.4.2, сборка: RAM 41 008 (12.5%), Flash 1 265 779 (66.6%).