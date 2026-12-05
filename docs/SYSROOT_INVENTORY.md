# Sysroot: что уже лежит в заголовках

Статус: **инвентарь существующих файлов для просмотра, не готовая библиотека и
не план её расширения**. Проверены тексты 18 файлов `src/sysroot/std/*.hp` на
`cc4a160` и их отличия от `26b93de`. Это перечисление объявленных имён, а не
аудит правильности каждой функции. Библиотечный этап пока не начат.

## Типы, константы и переменные

| Файл | Содержимое | Что изменилось после `26b93de` |
|---|---|---|
| `stddef.hp` | `size_t` = `unsigned long long`, `ptrdiff_t` = `long long`, `NULL` = `nullptr` | `size_t` и `ptrdiff_t` изменены с 32 на 64 бита. |
| `stdint.hp` | `int8_t`, `uint8_t`, `int16_t`, `uint16_t`, `int32_t`, `uint32_t`, `int64_t`, `uint64_t`, `intptr_t`, `uintptr_t` | Добавлены `int64_t`/`uint64_t`; `intptr_t`/`uintptr_t` изменены на 64 бита. |
| `types.hp` | `IntParseResult { value, end, error }`; `DivResult { quot, rem }`; `Arena { data, capacity, used }`; `IntVector { data, size, capacity }`; `StringBuilder { data, capacity, length }` | Эти структуры были в исходном снимке. |
| `config.hp` | `CP_STDLIB_VERSION`, `CP_STDLIB_VERSION_TEXT`, `EOF`, `RAND_MAX` | Было. |
| `errors.hp` | `ENOMEM`, `EINVAL`, `EDOM`, `ERANGE` | Было. |
| `errno.hp` | переменная `int errno = 0`, подключается `errors.hp` | Было; это не утверждение о потокобезопасности. |
| `limits.hp` | `CHAR_BIT`, `INT_MIN`, `INT_MAX`, `UINT_MAX`, `SHRT_MIN`, `SHRT_MAX`, `USHRT_MAX`, `SCHAR_MIN`, `SCHAR_MAX`, `UCHAR_MAX`, `LONG_MIN`, `LONG_MAX`, `ULONG_MAX`, `SIZE_MAX` | Файл был и не обновлён при увеличении `size_t`; см. проблему ниже. |

**Выявленное несоответствие:** `limits.hp` определяет `SIZE_MAX` как `UINT_MAX`
(32 бита), а `stddef.hp` теперь определяет `size_t` как 64-битный тип.
Проверка `static_assert(SIZE_MAX == (size_t)-1, "SIZE_MAX");` после включения
обоих заголовков сейчас завершается ошибкой. Это ошибка в существующем sysroot,
не предложение добавить новую конструкцию языка. Исправление и тест должны
быть спланированы; остальная библиотека при этом не считается готовой.

## Заголовки с функциями

Имена ниже — фактические определения в файлах. Их сигнатуры и поведение — в
самих `.hp`; перечисление не обещает совместимости со стандартной библиотекой C.
На уровне имён они присутствовали в исходном снимке; изменения после него в
`algorithm.hp`, `stdlib.hp`, `string.hp` касались форматирования, а не добавления
перечисленных функций.

- `ctype.hp`: `isascii`, `iscntrl`, `isblank`, `isspace`, `isdigit`,
  `isupper`, `islower`, `isalpha`, `isalnum`, `isxdigit`, `isprint`, `isgraph`,
  `ispunct`, `tolower`, `toupper` — классификация/преобразование символов.
- `string.hp`: `memset`, `memcpy`, `memmove`, `memcmp`, `memchr`, `strlen`,
  `strnlen`, `strcpy`, `strncpy`, `strcat`, `strncat`, `strcmp`, `strncmp`,
  `strchr`, `strrchr`, `strstr`, `strspn`, `strcspn`, `strpbrk`, `strlcpy`,
  `strlcat` — операции с байтами и строками.
- `stdlib.hp`: `abs`, `labs`, `divmod`, `parse_int`, `atoi`, `atol`, `itoa`,
  `utoa`, `srand`, `rand` — целочисленные преобразования и псевдослучайные
  числа; `cp_internal_digit_value` — вспомогательная функция.
- `stdio.hp`: `print`, `puts`, `putchar`, `print_int`, `print_uint` — вывод.
- `math.hp`: `fabsf`, `fminf`, `fmaxf`, `clampf`, `truncf`, `floorf`,
  `ceilf`, `roundf`, `sqrtf`, `powif` — операции с `float`.
- `algorithm.hp`: `min_int`, `max_int`, `clamp_int`, `reverse_int`, `sort_int`,
  `lower_bound_int`, `upper_bound_int`, `binary_search_int` — алгоритмы для
  `int`; `cp_internal_sift_down` — вспомогательная функция.
- `arena.hp`: `arena_init`, `arena_available`, `arena_alloc`, `arena_alloc_zero`,
  `arena_strdup`, `arena_mark`, `arena_rewind`, `arena_reset` — байтовая arena;
  сам файл не обещает выравнивания для произвольного типа.
- `vector.hp`: `int_vector_init`, `int_vector_push`, `int_vector_pop`,
  `int_vector_get`, `int_vector_set`, `int_vector_insert`, `int_vector_erase`,
  `int_vector_clear` — вектор `int` на предоставленном хранилище.
- `builder.hp`: `builder_init`, `builder_append`, `builder_append_char`,
  `builder_append_int`, `builder_truncate`, `builder_clear` — построение
  строки; `cp_internal_builder_valid` — вспомогательная функция.

## Общие заголовки и ограничение сборки

- `all.hp` включает перечисленные реализации; комментарий рекомендует
  включать его ровно в один `.cp` на образ.
- `api.hp` содержит `extern int errno` и 91 объявление функций. Сравнение имён
  показало определения для всех 91 в отдельных `.hp`; три `cp_internal_*`
  определения не объявлены в `api.hp`. Это сравнение **имён**, не проверка всех
  сигнатур, поведения или правильной линковки.
- Комментарии предлагают связывать `src/stdlib.cp`, созданный с помощью
  `tools/make_api.py`, но этих файлов в репозитории нет. Поэтому такой режим
  раздельной сборки нельзя считать готовым.
- Не все типы и функции обязательно нужны владельцу в будущем API. Ничего из
  них не удалено без отдельного решения.
