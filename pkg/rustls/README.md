# rustls

A transport-independent TLS client over [rustls-ffi 0.15.8](https://github.com/rustls/rustls-ffi/releases/tag/v0.15.8).
Optional; neither `tls` nor `http` needs this package. The binding itself is
new and has not been independently audited. It links trusted native code.

Use the upstream **aws-lc-rs** build with platform verification. Put the
static `librustls.a` (Linux/macOS) or `rustls.lib` (Windows MSVC) in the
package's `lib/` directory in your build workspace, or supply a library
search path. No Rust toolchain or C headers are required by this package.
Use a direct `Dep { name: "rustls", caps: [.Net], allow_ffi: true }`, and
provide `rustls.Native` at the application root. Fetching it as an external
dependency also requires `allow_callbacks: ["blood_rustls_read", "blood_rustls_write"]`.

```blood
let config = rustls.Config.open(["http/1.1"])?
defer config.close()
let client = rustls.Client.open(config, "example.com")?
defer client.close()
```

- Use the **original host name**, not an address obtained by resolving it.
  Default verification uses the OS trust policy. An optional second argument
  to `Config.open` supplies **replacement** PEM roots, not a way to disable
  verification. The config can be reused. The client retains its own reference.
- While `wants_write()`, `drain(mut bytes)` appends ciphertext. Send all of
  it, preserving partial writes. Start by sending the ClientHello.
- Feed incoming ciphertext with `receive(bytes)`, consuming only the returned
  count. A zero count requires draining pending plaintext or TLS output,
  not discarding the ciphertext. Check for queued output after every step. Only send application data
  after `handshaking()` becomes false and checking `alpn()` as appropriate.
- `write(bytes)` accepts a plaintext prefix. `read(mut buffer)` returns a byte
  count, `None` for more input, or `Some(0)` on authenticated end of stream.
  Drain available plaintext before supplying more records. A transport EOF
  without close_notify is not a clean TLS EOF.
- `shutdown()` queues close_notify; `close()` releases resources without I/O.
  Abort on errors; never retry by disabling verification or downgrading.

`blood test pkg/rustls/` includes an in-memory, independent `tls` test peer.
It does not connect to external sites. The test CA and keys are not trusted
by any application path.
