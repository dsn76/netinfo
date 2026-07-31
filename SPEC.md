# NetInfo — спецификация публикации метаданных в DNS

**Версия:** 1.0  
**Статус:** черновик открытого соглашения  
**Клиент:** утилита `netinfo` (см. [README.md](README.md))

Этот документ описывает, **как владельцу домена оформлять DNS-записи** и **как клиент их читает**. Сначала — общая модель, затем формат, ключи, ограничения и примеры для зоны.

---

## 1. Зачем это нужно

WHOIS отвечает на вопрос «кто владеет доменом» и завязан на реестры TLD. Он не предназначен для описания поддоменов и сервисов владельца.

NetInfo решает другую задачу: **сам владелец домена публикует машиночитаемый каталог** своих сервисов (API, git, VPN, контакты и т.п.) прямо в DNS — без центрального сервера и без изменений в протоколе WHOIS.

Идея близка к уже привычным служебным именам вроде `_dmarc`, `_acme-challenge`, `_domainkey`: отдельное пространство имён, простые TXT, полный контроль у владельца зоны.

---

## 2. Как это работает в целом

```text
Владелец зоны                  DNS                      Клиент (netinfo)
─────────────                  ───                      ────────────────
пишет TXT под _netinfo.*  →    хранит / отдаёт     ←    спрашивает TXT
                                                     строит дерево
                                                     показывает человеку
                                                     или JSON/YAML
```

1. Для домена `example.com` существует **корень** `_netinfo.example.com`.
2. В корне лежат свойства узла и список детей (`children=`).
3. Каждый ребёнок — отдельное имя `_netinfo.<имя>.example.com` с своими TXT.
4. Дети могут снова указывать `children=` — получается **дерево**.
5. Клиент делает обычные DNS-запросы типа **TXT**; другие типы RR игнорируются.

Источник истины — только DNS. HTTPS, WHOIS и сторонние API в версии 1.0 не используются.

---

## 3. Пространство имён

Все записи NetInfo живут **только** под префиксом `_netinfo`:

```text
_netinfo.<то, что передал пользователь клиенту>
```

Примеры:

| Запрос клиента              | Имя в DNS                         |
|----------------------------|------------------------------------|
| `netinfo example.com`      | `_netinfo.example.com`             |
| `netinfo api.example.com`  | `_netinfo.api.example.com`         |

Обычные TXT на самом `example.com` (SPF, верификации и т.д.) **не являются** записями NetInfo и клиентом не читаются.

Почему underscore-префикс: он не пересекается с именами хостов, которые резолвятся в A/AAAA, и следует практике DNS для служебных имён.

---

## 4. Модель дерева

Логически NetInfo — это дерево узлов. Физически каждый узел — **одно DNS-имя** с набором TXT.

### 4.1. Корень

Для базового домена `example.com`:

```text
_netinfo.example.com
```

### 4.2. Потомки

Имена детей **не вкладываются** в путь родителя. Ребёнок с меткой `api` всегда:

```text
_netinfo.api.example.com
```

а не `_netinfo.services.api.example.com`, даже если на него ссылается узел `services`.

Связь «родитель → дети» задаётся **только** ключом `children` у родителя. DNS-имена детей плоско лежат под исходным доменом запроса.

```text
example.com
│
├─ DNS: _netinfo.example.com
│       children=services,contacts
│
├─ DNS: _netinfo.services.example.com
│       children=api,git
│
├─ DNS: _netinfo.api.example.com
├─ DNS: _netinfo.git.example.com
├─ DNS: _netinfo.contacts.example.com
│       children=admin
│
└─ DNS: _netinfo.admin.example.com
```

Так проще публиковать и менять структуру: перенос сервиса в другую ветку — правка списков `children`, без переименования DNS-имён.

### 4.3. Запрос к «середине» дерева

Клиент может стартовать не с apex, а с любого имени:

```bash
netinfo api.example.com
```

Тогда корнем обхода становится `_netinfo.api.example.com`, а дети строятся как `_netinfo.<child>.api.example.com` (базовый домен для детей — аргумент командной строки).

На практике удобнее публиковать дерево от apex (`example.com`) и ходить по нему с `-r`.

---

## 5. Формат данных

### 5.1. Одна TXT — одна пара

Каждая TXT-запись содержит **ровно одну** пару:

```text
ключ=значение
```

