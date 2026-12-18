# LLM-USAGE

Журнал использования LLM по заданию 1 (`jilog`, вариант v=2). Формат: дата, инструмент, запрос, что вошло в код (коммит/функция).

| Дата | Инструмент | Что запрашивалось | Что вошло в код (коммит/функция) |
|---|---|---|---|
| 2026-12-18 | opencode (big-pickle) | Разобрать спеку task1 и зафиксировать вариант/контрольные документы | `dff704b`: `README.md` (раздел «Мой вариант», КД-1/КД-2), параметры A=2,B=0,C=0,D=1,E=160 |
| 2026-12-18 | opencode (big-pickle) | Сгенерировать каркас CMake/проекта и API узла | `b68271a`: `CMakeLists.txt`, `include/jilog/jilog.hpp`, `src/node.cpp` (`node`, `table_type`, `operator==`, move/copy) |
| 2026-12-18 | opencode (big-pickle) | Реализовать парсер ЖИ-1 с координатами ошибок и правилами варианта | `d3a042e`: `src/reader.cpp` (`reader::parse`, `parse_value`, `parse_string`, `parse_number`, проверка UTF-8/глубины) |
| 2026-12-18 | opencode (big-pickle) | Реализовать канонический writer (compact/pretty) | `2c2f2cf`: `src/writer.cpp` (`writer::dump`, `escape_string`, `dump_number`) |
| 2026-12-18 | opencode (big-pickle) | Подготовить тесты по обязательным случаям/контрольным примерам/фаззер | `5572324`: `tests/test_control.cpp`, `tests/test_golden.cpp`, `tests/test_mandatory.cpp`, `tests/test_reader.cpp`, `tests/test_writer.cpp`, `tests/test_fuzz.cpp` |

Проверка вручную: пересчитаны параметры v=2, вручную сверены КД-1/КД-2 по §4–§5, проверены координаты ошибок/нормализация чисел, запущены `cmake --build build` и `ctest --test-dir build --output-on-failure`.
Примечание: предложения LLM использовались как черновик; итоговый код и тесты сверялись с текстом спеки перед коммитами.
