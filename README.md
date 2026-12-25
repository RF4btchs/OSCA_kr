# Курсовой проект. Аллокаторы памяти (вариант 18)

Сравнение двух алгоритмов: блоки по 2 в степени n (`src/pow2.c`) и алгоритм двойников (`src/buddy.c`).
Общий интерфейс `src/allocator.h`: `createPow2Allocator` / `createBuddyAllocator`, `mem_alloc`, `mem_free`.

Сборка в Windows: `mingw32-make`
Сборка в Linux: `cmake -S . -B build && cmake --build build`

- `bin\demo.exe`: работа алгоритмов на области 64 КБ, видно списки свободных блоков
- `mingw32-make test`: проверка корректности
- `mingw32-make bench`: 5 запусков бенчмарка (около минуты), таблицы в `results\run1..run5`; другие программы на это время лучше закрыть
- `python plot.py`: рисунки в `img`

В папке `analysis` лежит вывод gcc -fanalyzer, cppcheck и clang-tidy.