Примеры:

```text
title=REST API
version=3
protocol=https
children=api, git, vpn
```

Запрещено:

```text
title=REST API;version=3          ✗ несколько ключей в одной RR
title: REST API                   ✗ неверный разделитель
REST API                          ✗ нет ключа
```

Несколько ключей на одно имя = **несколько TXT RR** (или несколько character-string в зоне — см. ниже).

### 5.2. Синтаксис пары

- Разделитель ключа и значения — первый символ `=`.
- Ключ — непустая строка до `=`.
- Значение — всё после первого `=` (может быть пустым: `flag=`).
- Запись без `=` считается повреждённой: клиент пишет предупреждение и пропускает её.

Регистр ключей: клиенты версии 1.0 сравнивают ключи **как есть** (чувствительно к регистру). Рекомендуется писать зарезервированные ключи в нижнем регистре: `title`, `children`.

### 5.3. Как это выглядит в DNS wire-формате

TXT RR состоит из одной или нескольких length-prefixed строк (каждая ≤ 255 байт).  
Для NetInfo **одна логическая пара `ключ=значение` = одна TXT RR**, и содержимое этой RR — одна character-string с текстом пары.

Допустимо (одна RR, одна строка):

```text
_netinfo.api.example.com.  IN  TXT  "title=REST API"
```

Не рекомендуется склеивать несколько пар в одну RR через конкатенацию строк BIND:

```text
; плохо для NetInfo — клиент увидит одну строку без второго ключа как отдельную пару
_netinfo.api  IN TXT ( "title=REST API" "version=3" )
```

Правильно — отдельные RR:

```text
_netinfo.api.example.com.  IN  TXT  "title=REST API"
_netinfo.api.example.com.  IN  TXT  "version=3"
```

---

## 6. Зарезервированные ключи

### 6.1. Структурный ключ

| Ключ | Назначение |
|------|------------|
| `children` | Список дочерних меток через запятую |

Без `children` узел — лист (или корень без потомков). Ключ не обязателен на каждом узле, но **только он** задаёт рёбра дерева.

### 6.2. Рекомендуемые описательные ключи

| Ключ | Смысл |
|------|--------|
| `title` | Краткое человекочитаемое название |
| `description` | Более длинное описание |
| `version` | Версия сервиса / схемы узла |
| `owner` | Владелец или организация |
| `status` | Например `stable`, `beta`, `deprecated` |
| `contact` | Контакт (email, URL, handle) |
| `protocol` | `https`, `ssh`, `wireguard`, … |
| `docs` | URL документации |
| `homepage` | URL главной страницы |
| `icon` | URL иконки |
| `license` | Лицензия |
| `repository` | URL репозитория |
| `updated` | Дата обновления метаданных (рекомендуется ISO 8601) |

### 6.3. Произвольные ключи

Любые другие ключи разрешены (`email`, `clone`, `endpoint`, …). Клиенты должны сохранять неизвестные ключи при выводе (raw / JSON properties), а не отбрасывать их.

Для больших текстов лучше не раздувать TXT, а положить ссылку:

```text
docs=https://api.example.com/openapi.json
```

---

## 7. Формат `children`

```text
children=api,git,vpn
```

Пробелы вокруг запятых допускаются:

```text
children=api, git, vpn
children= api , git
```

Каждая метка должна соответствовать:

```text
[a-zA-Z0-9_-]+
```

То есть буквы, цифры, `_` и `-`. Точки, слэши и пустые метки запрещены.

Из метки `api` при базовом домене `example.com` клиент строит запрос:

```text
_netinfo.api.example.com
```

Порядок меток в `children` — рекомендуемый порядок отображения.

---

## 8. Алгоритм клиента (кратко)

1. Взять имя `D` из командной строки (например `example.com`).
2. Запросить TXT для `_netinfo.D`.
3. Разобрать все TXT в набор пар `ключ=значение`; битые пропустить с предупреждением.
4. Если записей нет (NXDOMAIN / пустой ответ без пар) → «No NetInfo record found.»
5. Показать свойства узла; список детей взять из `children`.
6. Если включён рекурсивный режим (`-r`):
   - для каждой метки `C` из `children` запросить `_netinfo.C.D`;
   - не посещать повторно метку, уже встреченную на текущем пути (защита от циклов);
   - глубина по умолчанию ограничена **64** уровнями.

