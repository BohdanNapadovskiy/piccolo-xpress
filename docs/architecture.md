# Piccolo Xpress — архітектура та план класів

Робочий документ для реалізації. Тут **інтерфейси, обовʼязки й правила**, без реалізацій.
Сигнатури орієнтовні: якщо при реалізації знайдеш кращий варіант — змінюй, але фіксуй причину.

---

## 0. Шари і правило залежностей

```
                 ┌──────────────┐
                 │   ui (Qt)    │  connector_gui.exe
                 └──────┬───────┘
                        │ IConnectorObserver
   ┌────────────────────┴───────────────────┐
   │ app: ConnectorService / EmulatorService│  connector_lib, emulator_lib
   └──┬──────────┬──────────┬──────────┬────┘
      │          │          │          │
 ┌────▼───┐ ┌────▼────┐ ┌───▼─────┐ ┌──▼──────┐
 │ parser │ │protocol │ │transport│ │ storage │      piccolo_core
 └────┬───┘ └─────────┘ └─────────┘ └──┬──────┘
      └──────────► model ◄─────────────┘
```

Правила (перевіряються на кожному PR):

- `model` — ні від чого не залежить (тільки STL).
- `protocol` **не знає** про записи H/P/O/R/L — передає **текст**.
- `parser` і `protocol` — без I/O і без логування: чисті функції / машини станів, 100% покриваються юніт-тестами.
- `transport` не знає про протокол — передає байти.
- `app` — єдине місце, яке знає про всіх.
- `ui` залежить тільки від `app`.

**Помилки:** у `parser` / `protocol` / `storage` — значення, не винятки.
На C++20 `std::expected` немає → порт vcpkg **`tl-expected`** (той самий API; перехід на `std::expected`
у C++23 — заміна одного `using`).

---

## 1. Загальні правила для конструкторів і деструкторів

1. **Rule of zero за замовчуванням.** Якщо клас тримає лише `std::string`, `std::vector`, `unique_ptr`
   тощо — нічого не оголошуй, компілятор згенерує правильні копіювання/переміщення/деструктор.
2. **`explicit`** на кожному конструкторі з одним параметром.
3. **Конструктор не робить I/O, яке може провалитися.** Без винятків конструктор не може повернути
   помилку → відкриття файлу/порту/БД — у **статичну фабрику** (`open()`, `create()`, `prepare()`), що
   повертає `expected`, або в окремий метод `open()`.
4. **Поліморфна база** (інтерфейс): публічний `virtual`-деструктор `= default` і **заборонені
   копіювання та переміщення** (захист від slicing).
5. **Обʼєкт, чий `this` захоплюють потоки чи async-операції** — не копіюється і не переміщується.
6. **Порядок оголошення полів = зворотний порядок знищення.** Те, що використовує інше поле,
   оголошується **після** нього.
7. **Деструктор ніколи не кидає.** Помилки в ньому — ігнорувати або логувати.

### Організація файлів

- **Один файл = одне поняття.** Поняття — це одна структура/клас **або** група, яка не має сенсу
  частинами. Правила «один клас — один файл» немає.
- **Включай тільки потрібне.** Якщо модулю A потрібен лише X, а X лежить разом з Y, — A залежить і від Y
  (і перекомпільовується при кожній зміні Y).
- **`.hpp` — прямо в папці модуля**, поруч із `.cpp` (`src/model/lab_result.hpp`). Окрема папка
  `include/` потрібна лише бібліотекам, які поширюють назовні, — тут цього немає.
- `target_include_directories(piccolo_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})` у `src/CMakeLists.txt`
  → включення завжди з префіксом модуля: `#include "model/lab_result.hpp"`.
- Агрегати — **header-only** (без `.cpp`); заголовки все одно додавати в `target_sources`, щоб IDE їх бачила.
- Кожен заголовок починається з `#pragma once`; namespace — `piccolo::<модуль>`.
- Внутрішній (не для інших модулів) заголовок — поруч, у `detail/` або з суфіксом `_impl.hpp`.

Загальна структура:

```
src/
├─ CMakeLists.txt          piccolo_core
├─ core/                   version
├─ model/
├─ parser/
├─ protocol/
├─ transport/
└─ storage/
connector/                 connector_lib + connector.exe
emulator/                  emulator_lib  + emulator.exe
ui/                        connector_gui.exe
tests/unit, tests/integration
```

---

## 2. `model` — дані

```cpp
namespace piccolo::model {

struct Delimiters { char field='|', repeat='\\', component='^', escape='&'; };

// Сирі записи ASTM
struct HeaderRecord     { Delimiters delims; std::string sender; std::string timestamp_raw; };
struct PatientRecord    { int seq; std::string patient_id; };
struct OrderRecord      { int seq; std::string sample_id; };
struct ResultRecord     { int seq; std::string analyte_code; std::string value_raw;
                          std::string unit; std::string flags; std::string measured_at_raw; };
struct TerminatorRecord { char code = 'N'; };

// Ієрархія H → P → O → R → L
struct OrderBlock   { OrderRecord order;     std::vector<ResultRecord> results; };
struct PatientBlock { PatientRecord patient; std::vector<OrderBlock>   orders;  };
struct AstmMessage  { HeaderRecord header;   std::vector<PatientBlock> patients;
                      TerminatorRecord terminator; };

// Нормалізований рядок для БД та UI
struct LabResult {
    std::string sample_id, patient_id, message_id;
    std::string analyte, value_raw, unit, flags;
    std::optional<double> value_numeric;                 // nullopt, якщо не число
    std::optional<std::string> measured_at;              // час вимірювання (з приладу)
    std::chrono::system_clock::time_point received_at;   // час прийому (наш)
    bool known_analyte;
};

struct AnalyteInfo {                                     // опис одного аналіту
    std::string code;                                    // код у записі R: "GLU", "CRE", "ALT"
    std::string name;                                    // назва для UI: "Глюкоза"
    std::string unit;                                    // очікувана одиниця: "mg/dL"
    double typical_min, typical_max;                     // правдоподібний діапазон — для SampleGenerator
};

class AnalyteCatalog {                                   // GLU, CRE, ALT... + очікувана одиниця
public:
    bool is_known(std::string_view code) const;
    std::optional<std::string> expected_unit(std::string_view code) const;
    const std::vector<AnalyteInfo>& entries() const;     // для SampleGenerator і тестів
    static AnalyteCatalog builtin();
private:
    std::vector<AnalyteInfo> entries_;
};
}
```

Файли:

```
src/model/
├─ astm_records.hpp      Delimiters, HeaderRecord, PatientRecord, OrderRecord, ResultRecord,
│                        TerminatorRecord, OrderBlock, PatientBlock, AstmMessage
├─ lab_result.hpp        LabResult
├─ analyte_catalog.hpp   AnalyteInfo, AnalyteCatalog        (AnalyteInfo окремо не використовується)
└─ analyte_catalog.cpp
```

- `astm_records.hpp` — разом: записи вкладені один в одного, завжди використовуються разом
  (parser, serializer, normalizer).
- `lab_result.hpp` — окремо: інший рівень (нормалізовані дані); його включають `storage` і `ui`, яким
  ASTM-записи не потрібні. **Не включає** `astm_records.hpp`.
- `analyte_catalog.*` — окремо: клас із поведінкою і реалізацією, змінюється з інших причин.

Вимоги ТЗ:

- `received_at` (наш) і `measured_at` (з приладу) — різні поля.
- Одиниці **не конвертуються**: `value_raw` зберігається завжди, `value_numeric` — лише доповнення.
- Невідомий код **не відкидається**: `known_analyte = false`, значення як є.
- `AnalyteInfo` **не містить** референтних меж для H/L (прапорці надсилає прилад, connector їх лише
  зберігає) і коефіцієнтів конвертації одиниць (конвертація заборонена ТЗ).
- Користувачі: `AnalyteCatalog` (пошук за `code`), `Normalizer` (`is_known` → `known_analyte`),
  `SampleGenerator` (`typical_min/max` → реалістичні значення).
- Рішення: `std::vector` (для ~10–20 записів перебір не повільніший за `map`). Мінус — унікальність кодів
  не гарантована → перевірка в конструкторі або тест «усі коди в `builtin()` унікальні».
- `raw_message` належить повідомленню, а не результату → таблиця `messages`, звʼязок через `message_id`.

### Що роблять функції

#### `AnalyteCatalog::is_known(code)`

**Що робить.** Перевіряє, чи є в каталозі аналіт із таким кодом. Порівнює `code` з полем `code`
кожного запису в `entries_` — **не** з літералами в коді (`code == "GLU"` — неправильно: тоді функція
знає лише один аналіт).

```
entries_ = { {code="GLU",...}, {code="CRE",...}, {code="ALT",...} }

is_known("CRE")  → true
is_known("XYZ")  → false
is_known("glu")  → false     (регістр має значення)
is_known("")     → false
```

**Хто викликає.** `Normalizer` — заповнює `LabResult::known_analyte`.

**Як.** Пошук у колекції: «чи є елемент, у якого `code` дорівнює вхідному». `std::string` і
`std::string_view` порівнюються напряму через `==`. Нічого не змінює → `const`.

**Підводний камінь.** Не дублюй логіку пошуку з `expected_unit` — вирази одну функцію через іншу
або через спільну приватну функцію пошуку.

#### `AnalyteCatalog::expected_unit(code)`

**Що робить.** Повертає одиницю, яку каталог вважає правильною для аналіту. Той самий пошук, що в
`is_known`, але повертає не `true/false`, а поле `unit` знайденого запису.

```
expected_unit("GLU")  → "mg/dL"
expected_unit("ALT")  → "U/L"
expected_unit("XYZ")  → nullopt
```

**Навіщо.** Прилад сам надсилає одиницю в кожному записі R (`R|1|^^^GLU|95|mg/dL`), і ми зберігаємо
**саме її**. Каталог її **не замінює** (вимога ТЗ). `expected_unit` — лише для перевірки:
прийшло `GLU` з `mmol/L` замість `mg/dL` → значення все одно зберігається як є, але можна залогувати
попередження чи підсвітити рядок в UI.

**Хто викликає.** Поки що ніхто. Кандидати: UI (етап 10), попередження в `ConnectorService`.

**Рішення: повертає копію (`std::optional<std::string>`), а не `string_view`.** Причина — з
`string_view` був би висячий вказівник:

