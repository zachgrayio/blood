# rkyv

Pure Blood interoperability with a **subset** of Rust rkyv 0.8: little-endian,
32-bit signed offsets, aligned roots, `String`, `Option<String>` and
`Vec<String>`. No Rust dependency. The caller supplies a known schema and
writes its fixed-width scalar fields directly in `body` before `finish`.
This is not derive support, arbitrary archive validation or a zero-copy reader.

```blood
let w = rkyv.writer(8, 4, 4096)? // root size, alignment, hard byte limit
rkyv.list_field(mut w, 0, ["short", "longer than eight bytes"])?
let bytes = rkyv.finish(move w)?
let root = bytes.len() - 8
let cursor = 0u64
let names = rkyv.read_list(bytes.view_of(), root, mut cursor, root)?
assert rkyv.complete(cursor, root, 4)
```

Write and read fields once in Rust serialization order. Writer offsets are
root-relative. Reader offsets are absolute; validate the total frame size
and root alignment first. Start the cursor at the optional reserved prefix
length. Pass the root offset as the limit for out-of-line data and require
`complete` after the last field. Discard state on error. Readers copy UTF-8
into owned strings and reject overlapping, shared and forward allocations.
Use application-specific limits on the input size and decoded collections.

`blood test pkg/rkyv/` includes Rust 0.8.18 golden bytes, produced using
`rkyv::to_bytes::<rkyv::rancor::Error>(&vec![String::from("a"), String::from("abcdefgh"), String::from("éabcdefgh")])`
and `Vec::<String>::new()` with default features.
