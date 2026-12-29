# iceoryx2

Optional Blood bindings for 64-bit desktop IPC using the iceoryx2 C ABI.
Uses a native **Rust** library; not a rewrite of the middleware. There is no
runtime dependency on Cargo or on an application-specific IPC schema.

## Native dependency

Build the exact [source revision](https://github.com/zachgrayio/iceoryx2/tree/0db91497576c27c48a27bf29db31e1eb4d695762)
(`0db91497576c27c48a27bf29db31e1eb4d695762`) for the host target. It includes the
[service availability extension](https://github.com/zachgrayio/iceoryx2/pull/2).
The C ABI and static configuration layout are revision-specific; a system
installation with a similar version number is not a substitute.

```sh
# In the iceoryx2 checkout at the revision above:
cargo build --release --locked -p iceoryx2-ffi-c --no-default-features --features std
# Copy target/release/libiceoryx2_ffi_c.a (MSVC: iceoryx2_ffi_c.lib) to
# pkg/iceoryx2/lib/ in the Blood checkout. Then, from the Blood checkout:
blood test pkg/iceoryx2/
```

Declare `Dep { name: "iceoryx2", caps: [.Fs], allow_ffi: true }` and wire
`iceoryx2.Native` at the entry point. Use an existing short, private directory
and a short, unique prefix shared by all participants. For example:

```blood
provide { iceoryx2.Native } {
    let cfg = iceoryx2.Config { root: "/tmp/my-private-dir", prefix: "demo_" }
    let node = iceoryx2.open_node(cfg, "producer")?
    defer iceoryx2.close_node(move node)
    let bus = iceoryx2.open_bus(node, "updates", iceoryx2.BusConfig { max_bytes: 4096 })?
    defer iceoryx2.close_bus(move bus)
    let data = std.bytes.Bytes.zeroed(8)
    data.put_u64_le(0, 42)
    iceoryx2.publish(bus, data)?
}
```

* Linear owners are explicitly closed, including active requests and pending
  replies. The binding keeps raw pointers and callbacks private. Byte messages
  use aligned dynamic slices, not application structs; received data is copied
  before releasing the middleware loan. `receive`, `accept` and `response` are
  nonblocking. Configure the same payload bounds on both ends.
* A blackboard holds one fixed-size value (u8 key zero, alignment eight).
  Participants must agree on its type name, byte size and encoding. Writer
  acquisition is exclusive. Keep capacities and segment sizes reasonable;
  these are trusted local configuration, not network-controlled inputs.
* Event IDs are bytes. `wait` coalesces duplicates and takes nanoseconds, zero
  for polling. `descriptor` borrows a descriptor on Unix only. Event paths
  have a shorter limit than service storage. Darwin notification behavior
  is not covered by the native event test; use a separate wake channel there.
* `nodes` snapshots names and IDs. `confirm_dead` rechecks the exact pair
  and defaults to **no cleanup**. `backing` distinguishes absent, static-only
  and live services, but is not a lease. A caller of `force_remove` must exclude
  concurrent openers and prove abandonment itself. Neither a dead parent nor
  a missing dynamic segment proves the absence of surviving writers.