```
auto u = AnalyteCatalog::builtin().expected_unit("GLU");
// з string_view: тимчасовий каталог уже знищено → u вказує на звільнену памʼять ❌
// з std::string: u — власна копія ✓
```

#### `AnalyteCatalog::entries()`

**Що робить.** Повертає всі записи каталогу (лише для читання, `const&` — без копії).

**Хто викликає.** `SampleGenerator` — перебирає аналіти, щоб згенерувати результат для кожного;
тести — перевіряють дані `builtin()` (унікальність кодів, `typical_min < typical_max`).

**Підводний камінь.** Посилання на вектор усередині каталогу — та сама пастка, що й зі `string_view`:
`AnalyteCatalog::builtin().entries()` → посилання на знищений тимчасовий обʼєкт. Спершу збережи
каталог у змінну.

#### `AnalyteCatalog::builtin()`

**Що робить.** Три кроки, і більше нічого (ні пошуку, ні перевірок, ні I/O):
1. створити список `AnalyteInfo` з літералами;
2. передати його в конструктор `AnalyteCatalog`;
3. повернути каталог.

«Статичні дані» тут = літерали в коді, а не `static`-змінна: функція викликається 1–2 рази за запуск,
кешувати не треба.

**Навіщо.** Єдине місце в проєкті, де пишуться `"GLU"`, `"mg/dL"`… Решта коду про конкретні аналіти
не знає — каталог це **дані**, а не логіка.

**Хто викликає.** `connector/main.cpp` (→ `Normalizer`), `emulator/main.cpp` (→ `SampleGenerator`),
тести `Normalizer` і `SampleGenerator`. Тести **самого** `AnalyteCatalog` — з 1–2 вигаданими записами
(`{"TST", ...}`) через конструктор, щоб не залежати від стандартного набору.

**Чому завжди однаковий результат.** Тести не залежать від файлів і середовища. Не може провалитися →
повертає просто `AnalyteCatalog`, а не `expected<...>`.

Дані (синтетичні):

| code | name | unit | typical_min | typical_max |
|---|---|---|---|---|
| GLU | Glucose | mg/dL | 60 | 200 |
| CRE | Creatinine | mg/dL | 0.5 | 2.0 |
| BUN | Blood Urea Nitrogen | mg/dL | 5 | 30 |
| ALT | Alanine Aminotransferase | U/L | 5 | 80 |
| AST | Aspartate Aminotransferase | U/L | 5 | 80 |
| ALB | Albumin | g/dL | 3.0 | 5.5 |
| TP | Total Protein | g/dL | 5.5 | 8.5 |
| CHOL | Total Cholesterol | mg/dL | 120 | 280 |

**Пізніше (не зараз).** Завантаження з `config/analytes.json` — окрема фабрика `from_json(...)`, що
повертає `expected` (файл може бути пошкоджений). `builtin()` лишиться як значення за замовчуванням.

---

Конструктори / деструктори:

- **Структури** — агрегати, **жодних конструкторів**. Значення за замовчуванням — у полях,
  створення — через designated initializers (`ResultRecord{.seq = 1, .analyte_code = "GLU"}`).
  `operator==` — `= default` (для тестів).
- **`AnalyteCatalog`** — `explicit` конструктор, що приймає `std::vector<AnalyteInfo>` за значенням
  (+ `std::move` у поле); окремо статична `builtin()`. Rule of zero, копіювати можна.

---

## 3. `parser` — текст ↔ записи

```cpp
namespace piccolo::parser {

struct ParseError {
    enum class Code { Empty, TooLarge, UnknownRecordType, BadFieldCount,
                      BadSequence, UnexpectedRecord, MissingHeader,
                      MissingTerminator, BadEscape };
    Code code; std::size_t record_index; std::string detail;
};
template<class T> using Result = tl::expected<T, ParseError>;

struct ParserLimits { std::size_t max_message_bytes = 64*1024; std::size_t max_records = 1000; };

std::vector<std::string_view> split(std::string_view s, char delim);
Result<std::string> unescape(std::string_view field, const model::Delimiters&); // &F& &S& &R& &E&
std::string escape(std::string_view field, const model::Delimiters&);

class AstmParser {                       // текст → AstmMessage
public:
    Result<model::AstmMessage> parse(std::string_view text) const;
private:
    ParserLimits limits_;
};

class AstmSerializer {                   // AstmMessage → текст (для емулятора)
public:
    std::string serialize(const model::AstmMessage&) const;
};

class Normalizer {                       // AstmMessage → плоскі LabResult
public:
    std::vector<model::LabResult> normalize(const model::AstmMessage&,
                                            std::string_view message_id,
                                            std::chrono::system_clock::time_point received_at) const;
private:
    model::AnalyteCatalog catalog_;
};
}
```

Файли:

```
src/parser/
├─ parse_error.hpp       ParseError, Result<T>, ParserLimits
├─ fields.hpp / .cpp     split, escape, unescape
├─ astm_parser.hpp / .cpp
├─ astm_serializer.hpp / .cpp
└─ normalizer.hpp / .cpp
```

Як працює `AstmParser`: текст розбивається на записи по `CR`; перший символ — тип; роздільники
беруться з H-запису (`H|\^&`); порядок записів перевіряє маленька машина станів
(після H — P або L; після P — O; після O — R, O або P…).

`Normalizer`: числа — через `std::from_chars` (не залежить від локалі, на відміну від `std::stod`).

Ключовий тест: `parse(serialize(m)) == m` (round-trip).

### Що роблять функції

Поділ відповідальності: **`AstmParser` — синтаксис** (структура, порядок, поля), **`Normalizer` —
зміст** (числа, відомі коди). Парсер не перетворює числа й не перевіряє коди аналітів.

#### `split(s, delim)`

**Що робить.** Ріже рядок на частини між роздільниками.

```
split("a|b",  '|')  → {"a", "b"}
split("a||b", '|')  → {"a", "", "b"}     ← порожнє поле ЗБЕРІГАЄТЬСЯ
split("a|",   '|')  → {"a", ""}
split("",     '|')  → {""}
split("^^^GLU", '^') → {"", "", "", "GLU"}
```

**Навіщо зберігати порожні поля.** У ASTM зміст поля визначається його **позицією**.
У `R|1|^^^GLU|95|mg/dL||N` прапорець `N` — у 7-му полі лише тому, що 6-те порожнє. Викинеш порожні —
усі наступні поля зсунуться, і `N` стане «одиницею».

**Хто викликає.** Парсер: запис → поля (`|`), поле → компоненти (`^`).

**Підводний камінь.** Повертає `string_view` у вхідний рядок, а не копії. Результат дійсний, поки
живий `s`: `split(std::string("a|b"), '|')` — вже висячі посилання.

#### `unescape(field, d)`

**Що робить.** Відновлює спецсимволи всередині значення поля.

**Навіщо.** Що, як у значенні є `|`? Писати його як є не можна — парсер прийме за кінець поля.
Тому відправник замінює його послідовністю `&F&`, а `unescape` повертає назад.

```
(роздільники за замовчуванням:  поле |   повтор \   компонент ^   escape &)

unescape("A&F&B")  → "A|B"
unescape("x&S&y")  → "x^y"
unescape("1&R&2")  → "1\2"
unescape("a&E&b")  → "a&b"
unescape("plain")  → "plain"        (без змін)
unescape("a&X&b")  → BadEscape      (невідома послідовність)
unescape("abc&F")  → BadEscape      (незакрита)
```

**Підводний камінь.** Символи беруться з `d`, а не жорстко `| ^ \ &`: повідомлення може оголосити
інші роздільники в записі H.

#### `escape(field, d)`

**Що робить.** Зворотне до `unescape`: `"A|B"` → `"A&F&B"`.

**Хто викликає.** `AstmSerializer` (емулятор).

**Підводний камінь.** Спершу замінювати сам escape-символ `&`, інакше `&` у щойно вставлених
послідовностях заекранується вдруге: `"A|B"` → `"A&F&B"` → `"A&E&F&E&B"` ❌.

**Тест.** `unescape(escape(x)) == x` для будь-якого `x`.

#### `AstmParser::parse(text)`

**Що робить.** Перетворює текст повідомлення на дерево `AstmMessage`
(пробіли між записами — лише для читабельності):

```
"H|\^&|||PICCOLO_SIM<CR>  P|1||PAT001<CR>  O|1|SAMPLE001<CR>
 R|1|^^^GLU|95|mg/dL<CR>  R|2|^^^CRE|0.9|mg/dL<CR>  L|1|N<CR>"
→
AstmMessage
├─ header:  sender = "PICCOLO_SIM"
├─ patients[0]:  patient_id = "PAT001"
│  └─ orders[0]:  sample_id = "SAMPLE001"
│     ├─ results[0]:  GLU, "95",  "mg/dL"
│     └─ results[1]:  CRE, "0.9", "mg/dL"
└─ terminator: 'N'
```

**Чого НЕ робить.** Не перетворює `"95"` на число і не перевіряє, чи відомий `GLU` — це робота
`Normalizer`. Парсер перевіряє **синтаксис** («чи правильно складено»), нормалізатор — **зміст**.

**Хто викликає.** `ConnectorService`, коли сесія віддала `DeliverMessage`.

**Кроки:**
1. Порожній текст → `Empty`. Довший за `max_message_bytes` → `TooLarge`. Перевіряти **до** будь-якої
   роботи — не розбирати мегабайт сміття.
2. Розбити на записи по `CR`; порожній хвіст після останнього `CR` ігнорувати.
   Записів більше за `max_records` → `TooLarge`.
