# Предпубликационный аудит YEAT BOOT

Дата проверки — 11 декабря 2026 года. Назначение — публичный репозиторий SharaDime1/YEAT-BOOT. Проверена версия меню из рабочего дерева. База вложенного Visor — `2a18ec63d370632a37f80ef7b3b86c5439f25154`. Для публичной копии создана новая история Git.

**Заключение.** Исходники и конфигурационные примеры в указанном ниже составе пригодны для публикации. По выполненным проверкам в них не обнаружены действующие учётные данные, персональные контакты, домашние пути или идентификаторы конкретной машины. Вывод относится к составу репозитория. Для выпуска устанавливаемого комплекта остаются вопросы прав на графику, подписи EFI и испытаний на целевой прошивке.

## Объём и результаты

| Область | Что проверено | Решение |
| --- | --- | --- |
| Рабочее дерево | Рекурсивный обход скрытых и обычных объектов, чтение 468 файлов, проверка ссылок и расширенных атрибутов | Копирование по отбору. Символические ссылки и расширенные атрибуты при обходе исходника не найдены |
| Git и архивы | 240 распакованных объектов вложенного Git, включая 7 коммитов. Два tar.gz прочитаны поэлементно, всего 249 обычных файлов. Проверены имена, содержимое и поля владельцев tar | Исключены история с почтой, имена владельцев архивов, журналы и устаревшие копии |
| Конфигурации и инструменты | Поиск ключей, токенов распространённых форматов, присваиваний паролей, адресов, домашних путей, сетевых и дисковых идентификаторов. Проверялись обычные байтовые и широкие строки | Исключены привязка обновления и отката к частному разделу, локальные каталоги сборки и ссылки на предшествующие версии ноутбука. Пример задаёт маршруты через EFI-пути и допускает замену обеих записей |
| EFI и артефакты | Четыре EFI-файла в дереве, ещё три в готовом архиве, а также объектные файлы, переменные OVMF и старые сборки. Содержимое проверено вместе с остальными файлами | Происхождение готовых исполняемых файлов независимо не подтверждено. Все исключены. Публичная сборка начинается с исходников |
| Иллюстрации | Проверены контейнеры и поля метаданных 79 уникальных изображений во всём наборе, включая историю и архивы. Обнаружены EXIF, даты, комментарии и сведения о миниатюрах | Исключены фотографии, обложки, иконки, фоны, снимки и все производные текстуры. Подтверждения прав на распространение комплекта нет |
| Данные в исходниках | Проверены крупные массивы C, происхождение растрового шрифта и встроенный звук. В архивном варианте Smoke V8 присутствуют фотографические текстуры в заголовке C | Версия из архива не переносилась. Семплированная запись удалена из дополнительного эффекта Visor. ASCII-глифы заново сгенерированы из локального JetBrains Mono Nerd Font Regular, включён текст OFL из его пакета |
| Исключения | Три тестовых дерева с EFI и журналами, кеш Python, сборочный каталог, вложенный Git, служебные каталоги, готовые пакеты, загрузчики установки из сети | Эти объекты отсутствуют в публикуемом дереве. Правила `.gitignore` дополнительно закрывают типовые артефакты, образы, ключи и локальные ресурсы |
| Атрибуция | Оригинальная BSD 2-Clause сверена побайтово. В README указаны Visor и SharaDime1. В стартовом модуле RISC-V есть личные адреса внутри обязательного неизменяемого уведомления | Модуль RISC-V предоставляется пользователем отдельно. В коммите используются публичный псевдоним и идентификатор аккаунта в адресе GitHub noreply |

## Обновление существующей установки

Старый универсальный установщик Visor мог выбирать точку монтирования автоматически, продолжать после предупреждения о неподходящей точке, перезаписывать файлы и создавать запись прошивки. Архивное обновление YEAT проверяло тестовую сборку и сохраняло прежний EFI, но доверяло конкретному PARTUUID и раскладке установленной системы. Для публичного обновления заменён весь этот путь.

