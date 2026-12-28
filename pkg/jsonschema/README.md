# jsonschema

Generate typed Blood records, fluent builders, untagged unions and JSON value encoders from a JSON Schema document. This is the inverse direction to `@derive(std.JsonSchema)`. The library is pure Blood and uses no host capabilities. The small `apps/bjsonschema` frontend reads a file and writes source to stdout.

From the Blood checkout:

```sh
blood test pkg/jsonschema/
blood build --dev bjsonschema.main -o /tmp/bjsonschema
```

Given `item.json`:

```json
{
  "type": "object",
  "properties": {
    "name": {"type": "string"},
    "limit": {"type": "integer", "minimum": 0},
    "enabled": {"enum": [true, false, "true", "false"]}
  },
  "required": ["name"]
}
```

Run `/tmp/bjsonschema item.json sample.model Item > item.blood`. Equivalently, call `jsonschema.generate(std.json.Value.parse(text)?, "sample.model", "Item")?`. In the consuming program:

```blood
let item = sample.model.Item.builder("debug").with_limit(2).with_enabled(.Bool(false))
let json = item.to_value()?.encode()
```

`builder` takes required properties in **properties declaration order**. Optional fields default to `.None` and are omitted. `.with_*` consumes the builder and returns the same record. `to_value` returns `std.json.Value`, and declares `fails { Invalid }` only when a check can fail. Use `blood map --sig` on the resulting module. The generated file needs only `std` unless the schema uses patterns, in which case add `regex` to the consumer.

## Scope

- Generation follows reachable local `#/...` JSON Pointers, including `$defs`, `definitions`, properties and array indexes, with `~0` and `~1` escapes. Inline targets and references to them share types. Cycles, missing targets, external URLs and excessive nesting fail generation.
- Objects with `properties` produce closed records. Other objects are `Map<str, T>` using `additionalProperties` for the value type, or `std.json.Value` for arbitrary values. Homogeneous arrays use `Vec<T>`. Integers use `i64`; numbers use finite `f64`.
- `anyOf`, `oneOf` and type arrays generate sum types. The selected payload is encoded without a tag; `oneOf` exclusivity is not revalidated. String/integer/boolean/null literal enums have named variants. The four-value string/boolean combination shares `StringBool` so `.Bool(true)` and `.True` keep distinct wire representations.
- Supported assertions include integer `minimum`/`maximum`, string `maxLength`, `pattern`, `not.pattern`, `minItems` for arrays, and `maxProperties` and `propertyNames.pattern` for maps. Patterns use Blood's regex dialect. Unsupported assertion keywords are not enforced. This is a code generator for reviewed schema inputs, not a general validator, decoder, reference fetcher or implementation of all schema drafts. Defaults and formats are annotations.