3. Перший запис — `H`, щонайменше 5 символів, інакше `MissingHeader`. Символи 1..4 — роздільники:
   `H|\^&` → поле `|`, повтор `\`, компонент `^`, escape `&`. Це поле **не** розбивати і **не**
   unescape-ити — воно саме складається з роздільників.
4. Тип запису = перший символ. Невідомий → `UnknownRecordType`. `C` (коментар) — пропустити.
5. Порядок перевіряє машина станів: H → (P | L); P → O; O → (R | O | P | L); R → (R | O | P | L).
   Порушення (наприклад, R відразу після P) → `UnexpectedRecord` з номером запису.
6. Порядкові номери: P — 1, 2, 3… у межах повідомлення; O — з 1 у межах пацієнта; R — з 1 у межах
   замовлення. `R|1` → `R|3` (пропущено 2) → `BadSequence`.
7. Поля — за індексами з `docs/astm-notes.md`. Полів замало → `BadFieldCount`. Кожне збережене поле —
   через `unescape` (помилка → `BadEscape`).
8. `L` — останній. Щось після нього → `UnexpectedRecord`; немає `L` → `MissingTerminator`.

Перша ж помилка зупиняє розбір — часткового результату немає.

#### `AstmSerializer::serialize(msg)`

**Що робить.** Зворотне до `parse`: дерево → текст.

```
AstmMessage{ PAT001 → SAMPLE001 → [GLU 95 mg/dL] }
→ "H|\^&|||PICCOLO_SIM<CR>P|1||PAT001<CR>O|1|SAMPLE001<CR>R|1|^^^GLU|95|mg/dL<CR>L|1|N<CR>"
```

**Хто викликає.** Емулятор: `SampleGenerator::next()` → `serialize` → `FrameEncoder::split`.

**Правила.**
- Порядок H, P, O, R…, L; кожен запис закінчується `CR`; кожне поле — через `escape`.
- Порожні поля між роздільниками **зберігаються** (див. `split`).
- Порядкові номери пише **як є** зі структур, не перераховує. Так тест може свідомо створити
  повідомлення з `BadSequence` і перевірити, що парсер його відхилить.

**Тест.** `parse(serialize(m)) == m` (round-trip).

#### `Normalizer::normalize(msg, message_id, received_at)`

**Що робить.** «Розплющує» дерево в таблицю: один `LabResult` на кожен запис R, з даними
батьківських P і O.

```
AstmMessage: PAT001 → SAMPLE001 → [GLU "95" mg/dL, CRE "0.9" mg/dL]
→
[ {sample=SAMPLE001, patient=PAT001, analyte=GLU, value_raw="95",  value_numeric=95.0, unit=mg/dL, known=true},
  {sample=SAMPLE001, patient=PAT001, analyte=CRE, value_raw="0.9", value_numeric=0.9,  unit=mg/dL, known=true} ]
```

**Навіщо.** БД і UI працюють з рядками таблиці, а не з деревом.

**Хто викликає.** `ConnectorService` після успішного `parse`.

**Правила полів.**
- `sample_id` — з O, `patient_id` — з P; `analyte`, `value_raw`, `unit`, `flags` — **як прийшли**
  (одиниця не замінюється на «очікувану»).
- `value_numeric` — `std::from_chars` по **всьому** рядку:

  ```
  "95"    → 95.0
  "0.9"   → 0.9
  "<0.5"  → nullopt      (value_raw лишається "<0.5")
  "12abc" → nullopt      (розібрано лише частину)
  ""      → nullopt
  ```

  Чому не `std::stod`: він залежить від локалі (в українській може чекати `0,9`) і кидає винятки.
- `measured_at` — непорожній `measured_at_raw` → значення, інакше `nullopt`.
- `received_at` — **параметр**, а не `now()` всередині: інакше тест не зможе перевірити результат.
- `known_analyte` = `catalog_.is_known(analyte)`.
- Повідомлення без результатів → порожній вектор (не помилка).

---

Конструктори / деструктори:

- **`AstmParser`** — `explicit` конструктор з `ParserLimits` за значенням (можна `= {}`). Rule of zero.
- **`AstmSerializer`** — стану немає, конструкторів немає. Подумай, чи це не вільна функція.
- **`Normalizer`** — `explicit` конструктор з `AnalyteCatalog`. Рішення: зберігати **копію**
  (рекомендовано — малий обʼєкт, немає вимог до часу життя) чи посилання (каталог мусить жити довше,
  поле-посилання забороняє присвоювання). Rule of zero.

---

## 4. `protocol` — E1381

Файли:

```
src/protocol/
├─ control_chars.hpp           ENQ, ACK, NAK, EOT, STX, ETX, ETB, CR, LF
├─ frame.hpp / .cpp            Frame, checksum, to_hex2, FrameEncoder
├─ link_tokenizer.hpp / .cpp   ControlToken, FrameToken, BadFrameToken, LinkToken, LinkTokenizer
├─ session_types.hpp           Action (усі варіанти), SessionConfig, StoreOutcome
├─ receiver_session.hpp / .cpp
└─ sender_session.hpp / .cpp
```

`session_types.hpp` — окремо, бо його включають обидві сесії і `app`, а сесії одна одну не включають.

### 4.1 Кадри

```cpp
namespace piccolo::protocol {

inline constexpr char ENQ=0x05, ACK=0x06, NAK=0x15, EOT=0x04,
                      STX=0x02, ETX=0x03, ETB=0x17, CR=0x0D, LF=0x0A;

std::uint8_t checksum(std::string_view fn_through_etx);   // сума mod 256
std::string  to_hex2(std::uint8_t);                       // "A7"

struct Frame { std::uint8_t number; std::string text; bool is_final; };   // final → ETX

class FrameEncoder {
public:
    static std::string encode(const Frame&);                              // → байти
    static std::vector<Frame> split(std::string_view message, std::size_t max_text = 240);
};
```

Кадр: `STX FN text ETX|ETB C1 C2 CR LF`. FN — 1..7, 0 по колу. Текст ≤ 240 символів.
Контрольна сума — від FN до ETX/ETB включно, mod 256, два hex-символи.

### 4.2 Токенізатор потоку байтів

```cpp
struct ControlToken  { char code; };                       // ENQ / ACK / NAK / EOT
struct FrameToken    { Frame frame; };                     // кадр з валідною сумою
struct BadFrameToken { enum class Reason { Checksum, TooLong, Malformed } reason; };
using LinkToken = std::variant<ControlToken, FrameToken, BadFrameToken>;

class LinkTokenizer {
public:
    std::vector<LinkToken> feed(std::span<const char> bytes);   // 0..N токенів
    void reset();
private:
    std::size_t max_frame_bytes_;
    std::string buffer_;
};
```

Закриває тести «фрагментоване повідомлення» і «кілька повідомлень за одне читання».
Буфер обмежений: кадр довший за ліміт до `ETX` → `BadFrame` і скидання.

### 4.3 Сесії (sans-I/O)

Сесія не має годинника: вона **просить** таймер дією `StartTimer`; драйвер у `app` заводить
`asio::steady_timer` і по спрацюванню викликає `on_timeout()`. У тестах `on_timeout()` викликається вручну.

```cpp
struct SendBytes       { std::string bytes; };
struct StartTimer      { std::chrono::milliseconds after; };
struct StopTimer       {};
struct DeliverMessage  { std::string text; };              // тільки Receiver
struct SessionFinished { bool success; std::string reason; };
using Action = std::variant<SendBytes, StartTimer, StopTimer, DeliverMessage, SessionFinished>;

struct SessionConfig {
    std::chrono::milliseconds sender_reply_timeout{15000};
    std::chrono::milliseconds receiver_timeout{30000};
    std::chrono::milliseconds enq_retry_delay{10000};
    int max_retries = 6;
    std::size_t max_message_bytes = 64*1024;     // ліміт накопиченого тексту (Receiver)
};

enum class StoreOutcome { Stored, Duplicate, Failed };

class ReceiverSession {                                    // connector
public:
    std::vector<Action> on_token(const LinkToken&);
    std::vector<Action> on_timeout();
    std::vector<Action> on_store_result(StoreOutcome);    // ACK останнього кадру — тут
    State state() const;
};

class SenderSession {                                      // emulator
public:
    std::vector<Action> start(std::string message_text);
    std::vector<Action> on_token(const LinkToken&);
    std::vector<Action> on_timeout();
    State state() const;
};
}
```

**`ReceiverSession`**: `Idle → Receiving → AwaitingStore → Receiving → Idle`

| Подія | Стан | Дія |
|---|---|---|
| ENQ | Idle | ACK, StartTimer(30s) → Receiving |
| Кадр, FN очікуваний, проміжний (ETB) | Receiving | дописати текст, ACK, перезапуск таймера |
| Кадр, FN = попередній прийнятий | Receiving | **ACK повторно, текст НЕ дописувати** |
| Кадр, FN очікуваний, фінальний (ETX) | Receiving | DeliverMessage → AwaitingStore (**без ACK**) |
| `on_store_result(Stored / Duplicate)` | AwaitingStore | ACK → Receiving |
| `on_store_result(Failed)` | AwaitingStore | NAK (відправник повторить) |
| BadFrame / неправильний FN | Receiving | NAK |
| EOT | будь-який | StopTimer → Idle, скинути буфер |
| timeout | Receiving | → Idle, скинути буфер, SessionFinished(false) |

**`SenderSession`**: `Idle → WaitEnqAck → WaitFrameAck(i, retries) → Idle`

| Подія | Дія |
|---|---|
| ACK на ENQ | надіслати кадр 0 |
| NAK на ENQ | StartTimer(10s) → ENQ знову |
| ACK на кадр i | наступний кадр або EOT + SessionFinished(true) |
| NAK (або будь-який байт, крім ACK) на кадр i | повтор того ж кадру; retries > 6 → EOT + SessionFinished(false) |
| timeout на ENQ або кадр i | **EOT + SessionFinished(false)** — за E1381 таймаут = завершення, не повтор |

**Дедуплікація на двох рівнях** (тест «втрата ACK без дублікатів»):

1. **Кадр** — ACK пошкодився (відправник бачить не-ACK = NAK) і повторив кадр з тим самим FN →
   receiver підтверджує й не дописує.
2. **Повідомлення** — відправник здався й пізніше надіслав усе заново → `UNIQUE(message_hash)` у БД →
   `Duplicate` = успіх без нового запису.

**Навчальне спрощення профілю** (зафіксувати в `docs/astm-notes.md`): одна сесія ENQ…EOT містить одне
ASTM-повідомлення H…L; кадр з ETX завершує повідомлення; contention (два ENQ одночасно) не підтримується.

### Що роблять функції

#### `checksum(fn_through_etx)`

**Що робить.** Рахує контрольну суму кадру — число 0..255, за яким приймач перевіряє, що байти не
пошкодилися в дорозі.

**Як.** Скласти всі байти від FN до ETX/ETB **включно** (без STX, без самої суми, без CR LF) і взяти
остачу від ділення на 256:

```
кадр:   <STX> 1 H | \ ^ & <CR> <ETX>  E 5  <CR><LF>
              └──── ці байти ─────┘