- `update.py` требует явную точку монтирования, проверяет корень FAT, тип раздела GPT ESP, устройство и отсутствие вложенного монтирования у целевого файла. Цель фиксирована внутри `EFI/YEAT`. Открытый дескриптор каталога и блокировка сериализуют экземпляры обновляющего скрипта.
- Входные значения проверяются до записи. Требуются обычные PE32+ приложения для x86-64 и две ожидаемые SHA-256. Без `--apply` выполняется просмотр. Для применения требуется подтверждение с полным путём через управляющий терминал.
- Перед заменой создаётся закрытая и проверенная побайтово резервная копия вне ESP. Её идентификатор выводится до замены файла. Скрипт синхронизирует данные, проверяет временный EFI, выполняет переименование и сверяет результат.
- Откат привязан к конкретному разделу и паре контрольных сумм. Повторный или устаревший запрос отклоняется. Скрипт не вызывает средства изменения BootOrder, разметки диска или перезагрузки.
- В гостевой Linux под QEMU сценарии просмотра, отмены, отказа при неверном типе раздела или хеше, обновления, отказа при откате на чужой раздел, успешного и повторного отката проверены на обычных файлах в tmpfs. Результаты запросов к утилитам определения раздела и ввод терминала моделировались. В гостевой машине не было дисков. На основной системе установщики не запускались.

## Исходный код и испытания

- В PNG/DEFLATE исправлены проверки длины чанка, конца PNG, границ битового потока и серий кодовых длин. Исправлен расчёт пустого прохода Adam7. Поля заголовка zlib проверяются до декодирования, контрольная сумма в конце потока исключена из входа DEFLATE.
- Рендерер проверяет размеры каждого из 27 опорных слоёв, геометрию экрана и вырожденный сегмент цепи. Сохранены управление, анимация, прежнее назначение подвесок для старой пары записей и резервный интерфейс Visor.
- Исправлены переполнение при росте буфера захвата, обработка пустых указателей в журнале и восстановлении, чтение префиксов строк, работа с короткими EFI FileInfo и арифметика в MJPEG и вычислении цвета. Файловый журнал, самовосстановление, восстановление резервного пути и выставление loader variables по умолчанию выключены.
- Сборка GCC с GNU-EFI, профиль full, x86-64, прошла проверку релокации. Clang Static Analyzer первоначально выдал 18 сообщений. В заключительном прогоне остались 10 сообщений класса `deadcode.DeadStores` о неиспользуемых результатах присваивания. В этом прогоне предупреждений о разыменовании, границах или делении на ноль не осталось.
- Декодер под ASan и UBSan принял 50 локальных корректных PNG и отверг две усечённые версии каждого. Проверка утечек LeakSanitizer была отключена из-за ограничений среды трассировки.
- В QEMU/OVMF с программной виртуализацией, отключённой сетью и виртуальным FAT только для чтения проверены два отдельных запуска с приватной графикой. Сравнение участка фона с оригиналом и маркеры передачи управления подтвердили главный экран и оба маршрута ALBUMS. Проверена последовательность возврата через Esc и RECOVERY. В отдельном запуске без приватной графики распознаны обе записи стандартного меню и подтверждён запуск первой записи. Контрольные приложения собраны из исходника. Реальные диски в гостя не подключались.

## Повторная проверка выпуска

Проверены содержимое файлов, индекс и объекты подготовленного начального коммита, автор и коммитер, отсутствие Git-ссылок на вложенные репозитории, бинарных и игнорируемых остатков. Совпадения в форме GUID в исходниках относятся к типу ESP и стандартному интерфейсу TCG2. Системные каталоги Linux и пути внутри EFI оставлены как программные интерфейсы. Разрешённые идентификаторы включают авторство проекта, исходное уведомление Visor, атрибуцию шрифта и публичный адрес GitHub noreply в метаданных коммита.

