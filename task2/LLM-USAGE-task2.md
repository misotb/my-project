# LLM usage

| Дата | Инструмент | Запрос | Что вошло в код |
|---|---|---|---|
| 2026-12-16 | opencode/big-pickle | Реализовать lablog для v=2 по спекам my-project2, используя структуру my-project | `task2/include/lablog/*`, `task2/src/*`, `task2/tests/*`, `task2/CMakeLists.txt`, `task2/README-task2.md` |
| 2026-12-16 | python3 (локально) | Посчитать CRC32 контрольных payload и hex-дампы КП-1/КП-2 | `task2/README-task2.md`, `task2/tests/test_control.cpp` |
| 2026-12-16 | opencode/big-pickle | Отладить итератор/тесты, довести ctest и ASan/UBSan до зелёного | правки в `task2/src/logger.cpp`, `task2/tests/*` |

Все решения по формату, варианту и инъекции отказа проверены вручную по
`task2-lablog.md`; контрольные последовательности посчитаны отдельно и
зафиксированы до сравнения с кодом.
