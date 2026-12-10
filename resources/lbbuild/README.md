# Встроенные ресурсы lbbuild

Файлы в этом каталоге — копии из репозитория `logicbox`, коммит
`036594a` («LB241DI16 firmware update»). Они вшиваются в `liblbmbc` через
`lbbuild.qrc` и пишутся во временный каталог сборки по мере надобности.

| Ресурс | Источник |
|---|---|
| `include/logicbox.h` | `plcprog/c/include/logicbox.h` |
| `include/lbyield.h` | `plcprog/c/include/lbyield.h` |
| `include/plcprog_c_glue.h` | `plcprog/c/include/plcprog_c_glue.h` |
| `src/headers.c` | `plcprog/c/src/headers.c` |
| `src/lbyield.c` | `plcprog/c/src/lbyield.c` |
| `linker-xtensa-esp32s3-elf.ld.in` | текст после `__DATA__` в `plcprog/c/scripts/mk-linker-script-xtensa-esp32s3-elf.pl` |
| `linker-xtensa-esp32-elf.ld.in` | текст после `__DATA__` в `plcprog/c/scripts/mk-linker-script-xtensa-esp-elf.pl` |

Скрипты `mk-linker-script-*.pl` запускать не нужно: Perl-часть только
подставляет `%TEXT_START%`, `%DATA_START%`, `%BSS_START%`, это делает
`lbbuild`. Адреса в шаблонах — функции масочного ROM ESP32/ESP32-S3,
они постоянны для чипа.

При изменении ABI программы (структуры `.theader`/`.dheader`, magic) или
адресов ROM обновите копии и коммит в комментарии выше.
