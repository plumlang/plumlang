# crypto

The cryptographic building blocks a service needs: hashes, HMAC,
constant-time comparison, keys from passwords, secure random bytes and
tokens, and authenticated encryption. Everything comes from the vendored
Mbed TLS, the library behind `hash`, `uuid` and TLS; nothing is written
here from scratch.

```plum
seed crypto

drop(crypto.digest("abc"))
# ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
drop(crypto.digest("abc", "sha3-256"))
# 3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532
drop(crypto.hmac("key", "message"))
# 6e9ef29b75fffc5b7abae527d58fdadb2fe42e7219011976917343065f58ed4a
drop(crypto.token())
# m3hy6bEI0MlbklD9Um7Qq3dEkJENjUdkrKDl_buqJ4U (different every time)
```

Bytes are a `str` here, as everywhere in Plumlang: a key or a sealed
message is a `str` of raw bytes, which needn't be UTF-8. Digests and MACs
come back as lowercase hex, like `hash.sha256`, so they print and compare
as text; keys, random bytes and sealed messages come back raw. Use
[`hex`](hex.md) or [`base64`](base64.md) to store or send raw bytes as
text.

## Hashes and HMAC

`digest(data, algorithm)` hashes the bytes; `hmac(key, data, algorithm)`
computes an HMAC (RFC 2104), which proves that whoever made it knew the
key. The algorithm is `"sha256"` unless you name another:

| Name | Digest | |
|---|---|---|
| `sha256`, `sha384`, `sha512`, `sha224` | 32, 48, 64, 28 bytes | SHA-2 (FIPS 180-4) |
| `sha3-256`, `sha3-384`, `sha3-512`, `sha3-224` | 32, 48, 64, 28 bytes | SHA-3 (FIPS 202) |
| `sha1` | 20 bytes | **legacy**: broken for collisions; only for old protocols that need it |

`crypto.digest(text)` is the same as `hash.sha256(text)`. BLAKE2 is not
here: Mbed TLS doesn't have it.

## Comparing secrets

`equal(a, b)` compares two strings in a time that doesn't depend on where
they first differ, so an attacker timing your server can't learn a valid
MAC or token byte by byte, as they could with `==`. It does take longer
for longer strings, so the length isn't secret. Compare every MAC, token
and password hash with it:

```plum
if not crypto.equal(crypto.hmac(secret, body), signature) {
    throw ValueError("bad signature")
}
```

## Keys from passwords and secrets

`pbkdf2(password, salt, iterations)` turns a password into a key, or into
a hash to store (PBKDF2 with HMAC, RFC 8018). Give each password its own
random salt and store the salt beside the result. The work grows with
`iterations`: OWASP suggests 600000 with SHA-256 (2023). Argon2 and scrypt
resist guessing on graphics cards better, but Mbed TLS has neither, so
they aren't here.

```plum
plant salt = crypto.random_bytes(16)
plant stored = crypto.pbkdf2("correct horse", salt, 600000)    # 32 bytes
# later, to check a login:
drop(crypto.equal(crypto.pbkdf2("correct horse", salt, 600000), stored))   # good
```

`hkdf(secret, salt, info, length)` (RFC 5869) derives keys from a secret
that is already random, such as one from `new_key`: a different `info`
gives an unrelated key, so one master key can make a key for each purpose.
It is not for passwords. Both give `length` bytes (32 unless you ask, at
most 1024).

## Random bytes and tokens

`random_bytes(count)` gives `count` bytes (at most 1 MiB a call) from the
system's secure random source, the same one `uuid` uses. `token(size)`
gives `size` random bytes (32 unless you ask) as URL-safe Base64 without
padding, ready for session ids, API keys and password-reset links. Never
use `math.random` for secrets: a program can seed it, and its numbers can
be predicted.

## Encrypting

`seal(key, message)` encrypts and authenticates a message; `open(key,
sealed)` gives it back, or throws if anything about it changed. Make a
key with `new_key()` (32 random bytes) and keep it secret.

```plum
plant key = crypto.new_key()
plant sealed = crypto.seal(key, "meet at noon", associated: "user 42")
drop(sealed.byte_len())                                  # 40: 12 + 12 + 16
drop(crypto.open(key, sealed, associated: "user 42"))    # meet at noon
crypto.open(key, sealed, associated: "user 43")
# ValueError: crypto.open: the message doesn't authenticate: it was changed,
# or the key, the associated data or the cipher is wrong
```