0x31 + 0x48 + 0x7C + 0x5C + 0x5E + 0x26 + 0x0D + 0x03 = 0x1E5 → mod 256 = 0xE5
```

**Хто викликає.** `FrameEncoder::encode` (рахує при відправці), `LinkTokenizer` (перевіряє при прийомі).

**Підводний камінь.** На MSVC `char` знаковий: байт `0xC8` стане `-56`, і сума вийде неправильною.
Кожен байт перед додаванням — у `unsigned char`.

#### `to_hex2(v)`

**Що робить.** Число → два **великі** hex-символи з ведучим нулем.

```
to_hex2(0xE5) → "E5"
to_hex2(0x0A) → "0A"     (не "A")
to_hex2(0x00) → "00"
```

**Навіщо.** Сума передається як **два ASCII-символи**, а не як один байт: так вона ніколи не збіжиться
з керуючим символом (сума `0x03` у вигляді байта приймач прийняв би за `ETX`).

#### `FrameEncoder::encode(frame)`

**Що робить.** `Frame` → байти для відправки.

```
Frame{number=1, text="H|\^&<CR>", is_final=true}
→ <STX> '1' H|\^&<CR> <ETX> 'E' '5' <CR> <LF>

Frame{number=2, text="...", is_final=false}
→ <STX> '2' ... <ETB> C1 C2 <CR> <LF>       (не фінальний → ETB)
```

**Хто викликає.** `SenderSession` (в емуляторі — через `FaultInjector`).

**Передумови.** `number` 0..7; `text` ≤ 240 і без керуючих символів (`STX ETX ETB ENQ EOT ACK NAK LF`).
`CR` у тексті дозволений — ним закінчуються записи.

#### `FrameEncoder::split(message, max_text)`

**Що робить.** Ріже довге повідомлення на кадри: в один кадр влазить не більше 240 символів.

```
500 символів → [ {FN=1, 240 симв., ETB}, {FN=2, 240 симв., ETB}, {FN=3, 20 симв., ETX} ]
100 символів → [ {FN=1, 100 симв., ETX} ]
""           → []          (порожнє повідомлення не передаємо — перевіряє викликач)
```

Номери йдуть по колу: 1, 2, … 7, 0, 1, …

**Навіщо номер кадру.** Щоб приймач відрізнив **новий** кадр від **повтору** того самого
(див. `ReceiverSession`).

#### `LinkTokenizer::feed(bytes)`

**Що робить.** Перетворює «сирий» потік байтів на осмислені події — токени.

**Навіщо.** COM-порт не знає про кадри. За одне читання може прийти пів кадру, два кадри разом або
`ACK` разом із кадром. Токенізатор збирає шматки і розрізає склеєне. Стан зберігається між викликами.

```
feed("\x05")                   → [ENQ]
feed("\x02" "1H|\^")           → []                       (кадр ще не завершено — чекаємо)
feed("&\r\x03" "E5\r\n")       → [Frame{1, "H|\^&\r", final}]
feed(<кадр1><кадр2>)           → [Frame, Frame]           (два кадри за одне читання)
feed(<кадр із сумою "00">)     → [BadFrame(Checksum)]
feed("xyz\x06")                → [ACK]                    (шум ігнорується)
```

**Правила.**
- **Поза кадром:** `ENQ ACK NAK EOT` → одразу `ControlToken`; `STX` → почати кадр; інше — шум.
- **Усередині кадру:** накопичувати до `ETX`/`ETB`, потім чекати 2 hex-символи + `CR LF`.
  FN не `'0'..'7'` або немає `CR LF` → `BadFrame(Malformed)`; сума не та → `BadFrame(Checksum)`;
  інакше → `FrameToken`.
- `ENQ`/`EOT` посеред кадру → поточний кадр = `BadFrame(Malformed)`, далі обробити сам символ.
- `STX` посеред кадру → поточний = `Malformed`, почати новий.
- Кадр довший за `max_frame_bytes` → `BadFrame(TooLong)`, ігнорувати все до наступного `STX`
  (памʼять обмежена навіть при сміттєвому вході).

**Хто викликає.** `ConnectorService` і `EmulatorService` — на кожен шматок від транспорту.

#### `LinkTokenizer::reset()`

**Що робить.** Викидає незавершений кадр.

**Коли.** Після EOT, таймауту, перепідключення: половина кадру зі старого зʼєднання не повинна
«склеїтися» з даними нового.

#### `ReceiverSession::on_token(token)` (connector)

**Що робить.** Реагує на подію від приладу й каже, **що зробити у відповідь**. Сама нічого не
надсилає — повертає список дій.

```
стан Idle,       ENQ                       → [Send(ACK), StartTimer(30s)]        → Receiving
стан Receiving,  Frame{FN=1, ETB}          → [Send(ACK), StartTimer(30s)]        (текст дописано)
стан Receiving,  Frame{FN=1, ETB} ще раз   → [Send(ACK)]                         (повтор: текст НЕ дописано)
стан Receiving,  Frame{FN=2, ETX}          → [StopTimer, DeliverMessage(текст)]  → AwaitingStore
стан Receiving,  BadFrame / неочікуваний FN → [Send(NAK)]
будь-який,       EOT                       → [StopTimer]                         → Idle
```

**Навіщо список дій.** Тест без порту і без таймерів: подав токен — перевірив вектор.

**Правила.**
- Очікуваний FN після ENQ — `1`; після прийнятого кадру — `(fn + 1) % 8`.
- «Повтор» = FN дорівнює **останньому прийнятому**. Так буває, коли наш ACK пошкодився: прилад
  вважає, що кадр не дійшов, і шле його ще раз. Підтвердити, але **не дописувати** — інакше дубль тексту.
- Накопичений текст більший за `max_message_bytes` → скинути буфер, ігнорувати кадри до EOT,
  `SessionFinished(false, "too large")`.
- Подія, не описана для поточного стану (кадр в Idle, ENQ у Receiving) → порожній список.
  Сесія ніколи не «падає».

#### `ReceiverSession::on_store_result(outcome)`

**Що робить.** Отримує відповідь «чи збереглося в БД» — і **лише тоді** відповідає приладу на
фінальний кадр.

```
Stored     → [Send(ACK)]    прилад знає: дані в безпеці
Duplicate  → [Send(ACK)]    вже маємо — теж успіх
Failed     → [Send(NAK)]    прилад повторить фінальний кадр
```

**Навіщо.** Вимога ТЗ: не підтверджувати до завершення транзакції. Якщо відповісти ACK раніше, а БД
впаде — прилад вважатиме, що все передав, і дані загубляться назавжди.

**Підводний камінь.** Текст фінального кадру до цього моменту тримати **окремо**. `Failed` → його
викинути, а очікуваний FN **не** зсувати: прилад повторить той самий кадр, і це має бути прийнято
як **новий** фінальний кадр, а не як «повтор».

Поза `AwaitingStore` → порожній список.

#### `ReceiverSession::on_timeout()`

**Що робить.** Викликається, коли 30 с від приладу нічого не надходило → скинути буфер, `Idle`,
`SessionFinished(false)`.

**Навіщо.** Прилад «зник» посеред передачі (вимкнули, витягли кабель) — не чекати вічно.

#### `ReceiverSession::state()` — поточний стан для UI і тестів.

#### `SenderSession::start(text)` (emulator)

**Що робить.** Починає передачу повідомлення: ріже його `FrameEncoder::split` і просить лінію.

```
start("H|...L|1|N<CR>")  → [Send(ENQ), StartTimer(15s)]     → WaitEnqAck
```

Лише в `Idle`; в іншому стані → порожній список.

#### `SenderSession::on_token(token)`

```
WaitEnqAck,    ACK          → [Send(кадр 1), StartTimer(15s)]
WaitEnqAck,    NAK          → [StartTimer(10s)]                         (приймач зайнятий — пізніше)
WaitFrameAck,  ACK          → [Send(наступний кадр), StartTimer(15s)]
                               або, якщо кадр був останній: [Send(EOT), SessionFinished(true)]
WaitFrameAck,  NAK / сміття → [Send(той самий кадр), StartTimer(15s)]   (retries + 1)
                               retries > 6 → [Send(EOT), SessionFinished(false)]
