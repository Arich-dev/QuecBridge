# QuecBridge — Quectel EC200A вместо модема Pixel 8a

Эксперимент на Pixel 8a (akita, Android 17, SDK 37, ARM64) с неисправным штатным модемом. Внешний EC200A подключён по USB OTG. Android видит SIM и мобильную сеть через Radio HAL. Проверены исходящий звонок с двусторонним звуком на громкой связи и LTE с подтверждённым доступом в интернет. Входящие, экстренные вызовы, VoLTE и работа после перезагрузки не проверены. Не полагайтесь на сборку для экстренной связи.

## Перед началом

Нужны работающий KernelSU (проверено с 3.3.1), root, ADB по Wi-Fi и **уже действующая защита от запуска неисправного Exynos**. На тестовом устройстве SELinux был Permissive, что снижает безопасность. Модуль не меняет SELinux, не прошивает разделы и не устанавливает защиту. Если штатный модем при запуске вызывает kernel panic, без проверенной защиты эксперимент опасен.

В этой конфигурации защита находится в `/data/adb/service.d/kill_modem.sh`. Одного файла недостаточно. Перед запуском включите авиарежим и проверьте в root-оболочке:

```sh
getprop ro.product.device
getprop ro.build.version.sdk
settings get global airplane_mode_on
test ! -d /sys/module/cpif_page && echo OK
for s in cpboot-daemon ril-daemon init.shared_modem_platform vendor.modem_ml_svc_sit RFS-daemon DM-daemon BIP-Channel-Manager liboemservice_proxy_default; do
    echo "$s $(getprop init.svc.$s)"
done
```

Ожидаются akita, 37, 1, OK и stopped для всех служб. При расхождении остановитесь. Код проверяет эти условия при работе и пытается остановить вновь запущенные штатные службы. Это не гарантия защиты ядра.

## Подключение EC200A

Номера площадок голого модуля по Quectel EC200A Series Hardware Design v1.1. Сверьте ревизию, ориентацию и схему своей платы. Паяйте без питания.

| Сигнал | Площадки | Подключение |
|---|---|---|
| VBAT_RF / VBAT_BB | 57, 58 / 59, 60 | Стабилизированные 3,8 В, общий GND, запас на импульсы тока. Диапазон 3,4–4,5 В |
| USB_DP / USB_DM | 69 / 70 | D+ / D−, короткая пара |
| USB_VBUS | 71 | 5 В от USB для обнаружения подключения |
| PWRKEY | 21 | Управление включением по схеме производителя |
| ANT_MAIN | 49 | Подходящая LTE-антенна, 50 Ом |
| USIM_VDD / DATA / CLK / RST | 14 / 15 / 16 / 17 | SIM C1 / C7 / C3 / C2, C5 на GND |
| USIM_DET | 13 | Датчик карты, логика зависит от прошивки |

Не подавайте 5 В на VBAT. Рассчитайте питание на пики RF до 2 А плюс базовая часть до 0,8 А. Используйте развязку и защиту SIM по референсной схеме. Подключите антенну до включения передатчика. Питание SIM выдаёт модем. При замене SIM безопаснее выключить модем.

Нужна уже настроенная USB-композиция с ECM, AT и двусторонним USB Audio 8 кГц. Настройка прошивки зависит от варианта EC200A. Проверка на телефоне:

```sh
lsusb
ls /sys/bus/usb/devices/*/net/
cat /proc/asound/card*/usbid
cat /proc/asound/card*/stream0
```

Ожидаются 2c7c:6005, usb0, два направления 8000 Hz и интерфейс Mobile AT Interface 1.3 с bulk 86/0f. На другой композиции запуск может не пройти.

## Установка

