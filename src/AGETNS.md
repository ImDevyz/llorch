# AGENTS.md — llorch

## Что это
Локальный CLI-харнесс для LLM на C17. Зависимости: libcurl, json-c, readline.
Не фреймворк, не библиотека — одноконтекстное интерактивное приложение.

## Сборка
- `make` → `build/llorch` (clang, -Wall -Wextra -g -std=c17 -D_XOPEN_SOURCE=700)
- `.d`-шники генерятся `-MMD -MP`, подхватываются через `-include`
- mdflow подключается с `-DMD4C_STREAMING`
- Makefile нужно обновить под новую структуру: `src/core/**/*.c`, `src/ui/*.c`, `src/ui/mdflow/*.c`

## Структура проекта


src/
├── main.c                    — точка входа: curl_global_init → cfgload → ui_start → cleanup
├── ui.h                      — публичный API UI-слоя: sc (OK/ERR/QUIT), print/sysmsg/syserr
├── core/
│   ├── config.c/h            — cfg + cfgload/cfgfree, ~/.config/llorch/config.json
│   ├── server.c/h            — ЯДРО: fork llama-server, SSE-стриминг, tool-цикл, cut_context
│   ├── utils.c/h             — resolve, mkdir_p, pexit, think
│   ├── state/
│   │   ├── chats.c/h         — /mkchat, /rmchat, /open, /renchat, /sysprompt, chat_save
│   │   └── models.c/h        — /addmodel
│   └── agent/
│       ├── tools.c/h         — реестр инструментов, tools_schema, tool_execute, tool_perm
│       └── sandbox.c/h       — песочница: sb_init, sandbox, sb_check (LPM)
└── ui/
├── cli.c/h               — readline цикл, парсинг /команд, таблица cmds ref:[]
├── completion.c/h        — автодополнение для readline
├── render.c              — рендер вывода через mdflow
└── mdflow/               — сторонняя библиотека рендера Markdown (НЕ ТРОГАТЬ)


## Архитектура: путь сообщения
1. cli.c: readline → если '/': hcomm() → диспетчер по массиву cmds[] → sc
2. иначе: hchat(text) в server.c
3. hchat: chat_append("user") → цикл до max_tool_iters:
   a. cut_context() — обрезка истории под n_ctx - reserve - 512
   b. build_request() — messages/model/stream/tools/chat_template_kwargs
   c. chat_perform() — libcurl POST, writefunc=cbstream, abort по SIGINT
   d. cbstream парсит SSE построчно: content | reasoning_content | tool_calls
   e. если tool_calls → assistant_with_calls() в историю → tool_execute() на каждый
      → role:"tool" сообщения → следующий迭代. иначе → chat_append("assistant") → выход.

## Ключевые инварианты
- Формат чата: JSONL, по строке на сообщение. ~/.local/share/llorch/Chats/<name>.jsonl
- Первое сообщение чата почти всегда role:"system". cut_context() опирается на это.
- Инструменты возвращают malloc'd char* — вызывающий обязан free().
- Ошибки инструментов — строки, начинающиеся с "[ERR]: ". Не паника, а данные для модели.
- Все инструменты обязаны идти через resolve() для разворачивания "~".
- mode (битовые PERM_*) фильтрует и tools_schema(), и tool_execute().
  MODE_VIEW по умолчанию. Переключения пока нет — задел под будущие фичи.
- think_mode: 0=off, 1=xhigh, 2=medium, 3=low. Массив effort[] в server.c
  и n[] в utils.c должны staying синхронизированы.
- ui.h — единственная точка связности UI и логики. Core не должен знать про ANSI.

## Правила для агента
- НЕ предлагать большие куски кода. Только конкретная правка + объяснение.
- Минимум новых типов и хелперов. Если функцию можно вписать в существующую — вписать.
- Пользователь может ошибаться в синтаксисе — это нормально, объяснять без снисходительности.
- Перед правкой server.c понять, как это влияет на формат сообщений в JSONL.

## Известные проблемы (на момент записи)
- [SERVER] Ctrl-C не работает ВООБЩЕ. Сироты llama-server при выходе.
- [CONFIG] cfgload() не идемпотентен: утечка server_flags/tool_deny при повторе
- [SANDBOX] sandbox() ещё не реализована
- [SANDBOX] sb_check() не интегрирована в do_read_file()
- [UI] core-файлы всё ещё включают ui.h — нужно решить, как убрать зависимость
- [DEAD] ToolName удалён из main.c, но проверить все использования
- [TOOLS] tool_execute: 25 строк ручного realloc ради сообщения об ошибке