```

Будь-що, крім ACK, у відповідь на кадр = NAK (пошкоджений ACK не можна вважати підтвердженням).

#### `SenderSession::on_timeout()`

```
чекали 10 с після NAK на ENQ  → [Send(ENQ), StartTimer(15s)]          (спробувати ще раз)
чекали відповідь 15 с         → [Send(EOT), SessionFinished(false)]
```

**Чому таймаут ≠ повтор.** За E1381 повтор — лише після NAK. Мовчання = проблема з лінією,
передачу треба завершити.

---

Конструктори / деструктори:

- **`FrameEncoder`** — лише статичні функції, конструкторів немає (або вільні функції в namespace).
- **`LinkTokenizer`** — `explicit` конструктор з `max_frame_bytes` (за замовчуванням 247). Rule of zero.
- **`ReceiverSession` / `SenderSession`** — `explicit` конструктор з `SessionConfig` за значенням.
  Початковий стан (`Idle`, лічильники = 0) — **ініціалізатори полів**, не тіло конструктора.
  Rule of zero: сесія — значення, її можна копіювати (зручно в тестах).

---

## 5. `transport` — байти

```cpp
namespace piccolo::transport {

struct TransportHandlers {
    std::function<void(std::span<const char>)> on_data;
    std::function<void(std::error_code)>        on_error;    // розрив, помилка
};

class ITransport {
public:
    virtual void start(TransportHandlers) = 0;    // почати читання
    virtual bool send(std::string bytes) = 0;     // false — черга переповнена
    virtual void close() = 0;
};

class InMemoryTransport : public ITransport, public std::enable_shared_from_this<InMemoryTransport> {
public:
    static std::pair<std::shared_ptr<InMemoryTransport>, std::shared_ptr<InMemoryTransport>>
        make_pair(boost::asio::io_context&, std::size_t max_chunk = SIZE_MAX);
    void simulate_disconnect();
private:
    std::weak_ptr<InMemoryTransport> peer_;
    // ...
};

struct SerialConfig { std::string port; unsigned baud = 9600; /* 8N1 */ };

class SerialTransport : public ITransport, public std::enable_shared_from_this<SerialTransport> {
public:
    static std::shared_ptr<SerialTransport> create(boost::asio::any_io_executor, SerialConfig);
    std::error_code open();
private:
    boost::asio::strand<boost::asio::any_io_executor> strand_;
    boost::asio::serial_port port_;
    std::array<char, 512> read_buf_;
    std::deque<std::string> write_queue_;          // обмежена!
};
}
```

Файли:

```
src/transport/
├─ transport.hpp                    TransportHandlers, ITransport
├─ in_memory_transport.hpp / .cpp
└─ serial_transport.hpp / .cpp      SerialConfig, SerialTransport
```

- `InMemoryTransport` теж через asio (`post` на `io_context`) — та сама асинхронність, що й у COM.
  `max_chunk` штучно ріже дані.
- Колбеки викликаються тільки на strand транспорту.
- Час життя: `shared_from_this()` захоплюється в кожен async-хендлер.

### Що роблять функції

#### `ITransport::start(handlers)`

**Що робить.** «Почни слухати лінію і повідомляй мене». Запамʼятовує два колбеки й запускає цикл
асинхронного читання:
- `on_data` — прийшли байти (шматок довільного розміру, від 1 байта);
- `on_error` — лінія впала (розрив, помилка, кінець потоку).

**Хто викликає.** `ConnectorService` / `EmulatorService` — одразу після створення транспорту.

**Правила.** Викликається **один раз**. `on_error` — теж один раз, після нього читання припиняється.

#### `ITransport::send(bytes)`

**Що робить.** «Надішли це» — кладе байти в чергу й **одразу повертається**, не чекаючи фактичної
передачі.

**Навіщо не чекати.** 9600 бод ≈ 1 мс на байт; кадр 247 байт ≈ 0,25 с. Блокувати на цей час потік,
який ще й читає, не можна.

```
send("\x06")    → true     (у черзі, піде, коли попередні записи завершаться)
send(<кадр>)    → false    (черга повна — нічого не додано)
після close()   → false
```

**Правила.** Записи йдуть **по одному, у порядку черги** (байти двох кадрів не можуть перемішатися).
Черга **обмежена** — якщо лінія «зависла», вона не росте безкінечно (вимога ТЗ). Викликається лише
з IO-потоку — записати в коментарі інтерфейсу.

#### `ITransport::close()`

**Що робить.** «Закрий лінію»: скасувати всі операції, закрити ресурс. Ідемпотентний (повторний
виклик нічого не робить).

**Підводний камінь.** Скасовані операції завершуються з `operation_aborted`. Це **не** передається в
`on_error`: це наша власна дія, а не збій. Інакше власний `close()` запускав би перепідключення.

#### `InMemoryTransport::make_pair(io, max_chunk)`

**Що робить.** Створює «віртуальний кабель» у памʼяті — два зʼєднані кінці.

```
auto [a, b] = InMemoryTransport::make_pair(io, 1);
a->send("ABC")  →  у b: on_data("A"), on_data("B"), on_data("C")     (max_chunk = 1)
b->send("\x06") →  у a: on_data("\x06")
```

**Навіщо.** Тести всього ланцюжка (емулятор ↔ connector) без com0com і драйверів. `max_chunk` —
для тесту «фрагментоване повідомлення».

**Підводний камінь.** Доставка — через `post` на `io_context`, **ніколи не всередині `send`**.
Інакше: сесія викликала `send(ACK)` → той одразу викликав `on_data` у сусіда → сусід відповів `send` →
у першої сесії `on_data`, хоча вона ще не вийшла з попередньої обробки (реентерабельність — стан
напівоновлений).

#### `InMemoryTransport::simulate_disconnect()`

**Що робить.** Обидва кінці отримують `on_error`, ніби кабель витягли. Для тесту «розрив звʼязку →
відновлення».

#### `SerialTransport::create(executor, cfg)`

**Що робить.** Лише створює обʼєкт у `shared_ptr`. Порт **не відкриває**.

#### `SerialTransport::open()`

**Що робить.** Відкриває `cfg.port` і налаштовує: швидкість з конфігу, 8 біт даних, без парності,
1 стоп-біт, без керування потоком (8N1).

```
open()  → {}                       (успіх)
open()  → error "not found"        (COM11 не існує — com0com не встановлено)
open()  → error "access denied"    (порт зайнятий іншою програмою)
```

**Навіщо окремо від конструктора.** Відкриття може провалитися, а конструктор без винятків не може
повернути помилку. `start()` — лише після успішного `open()`.

---

Конструктори / деструктори:

- **`ITransport`** — публічний `virtual ~ITransport() = default`; копіювання/переміщення `= delete`.
- **`InMemoryTransport`** — конструктор **приватний**: обʼєкти створюються тільки парами і тільки в
  `shared_ptr` (інакше `shared_from_this()` → `bad_weak_ptr`). Вхід — `make_pair`.
  - `std::make_shared` не викличе приватний конструктор → passkey-ідіома або
    `std::shared_ptr<T>(new T(...))`. Обери й поясни.
  - Сусід — **`weak_ptr`**: два `shared_ptr` один на одного = цикл = витік.
  - Деструктор `= default`; не викликати `shared_from_this()` у конструкторі/деструкторі.
- **`SerialTransport`** — конструктор **приватний**, вхід — `create(executor, SerialConfig)`.
  Конструктор **не відкриває порт** — це `open()` з `std::error_code`. Деструктор `= default`
  (поки живе async-операція, вона тримає `shared_ptr`; порт закриє `serial_port`).

---

## 6. `storage` — SQLite

```cpp
namespace piccolo::storage {

struct DbCloser      { void operator()(sqlite3*) const noexcept; };
struct StmtFinalizer { void operator()(sqlite3_stmt*) const noexcept; };
using DbHandle = std::unique_ptr<sqlite3, DbCloser>;

class Statement {
public:
    static tl::expected<Statement, DbError> prepare(sqlite3*, std::string_view sql);
    void bind(int idx, std::string_view); void bind(int idx, double); void bind_null(int idx);
    StepResult step();                              // Row / Done / Error
    void reset();
private:
    std::unique_ptr<sqlite3_stmt, StmtFinalizer> stmt_;
};

class Transaction {                                 // BEGIN IMMEDIATE / ROLLBACK, якщо не commit
public:
    static tl::expected<Transaction, DbError> begin(sqlite3*);
    tl::expected<void, DbError> commit();
private:
    sqlite3* db_;
    bool committed_ = false;
};

struct IncomingMessage {
    std::string message_id;                         // FNV-1a 64 від raw, hex
    std::string raw;
    std::chrono::system_clock::time_point received_at;
    bool parsed_ok;
    std::vector<model::LabResult> results;          // порожньо, якщо !parsed_ok
};

enum class StoreResult { Stored, Duplicate, Failed };   // своє, НЕ protocol::StoreOutcome

class IResultRepository {
public:
    virtual StoreResult store(const IncomingMessage&) = 0;
    virtual std::vector<model::LabResult> recent(std::size_t limit) = 0;
};

class SqliteResultRepository : public IResultRepository {
public:
    static tl::expected<std::unique_ptr<SqliteResultRepository>, DbError> open(const std::string& path);
private:
    DbHandle db_;                                   // ← ПЕРШИМ
    Statement insert_message_, insert_result_;      // ← ПІСЛЯ db_
};

std::string message_hash(std::string_view raw);    // FNV-1a 64 → 16 hex
}
```

Файли:

```
src/storage/
├─ sqlite_raii.hpp / .cpp               DbError, DbCloser, StmtFinalizer, DbHandle, Statement, Transaction
├─ result_repository.hpp                IncomingMessage, StoreResult, IResultRepository
├─ sqlite_result_repository.hpp / .cpp
└─ message_hash.hpp / .cpp
```

- `result_repository.hpp` не включає SQLite: тести з `FailingRepository` і `app` працюють з інтерфейсом,
  не знаючи про `sqlite3.h`.
- `StoreResult` — власний тип storage. `storage` не залежить від `protocol` (див. розділ 0);
  перетворення `StoreResult → protocol::StoreOutcome` робить `ConnectorService`.

Схема:

```
messages(id INTEGER PK, message_hash TEXT NOT NULL UNIQUE, raw TEXT NOT NULL,
         received_at TEXT NOT NULL, parsed_ok INTEGER NOT NULL)
results (id INTEGER PK, message_id INTEGER NOT NULL REFERENCES messages(id),
         sample_id, patient_id, analyte, value_raw, value_num REAL NULL,
         unit, flags, measured_at NULL, known INTEGER)
