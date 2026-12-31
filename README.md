# ProtoSPID

A library for reading Skyrim mod config files: you declare what a config looks like and ProtoSPID fills your structs
from it.

## Declaring a syntax

A config is made of declarations (`header = body`) and annotations (`[content]`). A **record** says which of them
fill one struct.

```ini
[Riverside]
Open(8, 20) = Monday, Friday
Sells       = Bread, Ale
Sells       = Cheese
When        = Level() > 10
```

```cpp
struct shop
{
    std::string                      name;
    std::uint32_t                    from, to;
    std::vector<std::string>         days;
    std::vector<RE::TESBoundObject*> sells;
    std::optional<proto::condition>  when;
};

using shop_record = proto::record<shop,
    proto::annotation<&shop::name>::primary,
    proto::declaration<proto::call("Open", &shop::from, proto::field<&shop::to>.otherwise<20>), &shop::days>,
    proto::declaration<"Sells", proto::field<&shop::sells>.otherwise<>>::repeatable,
    proto::declaration<"When", proto::field<&shop::when, proto::expression<functions>>>::repeatable>;
```

A syntax with several kinds of record is `proto::syntax<first_record, second_record>`.

### Records

- A `::primary` line starts a new record when the current one can't take it: it already has that line, or doesn't
  declare it. Every record has at least one.
- Annotations directly above a primary declaration belong to its record. Annotations with no declaration under them
  belong to the record above.
- A line appears once per record, unless it is `::repeatable`. A repeatable line needs a vector, which collects the
  values, or a condition, which joins them with "and".
- An error in any line skips the whole record.

### Required and optional values

Nothing is optional unless you say so.

| Member | When it's not in the config |
|---|---|
| `std::optional<T>` | stays empty |
| with `.otherwise<value>` | gets the value |
| anything else | error |

`.otherwise<>` leaves a vector or a string empty. Strings and vectors of strings or numbers also take values:
`.otherwise<"Bread", "Ale">`.

### Lines

| Form | Reads |
|---|---|
| `declaration<"Sells", &T::m>` | `Sells = A, B` |
| `declaration<proto::call("Price", &T::item), &T::gold>` | `Price(Ale) = 5` |
| `declaration<&T::items, &T::count>` | `Ale, Bread = 5` |
| `annotation<&T::name>` | `[Riverside]` |
| `annotation<"Rare", proto::field<&T::rare>.otherwise<false>>` | `[Rare]`, sets `rare` to `true` |
| `annotation<proto::call("Owner", &T::name)>` | `[Owner(Lucan)]` |
| `annotation<"Start">` | `[Start]`, fills nothing |

### Patterns

A pattern describes a header, a body or the content of an annotation.

| Pattern | Matches |
|---|---|
| `"Word"` | that word, ignoring case |
| `&T::m` | what the member's type reads; a vector reads `a, b` |
| `proto::field<&T::m>` | the same, written out |
| `proto::field<&T::m, reader>` | what the reader accepts |
| `proto::field<&T::m>.into<&A::value>` | fills the `A` alternative of a `std::variant` member |
| `proto::call("Name", patterns...)` | `Name(...)` |
| `proto::fields<proto::lexer::token::pipe>(patterns...)` | parts split by `\|` |
| `proto::variadic(pattern)` | as the last of `fields`: all the parts left |
| `proto::one_of(patterns...)` | any one of them |

A member pattern takes any text, so words and calls are tried first: it catches what none of them did. Among equals the
order of declaration decides.

The arguments of a call are words, members and fields, read by the member's type, `one_of` words or a function taking a
value. Calls don't nest.

### Readers

| Reader | Does |
|---|---|
| a function taking a value | converts what ProtoSPID read as its parameter type; return `std::expected` to reject it |
| a function taking tokens, and optionally where they end | reads the text itself; in a header it returns an empty `std::optional` for text that isn't its own |
| `proto::one_of<function>("A", "B")` | accepts those words and converts the one written |
| `proto::expression<functions>` | reads a condition made of your functions and numbers |
| `proto::expression<functions, proto::terms::allowed>` | the same, where a name on its own is allowed too |

### Fields

```ini
[Rare]
Loot = Bread, Ale | 3 | Level() > 10
Loot = Cheese
```

```cpp
struct drop
{
    bool                             rare;
    std::vector<RE::TESBoundObject*> items;
    std::uint32_t                    count;
    std::optional<proto::condition>  filter;
};

using drop_record = proto::record<drop,
    proto::annotation<"Rare", proto::field<&drop::rare>.otherwise<false>>,
    proto::declaration<"Loot", proto::fields<proto::lexer::token::pipe>(
        &drop::items,
        proto::field<&drop::count>.otherwise<1>,
        proto::variadic(proto::field<&drop::filter, proto::expression<functions>>))>::primary>;
```

A field that may be absent can be left empty (`a || c`) or dropped from the end.

### Variants

Lines that fill different alternatives of one `std::variant` exclude each other.

```cpp
struct gold_cost   { std::uint32_t amount; };
struct barter_cost { std::vector<RE::TESBoundObject*> items; };

// std::variant<gold_cost, barter_cost> cost;
proto::declaration<"Gold",   proto::field<&shop::cost>.into<&gold_cost::amount>>,
proto::declaration<"Barter", proto::field<&shop::cost>.into<&barter_cost::items>>
```

### Expansions

`{}` writes several at once. In a condition and in a list it works everywhere; in a header only the lines that are
`::repeatable` can be written this way:

```ini
Sells            = {Ale, Bread}
Price({Ale, Bread}) = 5
```

### Modifiers

Characters put on terms and calls, with a meaning only your mod gives them, are declared on the syntax:
`shop_record::with<proto::modifiers<...>>`.

### Your own types

Numbers, `bool`, strings and variants of these are read out of the box. For another type, forms included, specialize
`protospid::parameter<T>`:

```cpp
static std::expected<T, std::string> resolve(const protospid::argument& value);  // the error says what is wrong
```

Conditions do math with `+`, `-`, `*` and `/`, the last two first. A `*` with a value after it multiplies; otherwise it
is a modifier, if your mod declares one.

An `argument` is one term, or two for `a:b`. A `-` touching a number makes it negative. In a condition it also negates
what else is a number: a function that gives one, `-Level()`, and arithmetic in brackets, `-(5 + 3)`. In front of anything
else it means "not". Modifiers don't change that: `-23%` and `-Charge()!` are negative numbers. Brackets make something
with a modifier "not": `-(23%)`. Otherwise brackets around one thing change nothing. A "not" takes the whole comparison after it, so write one as
`-(Level() > 5)`: without the brackets it is read the same, with a warning. Outside conditions `-` can only go on a number.

Wrap a member in `proto::located<T>` to keep where its value was written, for your own diagnostics.

### Checked at compile time

- A record without a `::primary` line.
- Two lines bound to one member, unless they fill different alternatives of a variant.
- A `::repeatable` line whose member can't hold several values.
- `.otherwise<>` on a number, `bool`, enum or pointer.
- An argument of a call read by `expression` or by a function taking tokens.

## Reading

`proto::resolver` goes after the parser. It groups the lines by your syntax, looks the names up and fills the structs:

```cpp
auto shops = proto::pipeline()
    .then(proto::loader{ files })
    .then(proto::read_file{})
    .then(proto::lexer{})
    .then(proto::preprocessor{})
    .then(proto::parser{})
    .then(proto::resolver{ shop_record{} })
    .then(proto::collect{ &proto::resolved<shop>::records })
    .run();
```

A syntax with several kinds of record gives `std::variant<first, second>` items.