1. Скачайте [релиз](https://github.com/Arich-dev/QuecBridge/releases/tag/v0.1.2) и `pack.py` из этого тега. Нужна пара ARM64 `libril.so` и `libreference-ril.so` из пакета Quectel Android RIL V4.7 AIDL3. Получите её у Quectel или поставщика модуля. Оба файла должны быть из одной сборки. Скрипт сверяет SHA-256 с проверенной парой. Другие версии могут иметь несовместимую таблицу команд.
2. Положите обе библиотеки в каталог `drivers`. В Python 3 выполните `python pack.py QuecBridge-0.1.2-base.zip drivers`. Результат — `QuecBridge-0.1.2.zip`. Базовый ZIP без библиотек установить нельзя.
3. Остановите старый QuecBridge, если он работает. Установите итоговый ZIP через KernelSU. При временном root не перезагружайте телефон ради установки. Если менеджер только подготовил обновление, проверьте активную версию в `/data/adb/modules/quecbridge/module.prop` перед запуском.
4. При включённом авиарежиме нажмите **Действие** в KernelSU. Модуль ждёт USB, запускает HAL и выключает авиарежим. При переподключении он удерживает режим одной SIM. Повторное нажатие останавливает модуль и возвращает авиарежим. Автозапуска при загрузке нет.
5. Выберите SIM для мобильных данных в настройках Android. Укажите APN своего оператора. На тестовой SIM T2 работал `internet` с пустыми логином и паролем, тип default,supl, IPv4. Оставьте Wi-Fi для ADB. Для проверки мобильного интернета на самом телефоне можно временно выключить Wi-Fi, потеряв беспроводной ADB.

## Проверка и откат

В root-оболочке:

```sh
cd /data/adb/modules/quecbridge
sh ./control.sh status
getprop gsm.sim.state
getprop gsm.operator.alpha
getprop persist.radio.multisim.config
ip -br addr show rmnet_usb0
timeout 3 dumpsys connectivity | grep 'NetworkAgentInfo{network.*MOBILE' | grep -oE 'VALIDATED|CAPTIVE_PORTAL'
```

Ожидаются LOADED, оператор, ssss, адрес IPv4 и VALIDATED. После подключения подождите до минуты. При первой неудаче DHCP Android повторял запрос через 30 секунд. CAPTIVE_PORTAL означает, что нужно проверить доступ у оператора. Если Android ждёт slot2, проверьте, что запущена версия 0.1.2. Для диагностики смотрите `/data/adb/quecbridge/session.log`. Не публикуйте необработанные логи, скриншоты и идентификаторы SIM или телефона. Уведомление выводит последние четыре цифры IMEI.

При ошибке выполните `sh ./control.sh stop` из каталога модуля. Проверьте авиарежим и остановку штатных служб. Удалите модуль через KernelSU. При штатной остановке возвращаются имя usb0 и исходный dsds, если он был активен при запуске.

## Сборка из исходников

Нужны Python 3, Zig (проверен 0.17.1), JDK с javac и D8 из R8 в `analysis-tools/r8.jar`. Zig должен быть в PATH или указан переменной ZIG. В каталоге `out/` разместите библиотеки для линковки с собственного Pixel:

```sh
mkdir -p out analysis-tools
adb pull /apex/com.android.runtime/lib64/bionic/libc.so out/
adb pull /apex/com.android.runtime/lib64/bionic/libdl.so out/
adb pull /system/lib64/libaaudio.so out/
adb pull /system/lib64/libtinyalsa.so out/
python build-module.py
python pack.py QuecBridge-0.1.2-base.zip drivers
```

Сборка использует библиотеки Android только для линковки. В публичном архиве нет файлов Quectel или прошивки Pixel.

- `quec-pty.c` связывает USB AT с псевдотерминалом.
- `trial.c` запускает RIL, обрабатывает пустой attach APN и адаптирует старый DHCP API. `module/lease.sh` применяет адрес без глобального маршрута.
- `module/supervisor.sh` управляет подключением и защитой. Переименование usb0 в rmnet_usb0 предотвращает конфликт с DHCP Android Ethernet.
- `module/Route.java` убирает модем из обычного маршрута звука. `module/audio.sh` запускает `voice.c` для разговора через AAudio и TinyALSA.