INDEX results(sample_id)
```

Рішення:

- `std::hash` **не підходить** — нестабільний між компіляторами; FNV-1a 64 пишеш сам.
- Нерозпарсене повідомлення теж зберігається (`parsed_ok=0`) — сирі дані не губляться.
- Дублікат: `INSERT` → `SQLITE_CONSTRAINT_UNIQUE` → `Duplicate`. **Не** «SELECT, потім INSERT».
- Транзакція охоплює `messages` + всі `results`; `Stored` — тільки після успішного `commit()`.
- Версія схеми — `PRAGMA user_version`.
- `IResultRepository` потрібен для тесту «помилка БД» (`FailingRepository` → ACK не надсилається).

### Що роблять функції

#### `DbCloser` / `StmtFinalizer`

**Що роблять.** Пояснюють `unique_ptr`, **як прибрати за собою**: `sqlite3_close` для БД,
`sqlite3_finalize` для statement. Для `nullptr` — нічого.

**Підводний камінь.** Саме `sqlite3_close`, а не `sqlite3_close_v2`: `_v2` мовчки відкладає закриття,
якщо лишилися незакриті statements, і сховає помилку порядку полів (див. `SqliteResultRepository`).

#### `DbError`

Код SQLite + текст помилки (`sqlite3_errmsg`) — щоб у лозі було видно, **що** саме сталося.

#### `Statement::prepare(db, sql)`

**Що робить.** «Компілює» SQL-запит один раз, щоб потім виконувати його багато разів з різними
значеннями.

```
prepare(db, "INSERT INTO results(sample_id, value_num) VALUES (?, ?)")  → Statement
prepare(db, "INSERT INTO resutls ...")                                   → DbError "no such table"
```

**Навіщо.** Запит готується один раз при `open()`, а не на кожне повідомлення — швидше. І значення
підставляються через `bind`, а не склеюванням рядків — SQL-інʼєкція неможлива.

#### `Statement::bind(idx, value)` / `bind_null(idx)`

**Що робить.** Підставляє значення замість `?` у підготовленому запиті.

```
"INSERT INTO results(sample_id, value_num) VALUES (?, ?)"
bind(1, "SAMPLE001")       ← індекси з 1, не з 0!
bind(2, 95.0)              або bind_null(2), якщо value_numeric == nullopt
```

**Підводний камінь.** Рядки — з прапорцем `SQLITE_TRANSIENT` (SQLite робить власну копію). Інакше
SQLite зберігає вказівник на твій `string_view`, а той може «померти» раніше, ніж виконається `step()`.

#### `Statement::step()`

**Що робить.** Виконує запит (або читає наступний рядок результату).

```
INSERT успішний            → Done
SELECT: є ще рядок         → Row      (читай колонки, потім step() знову)
SELECT: рядки скінчилися   → Done
INSERT з тим самим hash    → Error, код SQLITE_CONSTRAINT_UNIQUE
```

#### `Statement::reset()`

**Що робить.** Повертає statement у початковий стан і очищає підставлені значення
(`sqlite3_reset` + `sqlite3_clear_bindings`) — щоб використати той самий запит для наступного рядка.

#### `Transaction::begin(db)`

**Що робить.** «З цього моменту — все або нічого». Виконує `BEGIN IMMEDIATE`.

**Чому `IMMEDIATE`.** Блокування на запис береться одразу, а не при першому `INSERT` — немає ситуації,
коли транзакція вже почалася, а записати не може.

#### `Transaction::commit()`

**Що робить.** Фіксує всі зміни (`COMMIT`). Успіх → `committed_ = true`. Невдача → лишається
не-committed, і деструктор зробить `ROLLBACK`. Повторний `commit()` → помилка.

```
begin → INSERT message ✓ → INSERT result 1 ✓ → INSERT result 2 ✗ → return Failed
                                                                     └→ ~Transaction: ROLLBACK
Результат: у БД немає НІЧОГО з цього повідомлення (а не «половина результатів»).
```

#### `message_hash(raw)`

**Що робить.** Рахує «відбиток» тексту: однаковий текст → завжди однаковий хеш; інший текст →
(практично завжди) інший.

```
message_hash("")   → "cbf29ce484222325"
message_hash("a")  → "af63dc4c8601ec8c"
```

**Навіщо.** Дедуплікація: прилад повторно надіслав те саме повідомлення → той самий хеш →
`UNIQUE(message_hash)` у БД не дасть вставити вдруге.

**Чому не `std::hash`.** Його результат не гарантований стандартом і може змінитися з оновленням
компілятора. Хеш зберігається в БД роками — він мусить бути стабільним.

**Як (FNV-1a 64).** Старт `h = 14695981039346656037`; для кожного байта: `h ^= byte; h *= 1099511628211`.
Тип `std::uint64_t` — переповнення беззнакових визначене стандартом (mod 2⁶⁴). Вихід — 16 малих
hex-символів із ведучими нулями.

#### `SqliteResultRepository::open(path)`

**Що робить.** Відкриває (або створює) файл БД і готує його до роботи.

**Кроки.**
1. Відкрити файл на читання/запис, створити, якщо немає. Для тестів `path = ":memory:"` — БД у памʼяті,
   зникає після закриття.
2. `PRAGMA foreign_keys = ON` (у SQLite за замовчуванням вимкнено!).
3. Перевірити версію схеми `PRAGMA user_version`:
   - `0` — нова БД → створити таблиці й індекс, записати `1`;
   - `1` — вже створена → нічого;
   - більше — БД від новішої версії програми → помилка.
4. Підготувати statements.

Будь-яка помилка → `DbError` (connector не стартує й пише причину).

#### `SqliteResultRepository::store(msg)`

**Що робить.** Атомарно зберігає повідомлення і всі його результати. Ніколи не кидає.

```
нове повідомлення                 → Stored
те саме повідомлення ще раз       → Duplicate    (у БД нічого не змінилося)
диск повний / файл заблокований   → Failed       (у БД нічого не змінилося)
```

**Кроки.**
1. `begin()`; невдача → `Failed`.
2. INSERT у `messages`. `SQLITE_CONSTRAINT_UNIQUE` → `Duplicate` (транзакцію відкотить деструктор);
   інша помилка → `Failed`.
3. `id = sqlite3_last_insert_rowid()`; INSERT кожного результату з цим `id`; помилка → `Failed`.
4. `commit()`; невдача → `Failed`; інакше → `Stored`.

**Підводний камінь.** Дублікат визначається помилкою `UNIQUE`, а не попереднім `SELECT`. «Спершу
перевірити, потім вставити» — два кроки, між якими стан може змінитися.

#### `SqliteResultRepository::recent(limit)`

**Що робить.** Повертає останні `limit` результатів (новіші першими); `message_id` — хеш через JOIN
з `messages`.

**Хто викликає.** UI при старті — заповнити таблицю тим, що вже є в БД. Помилка → порожній вектор.

---

Конструктори / деструктори:

- **`DbCloser` / `StmtFinalizer`** — без стану, конструкторів немає; `operator()` — `noexcept`.
- **`Statement`** — конструктор **приватний** (приймає готовий `sqlite3_stmt*`), вхід — `prepare()`.
  Деструктор не писати (`unique_ptr` викличе `sqlite3_finalize`). Rule of zero → **move-only** автоматично.
- **`Transaction`** — найважливіший RAII-клас:
  - Конструктор **приватний** (лише запамʼятовує `db_`); `begin()` виконує `BEGIN IMMEDIATE`.
  - **Свій деструктор**: якщо `!committed_` → `ROLLBACK`; `noexcept`, помилку ігнорує.
    Будь-який ранній `return` у `store()` → автоматичний відкат.
  - Копіювання — `delete`.
  - Переміщення (бо `begin()` повертає за значенням): **або** дозволити move і в move-конструкторі
    «спустошити» джерело (`db_ = nullptr`, деструктор при `nullptr` нічого не робить), **або**
    заборонити move і повертати `std::optional<Transaction>`. Обери й поясни.
- **`IResultRepository`** — `virtual`-деструктор `= default`, копіювання/переміщення `= delete`.
- **`SqliteResultRepository`** — конструктор **приватний** (приймає `DbHandle` + готові statements);
  вхід — `open(path)`: відкрити БД, створити схему, перевірити `user_version`, підготувати statements.
  Деструктор `= default`, **але `db_` оголошується першим**: statements мають фіналізуватися до
  закриття БД (інакше `sqlite3_close` → `SQLITE_BUSY`, БД лишається відкритою).

---

## 7. `app` — збирання

Файли (бібліотеки застосунків живуть у своїх папках, не в `src/`):

```
connector/
├─ CMakeLists.txt                  connector_lib + connector.exe
├─ connector_config.hpp / .cpp     ConnectorConfig, from_json, load_config
├─ connector_observer.hpp          LinkState, IConnectorObserver
├─ connector_service.hpp / .cpp    TransportFactory, ConnectorService
└─ main.cpp                        тонкий: конфіг → сервіс → чекати Ctrl+C → stop
emulator/
├─ CMakeLists.txt                  emulator_lib + emulator.exe
├─ emulator_config.hpp / .cpp      EmulatorConfig, FaultScenario, from_json, load_config
├─ sample_generator.hpp / .cpp
├─ fault_injector.hpp / .cpp
├─ emulator_service.hpp / .cpp
└─ main.cpp
```

`main.cpp` не входить у `*_lib` — інакше тести, що лінкуються з бібліотекою, отримають другий `main`.
`connector_observer.hpp` — окремо, щоб `ui` включав інтерфейс без усього `ConnectorService`.

### 7.1 Connector

```cpp
namespace piccolo::app {

enum class LinkState { Disconnected, Connecting, Idle, Receiving };

class IConnectorObserver {                       // викликається з IO-потоку!
public:
    virtual void on_link_state(LinkState) = 0;
    virtual void on_log(spdlog::level::level_enum, std::string text) = 0;
    virtual void on_results(std::vector<model::LabResult>) = 0;
};

using TransportFactory =
    std::function<std::shared_ptr<transport::ITransport>(boost::asio::any_io_executor)>;

class ConnectorService {
public:
    void start();                                // запускає IO-потік
    void stop();                                 // close → stop io → join; ідемпотентний
private:
    ConnectorConfig cfg_;
    IConnectorObserver* observer_;               // не володіє, має жити довше
    std::unique_ptr<storage::IResultRepository> repo_;
    TransportFactory make_transport_;
    boost::asio::io_context io_;
    boost::asio::steady_timer session_timer_, reconnect_timer_;
    std::shared_ptr<transport::ITransport> transport_;
    protocol::LinkTokenizer tokenizer_;
    protocol::ReceiverSession session_;
    parser::AstmParser parser_;
    parser::Normalizer normalizer_;
    std::jthread io_thread_;                     // ← ОСТАННІМ

    void on_data(std::span<const char>);                    // → tokenizer → session
    void execute(const std::vector<protocol::Action>&);     // інтерпретатор дій
    void on_transport_error(std::error_code);               // → reconnect з backoff
};
}
```

- `repo_->store()` повертає `storage::StoreResult`; сервіс перетворює його на `protocol::StoreOutcome`
  перед `session_.on_store_result(...)`.
- `TransportFactory`: у продакшені створює `SerialTransport`, у тестах — кінець `InMemoryTransport`;
  перепідключення = повторний виклик фабрики.
- `execute()` і всі asio-хендлери — у `try/catch`: виняток логується, не виходить за межі колбека.

#### Що роблять функції

`ConnectorService` — «диригент»: сам нічого не парсить і не зберігає, а передає дані між модулями й
виконує те, що просять сесія і транспорт.

##### `start()`

**Що робить.** Запускає connector: підключитися до порту й почати слухати.

**Кроки.**
1. Створити транспорт фабрикою. Не вдалося (порту немає) → запланувати перепідключення (див.
   `on_transport_error`) — програма **не** завершується.
2. `transport_->start(...)` з колбеками, які викликають `on_data` / `on_transport_error`.
3. Повідомити observer: `Idle`. Запустити `io_thread_` з `io_.run()` (з work guard — інакше `run()`
   одразу завершиться, якщо в цей момент немає задач).

Повторний `start()` без `stop()` — нічого не робить.

##### `stop()`

**Що робить.** Коректно зупиняє connector (вимога ТЗ «коректна зупинка»).

**Кроки.** Не запущено → нічого. Інакше: `post` у `io_` задачу «закрити транспорт, скасувати таймери,
зняти work guard» → дочекатися потоку (`join`) → observer: `Disconnected`.

**Підводний камінь.** **Не можна** викликати з IO-потоку: потік чекатиме сам на себе (deadlock).
Записати в коментарі.

##### `on_data(bytes)`

**Що робить.** Транспорт приніс байти → токенізатор → кожен токен у сесію → виконати її дії:

```
bytes → tokenizer_.feed(bytes) → [ENQ]
      → session_.on_token(ENQ)  → [Send(ACK), StartTimer(30s)]
      → execute(...)
