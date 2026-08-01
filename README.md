# netinfo

* **Design:** @dsn76
* **Implementation:** AI-assisted
* **Reviewed & validated by:** @dsn76

Консольная утилита для чтения распределённых метаданных домена из DNS TXT-записей в пространстве имён `_netinfo.<domain>` (спецификация 1.0).

Работает похоже на `whois`, но источник данных — только DNS: владелец домена публикует описания сервисов сам, без централизованного реестра.

Как оформлять записи в зоне: **[SPEC.md](SPEC.md)**.

## Возможности

- Запрос и парсинг TXT `ключ=значение`
- Рекурсивный обход дерева через `children=`
- Форматы вывода: текст, JSON, YAML, raw
- DNS-сервер в стиле dig: `@1.1.1.1`, `@[2001:4860:4860::8888]`
- UDP с fallback на TCP при truncation, EDNS0
- Только POSIX (без ldns / c-ares / json-c)

## Требования

- Компилятор C99 (`gcc` или `clang`)
- POSIX-совместимая ОС (Linux, macOS, BSD)
- Для тестов: Python 3 (стандартная библиотека)

## Сборка

```bash
cd src
make clean && make
```

Бинарник: `src/netinfo`.

С AddressSanitizer:

```bash
make clean
make CFLAGS="-std=c99 -Wall -Wextra -O1 -g -fsanitize=address -fno-omit-frame-pointer" \
     LDFLAGS="-fsanitize=address"
```

Установка:

```bash
sudo make install   # → /usr/local/bin/netinfo
```

## Использование

```bash
netinfo example.com
netinfo @1.1.1.1 example.com
netinfo @8.8.8.8:53 example.com
netinfo @[2001:4860:4860::8888] example.com
netinfo -r example.com
netinfo --json example.com
netinfo --yaml -r example.com
netinfo --raw example.com
```

### Опции

| Опция | Описание |
|------|----------|
| `-r`, `--recursive` | рекурсивный обход дерева |
| `-j`, `--json` | вывод JSON |
| `-y`, `--yaml` | вывод YAML |
| `-R`, `--raw` | сырые TXT (`key=value`) |
| `-t`, `--timeout SEC` | таймаут DNS (по умолчанию 5) |
| `-p`, `--port PORT` | порт DNS (по умолчанию 53) |
| `-v`, `--verbose` | подробный вывод |
| `-4` / `-6` | только IPv4 / IPv6 |
| `-h`, `--help` | справка |
| `-V`, `--version` | версия |

По умолчанию сервер берётся из `/etc/resolv.conf`.

## Пример DNS-записей

Каждая TXT RR — одна пара `ключ=значение` (несколько RR на одно имя допустимы):

```
_netinfo.example.com.          TXT "title=Example Inc" "children=services,contacts"
_netinfo.services.example.com. TXT "title=Public services" "children=api,git"
_netinfo.api.example.com.      TXT "title=REST API" "version=3" "protocol=https"
_netinfo.git.example.com.      TXT "title=Git Repository" "protocol=ssh"
_netinfo.contacts.example.com. TXT "children=admin"
_netinfo.admin.example.com.    TXT "email=admin@example.com"
```

Пример вывода:

```bash
$ netinfo example.com

example.com

Title:
    Example Inc

Children

├── services
└── contacts

$ netinfo -r example.com

example.com
├── services
│   ├── title      Public services
│   ├── api
│   │   ├── title      REST API
│   │   ├── version    3
│   │   └── protocol   https
│   └── git
│       ├── title      Git Repository
│       └── protocol   ssh
└── contacts
    └── admin
        └── email      admin@example.com
```

## Тестирование

Интеграционный тест поднимает локальный mock DNS (`src/test_mock_dns.py`) с зоной из примера выше и прогоняет основные режимы вывода.

```bash
cd src
make test
```

Вручную:

```bash
cd src
make

# терминал 1
python3 test_mock_dns.py 15353

# терминал 2
./netinfo @127.0.0.1:15353 example.com
./netinfo -r @127.0.0.1:15353 example.com
./netinfo -j -r @127.0.0.1:15353 example.com
./netinfo -R -r @127.0.0.1:15353 example.com
```

Порт mock-сервера можно задать так:

```bash
make test MOCK_PORT=15353
```

## Структура проекта

```
netinfo/
├── README.md
├── SPEC.md              # спецификация DNS-записей
└── src/
    ├── netinfo.h
    ├── main.c
    ├── dns.c            # DNS-клиент (UDP/TCP, EDNS0)
    ├── txt.c            # разбор TXT из ответа
    ├── tree.c           # построение дерева / children=
    ├── parser.c         # аргументы CLI
    ├── printer.c        # text / JSON / YAML / raw
    ├── json.c
    ├── util.c
    ├── test_mock_dns.py # mock DNS для make test
    └── Makefile
```

## Лицензия

MIT
