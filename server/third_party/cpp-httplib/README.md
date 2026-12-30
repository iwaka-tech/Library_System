# cpp-httplib 0.71.0 с три промени

Оригинал: <https://github.com/yhirose/cpp-httplib>, версия 0.71.0, лиценз MIT
(`LICENSE`). В `httplib.h` са променени три места, отбелязани с „LibrarySystem“:

| Функция | Беше | Стана |
|---------|------|-------|
| `Server::builtin_methods` | `thread_local const std::set` | `static const std::set` |
| `parse_trailers` | `thread_local` множество | `static const` множество |
| `fill_random_bytes` | `thread_local std::random_device` | обикновена локална променлива |

**Защо.** Програмата се компилира с MinGW. Там в края на всяка нишка паметта на
`thread_local` обектите от самата програма се освобождава, преди да се изпълнят
деструкторите им. Те четат освободена памет и понякога сървърът спира без
съобщение. Подробно: `server/src/httpserver.h`.

Първите две множества само се четат, така че едно общо за всички нишки е
безопасно. Създаването му е защитено от самия C++ (`static` във функция).

**При нова версия** промените трябва да се нанесат пак. Тестът
`threadsAreSafeWithMinGW` в `tst_apiserver` ще напомни.