```

##### `execute(actions)`

**Що робить.** «Інтерпретатор»: перетворює кожну дію сесії на реальну операцію.

```
Send(ACK)          → transport_->send("\x06")          (false → лог помилки)
StartTimer(30s)    → session_timer_ на 30 с; спрацював (не скасований) → execute(session_.on_timeout())
StopTimer          → скасувати session_timer_
DeliverMessage(t)  → handle_message(t) → outcome → execute(session_.on_store_result(outcome))
SessionFinished    → лог; observer: Idle
```

**Навіщо окремо.** Сесія лишається чистою логікою (тестується без I/O), а вся «брудна» робота — тут.

##### `handle_message(text)` (приватна)

**Що робить.** Повний шлях повідомлення від тексту до БД.

**Кроки.**
1. `received_at = now()` — **тут**, а не в `Normalizer`; `id = message_hash(text)`.
2. `parser_.parse(text)`: успіх → `normalizer_.normalize(...)`; помилка → `parsed_ok = false` + лог
   (сирий текст усе одно буде збережено).
3. `repo_->store(IncomingMessage{...})`.
4. За результатом:

   ```
   Stored     → observer_->on_results(rows)  → нові рядки в UI
   Duplicate  → лог info "повтор, пропущено"
   Failed     → лог error
   ```
5. Перетворити `StoreResult` → `StoreOutcome` і повернути.

##### `on_transport_error(ec)`

**Що робить.** Лінія впала → прибрати стан і спробувати підключитися знову (вимога ТЗ «розрив звʼязку,
відновлення»).

**Кроки.**
1. Лог; observer: `Disconnected`.
2. `tokenizer_.reset()`; сесію — у початковий стан (новий `ReceiverSession`); транспорт закрити.
3. Через `reconnect_timer_` — нова спроба через фабрику, з наростаючою паузою (backoff):

   ```
   розрив → 1 с → спроба ✗ → 2 с → спроба ✗ → 4 с → … → 30 с → 30 с → спроба ✓ → пауза знову 1 с
   ```

**Навіщо backoff.** Якщо порт зник надовго, не «молотити» спробами щомиті, але й не чекати довго,
коли він повернувся швидко.

**Observer** — усі його методи викликаються **з IO-потоку** (важливо для UI, див. розділ 8).

---

Конструктори / деструктори:

- **`IConnectorObserver`** — `virtual`-деструктор `= default`, копіювання/переміщення `= delete`.
- **`ConnectorService`**:
  - Конструктор: `ConnectorConfig` за значенням (+ move); `std::unique_ptr<IResultRepository>` за
    значенням (передача володіння); `TransportFactory` за значенням; `IConnectorObserver*` —
    **не володіє**, observer живе довше (коментар біля поля).
  - Конструктор **не запускає потік і не відкриває порт** — це `start()` (потік не повинен
    користуватися `this` до повної ініціалізації полів).
  - **Свій деструктор**: викликає `stop()`, тому `stop()` — ідемпотентний (повторно й без `start()`).
  - `io_thread_` — **останнім полем**: знищиться першим і зробить `join` до знищення `io_`,
    таймерів і `repo_`.
  - Копіювання і переміщення — `delete` (потік і хендлери тримають `this`).

### 7.2 Emulator

```cpp
class SampleGenerator {                          // seed з конфігу → відтворювані тести
public:
    model::AstmMessage next();
private:
    std::mt19937 rng_;
    model::AnalyteCatalog catalog_;
};

struct FaultScenario {
    enum class Kind { CorruptChecksum, WrongFrameNumber, DropFrame, IgnoreAck,
                      Delay, Disconnect, DuplicateMessage };
    Kind kind; std::size_t frame_index; std::chrono::milliseconds delay{};
};

struct InjectedFrame {
    std::optional<std::string> bytes;             // nullopt = «загубити» кадр
    std::chrono::milliseconds delay{};            // затримати відправку
    bool disconnect_after = false;                // розірвати звʼязок після кадру
};

class FaultInjector {
public:
    InjectedFrame apply(std::size_t frame_index, const protocol::Frame&);
    bool should_ignore_ack(std::size_t frame_index);
    bool should_duplicate_message();
private:
    std::vector<FaultScenario> scenarios_;
};

class EmulatorService {          // generator → serializer → SenderSession → FaultInjector → transport
public:
    void run(std::size_t message_count);
};
```

«Втрата ACK» моделюється через `IgnoreAck`: емулятор вважає ACK пошкодженим (= NAK) і повторює кадр.

#### Що роблять функції

##### `SampleGenerator::next()`

**Що робить.** Вигадує одне правдоподібне повідомлення приладу.

```
SampleGenerator gen{seed=42, catalog};
gen.next() → PAT001 → SAMPLE000001 → [GLU "112.4" mg/dL N, CRE "1.13" mg/dL N, ALT "37" U/L N, ...]
gen.next() → PAT002 → SAMPLE000002 → [...]
```

**Правила.**
- H: відправник `"PICCOLO_SIM"`. P/O: `patient_id` і `sample_id` — з лічильників.
- R: аналіти з каталогу; значення — випадкове в `[typical_min, typical_max]`, з фіксованою кількістю
  знаків після коми; одиниця — з каталогу; прапорець `"N"`.
- Час — **синтетичний** (стартова дата + лічильник), а не `now()`.

**Навіщо детермінованість.** Однаковий seed → однакові повідомлення → тест може порівняти точний
результат.

**Підводний камінь.** `std::mt19937` однаковий на всіх компіляторах, а `uniform_real_distribution` — ні
(залежить від STL). На одному компіляторі детермінованість є — для тестів цього досить.

##### `FaultInjector::apply(frame_index, frame)`

**Що робить.** Вирішує, **як** відправити кадр: нормально чи зі «зламом» за сценарієм з конфігу.

```
сценарії: [ {CorruptChecksum, frame_index=1} ]

apply(0, кадр0)  → bytes = нормальний кадр
apply(1, кадр1)  → bytes = кадр із сумою "E6" замість "E5"     ← сценарій спрацював
apply(1, кадр1)  → bytes = нормальний кадр                     ← повтор після NAK: вже без збою
```

**Варіанти.**
- `CorruptChecksum` → закодувати, змінити один hex-символ суми → у connector `BadFrame(Checksum)` → NAK.
- `WrongFrameNumber` → закодувати з іншим FN, **сума перерахована** (інакше це перевірка суми, а не FN).
- `DropFrame` → `bytes = nullopt`: кадр не відправлено, connector мовчить → таймаут відправника.
- `Delay` → нормальні байти + `delay` (тест таймаутів).
- `Disconnect` → нормальні байти + `disconnect_after = true` (тест перепідключення).

**Правило.** `frame_index` — номер кадру в поточному повідомленні (з 0). Кожен сценарій спрацьовує
**один раз**, інакше `CorruptChecksum` провалив би всі 6 повторів, і ми тестували б лише «здатися».

##### `FaultInjector::should_ignore_ack(frame_index)`

**Що робить.** `true` один раз для кадру зі сценарієм `IgnoreAck`: емулятор вважає отриманий ACK
пошкодженим (= NAK) і повторює кадр. Connector бачить кадр з тим самим FN → тест «повтор без дубліката».

##### `FaultInjector::should_duplicate_message()`

**Що робить.** `true` один раз для `DuplicateMessage`: після успішної передачі сервіс надішле **те саме**
повідомлення ще раз, у новій сесії → у connector `Duplicate` → тест дедуплікації в БД.

##### `EmulatorService::run(count)`

**Що робить.** Надсилає `count` повідомлень одне за одним.

```
для i у 1..count:
    msg  = generator.next()
    text = serialize(msg)
    session.start(text) → обмін кадрами, доки не SessionFinished
    лог: "повідомлення i: OK" / "повідомлення i: FAILED (причина)"
    пауза з конфігу
→ підсумок: 9 OK, 1 FAILED
```

**Спрощення.** `run()` сам крутить `io_.run()` у потоці, що його викликав — окремий потік емулятору
не потрібен. Ctrl+C → `io_.stop()`.

Конструктори / деструктори:

- **`SampleGenerator`** — конструктор із `seed` і `AnalyteCatalog` (копія); `rng_` ініціалізується
  seed-ом у списку ініціалізації. Rule of zero (копія продовжить ту саму послідовність — май на увазі).
- **`FaultInjector`** — `explicit`, `std::vector<FaultScenario>` за значенням + move. Rule of zero.
- **`EmulatorService`** — як `ConnectorService`: конструктор лише зберігає конфіг і фабрику, без I/O;
  деструктор зупиняє й чекає; копіювання/переміщення `= delete`; потік (якщо є) — останнім полем.

### 7.3 Конфіг

`ConnectorConfig` / `EmulatorConfig` — агрегати (без конструкторів) + `from_json` (nlohmann) +
`load_config(path) -> tl::expected<Config, ConfigError>`.
Поля: порт, швидкість, таймаути, шлях до БД, seed, кількість повідомлень, `std::vector<FaultScenario>`.
Файли: `config/connector.json`, `config/emulator.json`.

##### `load_config(path)`

**Що робить.** Читає JSON-файл налаштувань і перетворює його на `ConnectorConfig` / `EmulatorConfig`.

```
config/connector.json:
{ "port": "COM11", "baud": 9600, "db_path": "results.db" }

load_config("config/connector.json") → ConnectorConfig{ port="COM11", baud=9600, db_path="results.db",
                                                        таймаути — за замовчуванням }