Транспорт: UDP, при флаге truncation — TCP. EDNS0 поддерживается. Проверка DNSSEC в версии 1.0 не обязательна.

---

## 9. Ограничения DNS

| Параметр | Значение |
|----------|----------|
| Максимальная длина одной character-string в TXT | 255 байт |
| Число TXT RR на одно имя | не ограничено соглашением |
| Максимальный размер DNS-ответа | до 65535 байт (TCP) |
| Практический совет | держать узел компактным (порядка единиц КБ); детали — по URL |

Имена меток `children` дополнительно ограничены синтаксисом из §7 и общими правилами DNS-label (≤ 63 октета).

---

## 10. Оформление зоны — примеры

### 10.1. Минимальный корень

```dns
$ORIGIN example.com.

_netinfo  IN  TXT  "title=Example Inc"
_netinfo  IN  TXT  "children=api"
```

Проверка:

```bash
dig TXT _netinfo.example.com +short
netinfo example.com
```

### 10.2. Полное дерево (как в ТЗ)

```dns
$ORIGIN example.com.

; корень
_netinfo            IN TXT "title=Example Inc"
_netinfo            IN TXT "children=services,contacts"

; ветка services
_netinfo.services   IN TXT "title=Public services"
_netinfo.services   IN TXT "children=api,git"

_netinfo.api        IN TXT "title=REST API"
_netinfo.api        IN TXT "version=3"
_netinfo.api        IN TXT "protocol=https"
_netinfo.api        IN TXT "status=stable"

_netinfo.git        IN TXT "title=Git Repository"
_netinfo.git        IN TXT "protocol=ssh"

; ветка contacts
_netinfo.contacts   IN TXT "children=admin"

_netinfo.admin      IN TXT "email=admin@example.com"
```

Эквивалент в «плоском» виде FQDN:

```dns
_netinfo.example.com.           IN TXT "title=Example Inc"
_netinfo.example.com.           IN TXT "children=services,contacts"
_netinfo.services.example.com.  IN TXT "title=Public services"
_netinfo.services.example.com.  IN TXT "children=api,git"
_netinfo.api.example.com.       IN TXT "title=REST API"
_netinfo.api.example.com.       IN TXT "version=3"
_netinfo.api.example.com.       IN TXT "protocol=https"
_netinfo.git.example.com.       IN TXT "title=Git Repository"
_netinfo.git.example.com.       IN TXT "protocol=ssh"
_netinfo.contacts.example.com.  IN TXT "children=admin"
_netinfo.admin.example.com.     IN TXT "email=admin@example.com"
```

### 10.3. Что увидит клиент

Без рекурсии:

```text
example.com

Title:
    Example Inc

Children

├── services
└── contacts
```

С `-r` — полное дерево с свойствами узлов (см. README).

---

## 11. Типичные ошибки при публикации

| Ошибка | Почему ломается |
|--------|------------------|
| TXT на `example.com` вместо `_netinfo.example.com` | Клиент туда не смотрит |
| Несколько ключей в одной TXT-строке | Нарушение §5.1 |
| `children=api.example.com` | Метка с точкой недопустима; нужна короткая `api` |
| Ожидание пути `_netinfo.services.api.example.com` | В 1.0 дети плоские: `_netinfo.api.example.com` |
| Цикл `a→b→a` в `children` | Клиент остановится с `Loop detected` |
| Очень длинное описание в TXT | Упрётесь в 255 байт / лимиты UDP; лучше URL в `docs` |

---

## 12. Совместимость и расширения (не норма 1.0)

Зарезервированы направления, не ломающие базовое соглашение `_netinfo` + `ключ=значение`:

- `descriptor=https://…` — вынос большого описания на HTTPS;
- подписи / DNSSEC;
- кэш с учётом TTL;
- выборка и поиск по ключам в клиенте.

Пока ключ не стандартизирован отдельно, он остаётся обычным произвольным ключом.

---

## 13. Краткая шпаргалка

```text
1. Создайте _netinfo.<ваш-домен>
2. Добавьте TXT "title=..." и при необходимости "children=a,b,c"
3. Для каждой метки из children создайте _netinfo.<метка>.<ваш-домен>
4. На каждом имени — по одной TXT RR на каждый ключ
5. Проверьте: dig TXT _netinfo.<ваш-домен>   и   netinfo -r <ваш-домен>
```