## Оставшиеся риски

1. Поиск по сигнатурам и просмотр исходников не гарантируют обнаружение произвольного закодированного секрета. Новый коммит или добавление ресурсов меняет область заключения.
2. Полный фирменный вид требует локального графического комплекта. Автоматическое сравнение охватывало область фона и маршруты меню. Попиксельная идентичность всех кадров, мышь, частота кадров и поведение на реальном дисплее в этом аудите не подтверждались.
3. Симуляция обновления не проверяет реальную реализацию FAT, сбой питания, Secure Boot или особенности прошивки. Хеши связывают обновление с выбранными пользователем байтами. Устранение повреждения тома или потеря самой резервной копии могут потребовать внешнего восстановления.
4. Статический анализ и испытания ограничены путями выполнения проверенного профиля x86-64. AArch64 и RISC-V, запуск настоящих ОС, обработка всех возможных повреждённых ресурсов и все режимы восстановления не проходили сквозных испытаний. Дополнительный эффект Visor поставляется без исходной аудиозаписи.

## Полный перечень файлов публикации

Всего 170 файлов. Пути указаны относительно корня репозитория.

```text
.gitignore
FONT-LICENSE.txt
LICENSE
README.md
SECURITY_AUDIT.md
theme/boot.conf.example
theme/yeat.conf
update.py
visor/Makefile
visor/features/features.json
visor/features/features.mk
visor/sbat.csv.in
visor/src/arch/arch_aarch64.c
visor/src/arch/arch_riscv64.c
visor/src/arch/arch_x86_64.c
visor/src/audio/hda.c
visor/src/audio/menu_sound.c
visor/src/audio/rbd.c
visor/src/boot/linux_boot.c
visor/src/boot/linux_file.c
visor/src/boot/linux_initrd.c
visor/src/boot/linux_rawboot.c
visor/src/boot/loader_iface.c
visor/src/boot/windows_boot.c
visor/src/browse/filebrowse.c
visor/src/browse/text_browse.c
visor/src/capture/capture.c
visor/src/capture/capture_avi.c
visor/src/capture/capture_file.c
visor/src/capture/capture_gif.c
visor/src/capture/capture_jpeg.c
visor/src/capture/capture_png.c
visor/src/capture/capture_session.c
visor/src/config/config.c
visor/src/config/config_bls.c
visor/src/config/config_cmdline.c
visor/src/config/config_discover.c
visor/src/config/config_entry.c
visor/src/config/config_hotplug.c
visor/src/config/config_keys.c
visor/src/config/config_luks.c
visor/src/config/config_recovery.c
visor/src/config/config_snapshots.c
visor/src/config/config_util.c
visor/src/core/efi_file.c
visor/src/core/efi_fsdrv.c
visor/src/core/efi_helpers.c
visor/src/core/efi_load_option.c
visor/src/core/efi_log.c
visor/src/core/efi_path.c
visor/src/core/efi_selfheal.c
visor/src/core/efi_var.c
visor/src/core/gpt_disk.c
visor/src/core/main.c
visor/src/core/visor_state.c
visor/src/decoders/anim.c
visor/src/decoders/gif_decoder.c
visor/src/decoders/mjpeg_decoder.c
visor/src/decoders/mp4_decoder.c
visor/src/decoders/png_decoder.c
visor/src/decoders/vbg_decoder.c
visor/src/early_start_x86_64.S
visor/src/efi.vers
visor/src/gpt/gpt.c
visor/src/gpt/gpt_diagnose.c
visor/src/gpt/gpt_repair.c
visor/src/gpt/gpt_text.c
visor/src/gpt/text_gptcmd.c
visor/src/gui/accent.c
visor/src/gui/chain_layout.h
visor/src/gui/font_jetbrains.c
visor/src/gui/gui.c
visor/src/gui/gui_accent.c
visor/src/gui/gui_background.c
visor/src/gui/gui_blur.c
visor/src/gui/gui_browse.c
visor/src/gui/gui_capture.c
visor/src/gui/gui_card.c
visor/src/gui/gui_clock.c
visor/src/gui/gui_draw.c
visor/src/gui/gui_editor.c
visor/src/gui/gui_fade.c
visor/src/gui/gui_gptwarn.c
visor/src/gui/gui_image.c
visor/src/gui/gui_intro.c
visor/src/gui/gui_menu.c
visor/src/gui/gui_panels.c
visor/src/gui/gui_pointer.c
visor/src/gui/gui_rbd.c
visor/src/gui/gui_run.c
visor/src/gui/gui_screensaver.c
visor/src/gui/gui_text.c
visor/src/gui/gui_yeat.c
visor/src/gui/reference_draw.h
visor/src/gui/reference_layout.h
visor/src/gui/reference_scene.h
visor/src/include/accent.h
visor/src/include/anim.h
visor/src/include/anim_decode.h
visor/src/include/arch.h
visor/src/include/capture.h
visor/src/include/capture_internal.h
visor/src/include/capture_rec.h
visor/src/include/config.h
visor/src/include/config_internal.h
visor/src/include/crypto.h
visor/src/include/efi_helpers.h
visor/src/include/efi_helpers_internal.h
visor/src/include/efi_selfheal.h
visor/src/include/filebrowse.h
visor/src/include/font.h
visor/src/include/gpt.h
visor/src/include/gpt_disk.h
visor/src/include/gpt_internal.h
visor/src/include/gui.h
visor/src/include/gui_internal.h
visor/src/include/hash_verify.h
visor/src/include/hda.h
visor/src/include/intro.h
visor/src/include/linux_boot.h
visor/src/include/linux_internal.h
visor/src/include/loader_iface.h
visor/src/include/menu_sound.h
visor/src/include/path_compat.h
visor/src/include/rbd.h
visor/src/include/sha256.h
visor/src/include/tcg2.h
visor/src/include/text_menu.h
visor/src/include/text_menu_internal.h
visor/src/include/visor_state.h
visor/src/include/windows_boot.h
visor/src/security/crypto.c
visor/src/security/hash_verify.c
visor/src/security/luks_keyfile.c
visor/src/security/sha256.c
visor/src/security/tcg2.c
visor/src/stubs/stub_accent.c
visor/src/stubs/stub_anim.c
visor/src/stubs/stub_anim_gif.c
visor/src/stubs/stub_anim_mp4.c
visor/src/stubs/stub_audio.c
visor/src/stubs/stub_bls.c
visor/src/stubs/stub_blur.c
visor/src/stubs/stub_capture.c
visor/src/stubs/stub_clock.c
visor/src/stubs/stub_crypto.c
visor/src/stubs/stub_discover.c
visor/src/stubs/stub_editor.c
visor/src/stubs/stub_fade.c
visor/src/stubs/stub_filebrowse.c
visor/src/stubs/stub_gptrepair.c
visor/src/stubs/stub_gui.c
visor/src/stubs/stub_hotplug.c
visor/src/stubs/stub_intro.c
visor/src/stubs/stub_loader_iface.c
visor/src/stubs/stub_luks.c
visor/src/stubs/stub_pointer.c
visor/src/stubs/stub_rawboot.c
visor/src/stubs/stub_rbd.c
visor/src/stubs/stub_recboot.c
visor/src/stubs/stub_recovery.c
visor/src/stubs/stub_screensaver.c
visor/src/stubs/stub_selfheal.c
visor/src/stubs/stub_snapshots.c
visor/src/stubs/stub_tpm.c
visor/src/stubs/stub_verify.c
visor/src/text/text_menu.c
visor/src/text/text_recovery.c
visor/src/visor_x86_64.lds
visor/tools/bake_font.py
```