load_config("missing.json")          → ConfigError "file not found"
load_config(<"baud": 1234>)          → ConfigError "unsupported baud rate"
```

**Кроки.**
1. Прочитати файл; немає / не читається → `ConfigError`.
2. Розібрати JSON. nlohmann кидає винятки → **перехопити тут** і перетворити на `ConfigError`.
   Це межа: далі по коду помилки — лише значеннями.
3. Перевірити: порт не порожній, швидкість з дозволеного набору (9600, 19200, …), таймаути > 0.
4. Відсутні необовʼязкові поля → значення за замовчуванням; невідомі поля → ігнорувати.

**Хто викликає.** `connector/main.cpp`, `emulator/main.cpp` — першим ділом. Помилка → вивести причину
й завершитися з ненульовим кодом.

---

## 8. `ui` — Qt

Файли:

```
ui/
├─ CMakeLists.txt                     connector_gui.exe
├─ qt_connector_bridge.hpp / .cpp
├─ results_table_model.hpp / .cpp
├─ main_window.hpp / .cpp
└─ main.cpp
```

```cpp
class QtConnectorBridge : public QObject, public app::IConnectorObserver {
    Q_OBJECT
signals:                      // cross-thread → автоматично QueuedConnection
    void linkStateChanged(app::LinkState);
    void logLine(QString);
    void resultsArrived(QList<model::LabResult>);
public:                       // IConnectorObserver: просто emit (дані копіюються)
    void on_link_state(app::LinkState) override;
    // ...
};

class ResultsTableModel : public QAbstractTableModel { /* append, rowCount, data, headerData */ };

class MainWindow : public QMainWindow {
private:
    QtConnectorBridge bridge_;                         // ← ПЕРШИМ
    std::unique_ptr<app::ConnectorService> service_;   // ← ПІСЛЯ bridge_
    ResultsTableModel* model_;                         // володіє Qt-parent
};
```

- `ConnectorService` живе у своєму потоці; UI отримує тільки **копії** даних через сигнали.
- Початкове заповнення таблиці (`recent(100)`) — через сервіс, не прямим доступом до БД з UI-потоку.
- `LabResult` — `Q_DECLARE_METATYPE` + `qRegisterMetaType`.

### Що роблять функції

#### `QtConnectorBridge::on_link_state / on_log / on_results`

**Що роблять.** Лише `emit` відповідного сигналу з копією даних. Більше нічого.

```
IO-потік:  service → bridge.on_results(rows) → emit resultsArrived(rows)
                                                        │  (Qt сам ставить у чергу UI-потоку)
UI-потік:                                               └→ model_->append(rows)
```

**Навіщо.** Qt-віджети можна чіпати **лише з UI-потоку**, а observer викликається з IO-потоку.
Сигнал між обʼєктами різних потоків Qt доставляє через чергу подій — це і є «міст».

**Підводний камінь.** Будь-яке звернення до віджета прямо в `on_*` — гонка й падіння «іноді».

#### `ResultsTableModel`

**Що робить.** Тримає рядки для `QTableView` і відповідає таблиці на питання «скільки рядків?»,
«що в клітинці?».

- `append(rows)` — додати рядки (`beginInsertRows` / `endInsertRows`, щоб таблиця оновилася).
  Рядків більше за ліміт (напр. 10 000) → видалити найстаріші: памʼять обмежена.
- `rowCount` / `columnCount` / `headerData` — розміри й заголовки:
  зразок | пацієнт | аналіт | значення | одиниця | прапорці | час вимірювання | час прийому.
- `data(index, role)`:

  ```
  DisplayRole     → текст клітинки ("95", "mg/dL", ...)
  ForegroundRole  → сірий для невідомого аналіту (known_analyte == false)
  інші ролі       → порожньо
  ```

#### `MainWindow`

**Що робить.** Будує вікно й зʼєднує все разом.

- Віджети: статус зʼєднання (текст + колір), журнал (`QPlainTextEdit` з `setMaximumBlockCount` —
  обмежена кількість рядків), таблиця результатів, кнопки Start / Stop.
- Сигнали bridge → слоти: `linkStateChanged` → статус; `logLine` → журнал; `resultsArrived` → `model_->append`.
- Кнопки → `service_->start()` / `service_->stop()`.

---

Конструктори / деструктори:

- Конвенція Qt: `explicit Class(QObject* parent = nullptr)` (для віджетів — `QWidget*`).
- **`QtConnectorBridge` / `ResultsTableModel`** — за конвенцією; деструктор `= default`;
  копіювання вже заборонене в `QObject`.
- **`MainWindow`** — `explicit MainWindow(QWidget* parent = nullptr)`, у ньому створюється й
  стартує сервіс. Деструктор `= default`, якщо `bridge_` оголошений перед `service_` (сервіс
  зупиняється, поки observer живий; дочірні віджети Qt знищує пізніше — у деструкторі `QObject`).
  Надійніше — явно `service_->stop()` у деструкторі.

---

## 9. Шлях одного повідомлення

```
Emulator                                   Connector
SampleGenerator.next()
AstmSerializer.serialize()
FrameEncoder.split() → кадри
SenderSession.start() ── ENQ ────────────► LinkTokenizer → ReceiverSession: ACK
            ◄──────────────────────── ACK ─┘
кадр 1 (ETB) ─────────────────────────────► ✓ сума, ✓ FN → дописати, ACK
            ◄──────────────────────── ACK ─┘
кадр 2 (ETX) ─────────────────────────────► DeliverMessage(text)
                                            ConnectorService:
                                              hash = message_hash(text)
                                              msg  = AstmParser.parse(text)
                                              rows = Normalizer.normalize(msg)
                                              out  = repo.store(...)   ← транзакція
                                              session.on_store_result(to_outcome(out))
            ◄──────────────────────── ACK ─┘  (тільки після commit!)
                                              observer.on_results(rows) → UI
EOT ──────────────────────────────────────► → Idle
```

---

## 10. CMake-таргети

| Таргет | Тип | Залежить від |
|---|---|---|
| `piccolo_warnings` | INTERFACE | — |
| `piccolo_core` | STATIC | tl-expected, Boost::asio, sqlite3 |
| `connector_lib` | STATIC | piccolo_core, nlohmann_json, spdlog |
| `emulator_lib` | STATIC | piccolo_core, nlohmann_json, spdlog |
| `connector` | exe (CLI) | connector_lib |
| `emulator` | exe (CLI) | emulator_lib |
| `connector_gui` | exe | connector_lib, Qt6::Widgets |
| `unit_tests` | exe | piccolo_core, GTest |
| `integration_tests` | exe | connector_lib, emulator_lib, GTest |

- Порт `tl-expected` потрібно додати у `vcpkg.json`.
- Опційно після етапу 6: розбити `piccolo_core` на `piccolo_model`, `piccolo_protocol`… з явними
  залежностями — тоді CMake сам ловитиме порушення шарів.

---

## 11. Порядок реалізації і тести

| Етап | Класи | Ключові тести |
|---|---|---|
| 0 | `version()`, CMake, CI | stub-тест |
| 1 | `docs/astm-notes.md` | — (перевірка нотаток) |
| 2 | model, `split`/`unescape`, `AstmParser`, `AstmSerializer`, `Normalizer` | порожнє, завеликий розмір, невідомий тип, неправильний порядок, невідомий аналіт, round-trip |
| 3 | `checksum`, `FrameEncoder`, `LinkTokenizer` | по 1 байту, 3 кадри за раз, зіпсована сума, сміття, задовгий кадр |
| 4 | `ReceiverSession`, `SenderSession` | NAK→повтор, 6 повторів→EOT, timeout, повторний FN, Failed→NAK |
| 5 | `ITransport`, `InMemoryTransport` | sender↔receiver через пару, `max_chunk=1` |
| 6 | RAII-обгортки, `SqliteResultRepository`, `message_hash` | `:memory:`, Duplicate, rollback, FailingRepository → без ACK |
| 7 | `SerialTransport` | ручна перевірка через com0com |
| 8 | `SampleGenerator`, `FaultInjector`, `EmulatorService`, конфіг | однаковий seed → однакові дані |
| 9 | `ConnectorService`, CLI | розрив → reconnect, `stop()` без зависання |
| 10 | Qt-класи | ручна перевірка + тест `ResultsTableModel` |
| 11 | E2E | емулятор ↔ connector in-memory → рядки в БД, усі сценарії помилок |

---

## 12. Шпаргалка: спеціальні функції

| Клас | Конструктор | Деструктор | Копія / переміщення |
|---|---|---|---|
| структури model, Config | немає (агрегат) | — | авто |
| `AnalyteCatalog`, `AstmParser`, `Normalizer`, `LinkTokenizer`, сесії, `SampleGenerator`, `FaultInjector` | `explicit`, параметри за значенням + move | rule of zero | авто |
| `AstmSerializer`, `FrameEncoder` | немає (без стану) | — | — |
| інтерфейси (`ITransport`, `IResultRepository`, `IConnectorObserver`) | — | `virtual = default` | `delete` |
| `InMemoryTransport`, `SerialTransport` | приватний + статична фабрика → `shared_ptr` | `default` | `delete` |
| `Statement` | приватний + `prepare()` | rule of zero (`unique_ptr`) | тільки move (авто) |
| `Transaction` | приватний + `begin()` | **свій: ROLLBACK, якщо не commit** | copy `delete`, move — на вибір |
| `SqliteResultRepository` | приватний + `open()` | `default`, **`db_` першим полем** | `delete` |
| `ConnectorService`, `EmulatorService` | зберігає залежності, без I/O | **свій: `stop()`**, потік останнім полем | `delete` |
| Qt-класи | `(QObject*/QWidget* parent = nullptr)` | `default` + порядок полів | заборонено Qt |

---

## 13. Рішення, які треба прийняти до відповідного етапу

1. **Етап 1** — точні індекси полів H/P/O/R/L у навчальному профілі (напр. у якому полі R код
   аналіту — `^^^GLU`, 4-й компонент).
2. **Етап 2** — `tl::expected` чи власний `Result<T,E>`.
3. **Етап 5** — passkey чи `shared_ptr<T>(new T)` для приватних конструкторів транспортів.
4. **Етап 6** — move для `Transaction` чи `optional<Transaction>`; ACK на нерозпарсене повідомлення
   (рекомендовано — так, з `parsed_ok=0`).
5. **Етап 9** — SQLite синхронно в IO-потоці (просто, для 9600 бод достатньо) чи окремий потік.