- **The nonce is handled for you.** Each `seal` makes a fresh random
  12-byte nonce, so the same message sealed twice looks different, and you
  can't reuse a nonce by mistake. A sealed message is the nonce, then the
  ciphertext (as long as the message), then a 16-byte tag:
  `nonce || ciphertext || tag`, the layout other libraries can read.
- **`associated`** is data that isn't secret but must go with the message,
  such as a user id or a header: `open` fails unless it is given the same.
  It isn't stored in the sealed message.
- **`cipher`** is `"aes-gcm"` (AES in Galois/Counter Mode, NIST SP 800-38D;
  a 16, 24 or 32-byte key) or `"chacha20-poly1305"` (RFC 8439; a 32-byte
  key). Both are safe; ChaCha20-Poly1305 is faster on machines without AES
  instructions. `open` must be told the cipher `seal` used.
- With random nonces, seal at most about four billion (2^32) messages with
  one key (NIST SP 800-38D 8.3), then make a new key.

## In the browser and other builds

Everything here works in every build, the WebAssembly one included: the
build without TLS (`make wasm`) leaves out only Mbed TLS's TLS layer, not
its crypto. In the browser the random bytes come from
`crypto.getRandomValues`.

## Errors

- `ValueError` from `digest`, `hmac`, `pbkdf2` and `hkdf` for a hash it
  doesn't have, like `crypto.digest: "md5" isn't a hash this module has;
  use sha256, sha384, ...`. Names are small letters.
- `ValueError` from `pbkdf2` for `iterations` outside 1 to 4294967295,
  and from `pbkdf2` and `hkdf` for a `length` outside 1 to 1024.
- `ValueError` from `random_bytes` for a `count` outside 0 to 1048576,
  and from `token` for a `size` outside 1 to 1024.
- `ValueError` from `seal` and `open` for a cipher they don't have, or a
  key of the wrong length (`crypto.seal: the key is 5 bytes; aes-gcm takes
  16, 24 or 32 (make one with crypto.new_key())`).
- `ValueError` from `open` when the sealed message is shorter than 28
  bytes, or doesn't authenticate: it was changed, or the key, the
  associated data or the cipher is not the one `seal` used. `open` never
  gives back a message that doesn't authenticate.
- `ValueError` from any of them if the crypto library or the system's
  random source fails, which shouldn't happen.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `digest` | `digest(data: str, algorithm: str = "sha256") -> str` | the hash of the bytes as lowercase hex: sha256, sha384, sha512, sha224, sha3-256, sha3-384, sha3-512, sha3-224, or sha1 (legacy) |
| `hmac` | `hmac(key: str, data: str, algorithm: str = "sha256") -> str` | the HMAC of the bytes under the key (RFC 2104), as lowercase hex |
| `equal` | `equal(a: str, b: str) -> bool` | are the two the same bytes? in constant time, for comparing MACs and tokens |
| `pbkdf2` | `pbkdf2(password: str, salt: str, iterations: int, length: int = 32, algorithm: str = "sha256") -> str` | a key of length bytes from a password, by PBKDF2 with HMAC (RFC 8018) |
| `hkdf` | `hkdf(secret: str, salt: str = "", info: str = "", length: int = 32, algorithm: str = "sha256") -> str` | a key of length bytes from a secret that is already random, by HKDF (RFC 5869) |
| `random_bytes` | `random_bytes(count: int) -> str` | count bytes (up to 1 MiB) from the system's secure random source |
| `token` | `token(size: int = 32) -> str` | size secure random bytes as URL-safe Base64 text without padding, for session ids and reset links |
| `new_key` | `new_key() -> str` | a new random 32-byte key for seal and open |
| `seal` | `seal(key: str, message: str, associated: str = "", cipher: str = "aes-gcm") -> str` | encrypt and authenticate the message with a fresh random nonce: aes-gcm or chacha20-poly1305 |
| `open` | `open(key: str, sealed: str, associated: str = "", cipher: str = "aes-gcm") -> str` | the message seal made, after checking nothing about it changed |
<!-- reference:end -->
