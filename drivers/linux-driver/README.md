# RoboPeak USB Display — Linux kernel driver

Framebuffer plus touchscreen driver for the RoboPeak Mini USB Display
(USB `fccf:a001`). Registers `/dev/fbN` named `rpusbdisp-fb` and an input device
named `RoboPeakUSBDisplayTS`.

## Сборка

```sh
make                                    # против текущего ядра
make KERNEL_SOURCE_DIR=/path/to/kernel  # против другого
sudo insmod rp_usbdisplay.ko
```

## Установка через DKMS

Так модуль пересобирается сам при каждом обновлении ядра:

```sh
sudo ./dkms-install.sh
sudo modprobe rp_usbdisplay
```

Скрипт собирает staging-дерево в `/usr/src/rp-usbdisplay-1.0.0/`, потому что DKMS
копирует один каталог, а общий `protocol.h` лежит вне этого каталога — в
`drivers/common/inc/`. Makefile ищет его в обоих местах, поэтому второй вариант
сборочного файла не нужен.

## Сборка внутри дерева ядра

Для варианта с `Kconfig` см. [исходную инструкцию RoboPeak](../../docs/upstream-readme.md);
`NewMakefile` предназначен для замены `Makefile` при таком способе.

## Состояние кода

Исходники приведены к современному API ядра и собираются на 6.x и 7.x. Основное,
что менялось относительно оригинала 2013 года: убран `FBINFO_DEFAULT` (удалён из
ядра в 6.10), переход на `screen_buffer`, актуальная сигнатура обработчика
`fb_deferred_io`, восстановление опроса status-эндпоинта после ошибок URB через
workqueue, стиль ядра.

## Подключение и отключение

Модуль `rp_usbdisplay` может оставаться загруженным без дисплея. При привязке
к USB-интерфейсу драйвер регистрирует для каждой панели два устройства.

| Устройство | Имя в sysfs | Путь |
|---|---|---|
| Экран | `rpusbdisp-fb` | `/dev/fbN` |
| Сенсор | `RoboPeakUSBDisplayTS` | `/dev/input/eventN` |

Номера назначает ядро. У экрана и сенсора одной панели общий USB-родитель.
Его можно найти по ссылкам `/sys/class/graphics/fbN/device` и
`/sys/class/input/eventN/device/device`.

При отключении USB или отвязке драйвер останавливает передачу кадров и
приём касаний. Оба узла исчезают из `/dev` и sysfs, даже если программа
ещё держит их открытыми. Чтение старого дескриптора сенсора возвращает
ошибку `ENODEV`. Драйвер освобождает память экрана через `fb_destroy`, когда
закрыта последняя ссылка на старый буфер, включая `mmap`. При повторном
подключении нужно заново найти и открыть оба устройства.

Проверьте состояние до подключения, с подключённой панелью и после отключения.

```sh
cat /proc/fb
grep -H '^RoboPeakUSBDisplayTS$' /sys/class/input/event*/device/name
lsmod | grep rp_usbdisplay
```

Строки `rpusbdisp-fb` и `RoboPeakUSBDisplayTS` появляются только на время
подключения. Остальные устройства продолжают работать. Для доступа из
сеанса пользователя см. [правила udev](../../smartscreen/udev/).

Чтобы перейти с уже загруженной старой версии на новую, установите обновлённый
модуль и один раз перезагрузите его или компьютер.
