# RCLVA test vectors: `vectors.json`, layout 4

Made by `node ref/gen_vectors.mjs` (Node, OpenSSL through `node:crypto`) and checked byte for byte by `python ref/check_vectors.py` (PyNaCl / libsodium, `hashlib`, `hmac`; plus the `cryptography` package for the raw primitives). `node ref/gen_vectors.mjs --check` says whether the file is current.

**Every key in the file is a published test key.** Each seed or private key is `SHA-256("RCLVA test vectors v1 / " + label)`. Never trust or reuse them.

## Conventions

- Bytes are lowercase hex strings. Text that is not hex says so below.
- Unix times, `seq`, `status`, `type` and lengths are JSON numbers (all below 2^53). **64-bit counters are decimal strings** (`"81985529216486895"`), because they do not fit a double.
- Settings that are 0/1 in the game config are JSON numbers 0 or 1. There are no JSON booleans, floats or nulls in the file. An absent head is the empty string `""`.
- The only JSON string escapes used are `\"` (in `name`, `note`, `line_text`) and `\r` (in the `body_lines` of the one CR LF case). One non-ASCII character (U+2014) appears raw in a few `reason` and `line_text` strings. Everything a test needs is also there as hex.
- `name` describes a case. `rule` says where its expectation comes from: a spec section, or an entry of `SPEC_CHANGES.md` (`A1`..`A23` by the authority agent, `E2`..`E13` by the engine agent, `C2` by the coordinator, as ruled).
- `expect` for a document is `"valid"` or one of the reason strings:

| reason | meaning |
|---|---|
| `malformed` | framing or grammar wrong, a required key missing, a value malformed, no `authority` second line |
| `untrusted-authority` | the document names an authority that is not in the trust list |
| `bad-signature` | the signature does not verify under the named authority's key |
| `wrong-kind` | `kind` is not what the verifier expects |
| `not-yet-valid` | `now < not-before - 300` (certificate) or `now < issued - 300` (policy) |
| `expired` | `now > not-after` (certificate) or `now > expires` (policy) |
| `revoked` | serial is in the revoked list of the certificate's own authority |
| `key-mismatch` | certificate `key` is not the peer's static key from the handshake |
| `lower-seq` | policy seq is lower than the highest already accepted from that authority |
| `broken-chain` | log lines do not chain, or do not lead to the head |
| `protocol` | datagram type, size or padding, handshake framing, version, flags, message too short, zero DH result |
| `decrypt` | an AEAD tag did not verify |

The reasons follow the fixed order of checks (A15, 4.1): authority line readable → authority trusted → signature → parse → kind → validity window → revoked → key. Each invalid case has exactly one fault unless its name says otherwise, so an implementation that checks in another order still gets the same accept/reject; if your reasons are coarser, compare accept/reject only.

## Top level

| key | content |
|---|---|
| `format`, `layout`, `spec`, `warning`, `key_derivation` | text; `layout` is 4 |
| `keys` | the test keys |
| `trust_lists`, `trust_lists_invalid` | `RCLVA_AUTHORITIES` text and what it parses to |
| `encodings`, `fingerprints`, `build_fingerprints`, `enrol_codes`, `enrol_code_input` | small examples |
| `certificates`, `policies` | signed documents: `valid` and `invalid` lists |
| `group_rules` | `RCLVA_ALLOW_GROUPS` matching |
| `handshakes` | three complete handshakes with fixed ephemerals |
| `handshakes_invalid` | datagrams on which one side must stop or stay silent |
| `handshakes_recover` | damaged copies are ignored and the real datagram still works |
| `admission` | the server's verdict (status 0..7) for a certificate and settings |
| `transport` | protected datagrams in both directions, ones that must be dropped, plain refusals |
| `replay` | replay-window sequences |
| `log` | the public log, its signed heads, and broken chains |

## `keys`

`authority` (name `rcl`), `authority_two` (name `rcl-two`), `authority_untrusted` (name `rogue`, never in a trust list): `{type: "ed25519", name, label, seed, public, public_base64}`.

`client_static`, `client_ephemeral`, `server_static`, `server_ephemeral`, `other_static` (a third device): `{type: "x25519", label, private, public, public_base64}`.

## `trust_lists`

`one`, `two`, `with_spaces`, `empty`: `{text, authorities: [{name, key}]}`. `text` is what `RCLVA_AUTHORITIES` holds; `key` is hex. `trust_lists_invalid`: `[{name, text, rule, expect: "malformed"}]`: the whole list must be refused.

## Small examples

- `encodings`: `[{data, base64, base64url, base32}]`. `data` is hex; the others are text. base64 is standard with padding, base64url has no padding, base32 is RFC 4648 uppercase without padding.
- `fingerprints`: `[{public_key, sha256, fingerprint}]`. `fingerprint` is the device fingerprint text `ABCDE-FGHIJ-KLMNO-PQRST`.
- `build_fingerprints`: `[{data, fingerprint}]`: SHA-256 of the bytes `data`, as hex.
- `enrol_codes`: `[{random, code}]`: four random bytes to the shown code (the first 30 bits as six base32 characters, 3-3). The authority picks codes at random; a client only displays the code it is given.
- `enrol_code_input`: `[{typed, code}]`: what a person types to the shown form; `code` is `""` when it is not a code.

## Signed documents: `certificates` and `policies`

Each has `valid` and `invalid`. Every case is self-contained:

| key | content |
|---|---|
| `name`, `rule` | text |
| `body` | the exact body bytes, hex |
| `body_lines` | the body split at `\n`, for reading only (the last element is empty when the body ends with a newline) |
| `signature` | 64 bytes, hex |
| `signed_by` | present when `signature` is a true signature of `body`: the id in `keys` that made it. Absent when the signature was damaged on purpose |
| `text_form` | `base64(body) + "." + base64(signature)` |
| `handshake_form` | certificates only: `u16 big-endian length | body | signature`, hex |
| `check` | the verifier's inputs, below |
| `expect` | `"valid"` or a reason |
| `fields` | valid cases only: what the body parses to |

Certificate `check`: `{trust, now, expect_kind, peer_key, revoked}`. `trust` is `RCLVA_AUTHORITIES` text. `peer_key` is the static key the handshake authenticated (hex). `revoked` is an object: authority name → list of revoked serials (that authority's policy); an authority with no entry has none.
Certificate `fields`: `{authority, serial, kind, subject, key (hex), groups: [..], not_before, not_after}`.

Policy `check`: `{trust, now, min_seq}`. `min_seq` is an object: authority name → highest seq already accepted from it; no entry means 0. A policy is accepted when its seq is **not lower**.
Policy `fields`: `{authority, seq, issued, expires, builds: [{hash, label}], revoked: [..]}`.

Invalid bodies other than the `bad-signature` ones are correctly signed, so they reach the parser.

## `group_rules`

`[{name, rule, allow, authority, groups, expect}]`: `allow` is `RCLVA_ALLOW_GROUPS` text; `authority` and `groups` are the certificate's; `expect` is `"allow"` or `"refuse"`.

## `handshakes`

Three entries, all with the same keys and ephemerals:

1. `"admitted"`: the normal exchange. Message 1 is a 512-byte datagram.
2. `"zero-length certificate in message 3"`: messages 1 and 2 as in the first; message 3 carries body length 0 and 64 zero bytes. The handshake itself completes and the result is status 7. (A device without a certificate must stop after message 2; this is what a server does if one does not.)
3. `"message 1 padded to 1200 bytes"`: more padding than the minimum. The padding is part of the payload, so every hash and key differs from the first.

| key | content |
|---|---|
| `protocol_name` | text, `Noise_XX_25519_ChaChaPoly_SHA256` |
| `prologue` | hex of `RCLVA/1` |
| `trust`, `now` | the trust list text and the time both sides use |
| `initiator`, `responder` | `{static_private, static_public, ephemeral_private, ephemeral_public}`; the initiator is the client |
| `h_after_prologue` | `h` after `MixHash(prologue)` |
| `payload_1`, `payload_2`, `payload_3` | the exact Noise payload bytes |
| `payload_1_fields` | `{version, flags, padding}`: `padding` is the number of bytes after `flags` (zeros, then `FF FF`), so the datagram is `5 + 32 + 2 + padding` bytes |
| `payload_2_fields` | `{certificate (handshake form, hex), policy_seq, required}` |
| `payload_3_fields` | `{certificate (handshake form, hex; 66 zero bytes in the second entry), build (hex), version (text), platform (text)}` |
| `message_1`, `message_2`, `message_3` | the Noise messages |
| `datagram_1`, `datagram_2`, `datagram_3` | what goes on the wire: `FF 52 56 41`, the type byte (1, 2, 3), then the Noise message |
| `h_after_message_1`, `_2`, `_3` | `h` after each message; `h_after_message_3` is the handshake hash |
| `split` | `{client_to_server, server_to_client}`: the first and second key of `Split()` |
| `trace` | for debugging: the initiator's `{step, ck, k, n, h}` after every token and payload (`k` is `""` before the first DH). Steps: `prologue`, `message 1: e`, `message 1: payload`, `message 2: e`, `ee`, `s`, `es`, `payload`, `message 3: s`, `se`, `payload` |
| `server_settings` | `{allow_groups, require_build, fail_closed, policies: [text form]}` used for the verdict |
| `result` | `{status, reason (text), plaintext, type, counter, datagram}`: the result datagram, type 4, the server's counter 0; `plaintext` is `u8 status` then the reason as UTF-8 (A12) |
| `client_device_fingerprint` | text |

Sizes: datagram 1 is `5 + 32 + payload` (at least 512, even, last two bytes `FF FF`); datagram 2 is `5 + 32 + 48 + payload + 16` and never longer than the datagram 1 it answers; datagram 3 is `5 + 48 + payload + 16`.

## `handshakes_invalid`

`[{name, rule, side, step, datagram_1, datagram_2?, datagram_3?, expect}]`. The side under test (`"initiator"` or `"responder"`) uses its keys and ephemeral from `handshakes[0]`; the datagrams are what it is given (or, for its own, what it must produce).

- `side: "responder"` with only `datagram_1`: the server is handed `datagram_1`. It must fail with `expect` and **send nothing**; `step` says where (the datagram rules of type 1: at least 512 bytes, even, padding of zeros ending in `FF FF`; the hello; or the zero DH result when writing message 2).
- `side: "responder"` with `datagram_3`: `datagram_1` is the good one, the server's answer must equal `datagram_2`, then reading `datagram_3` must fail.
- `side: "initiator"`: its datagram 1 must equal `datagram_1`; then reading `datagram_2` and verifying the server certificate in it (trust list and `now` of `handshakes[0]`, no revoked serials) must fail with `expect`. For the certificate reasons the message decrypts fine; the client **sends no message 3** in answer to it, and `expect` is the fault it would report if the attempt timed out.

In every initiator case the datagram is dropped and the handshake state is exactly what it was before it (A21, C2): the real `datagram_2` of `handshakes[0]`, given next, must still produce `datagram_3` of `handshakes[0]`. A selftest should check that too.

## `handshakes_recover`

`[{name, rule, side, deliver: [hex..], expect_datagram}]` (A21, C2). The side under test, with the keys of `handshakes[0]`, is given the datagrams of `deliver` in order. All but the last must be ignored without spoiling the handshake; after the last (the real one) it produces `expect_datagram`: for the initiator its datagram 3, for the responder (whose `deliver` starts with datagram 1) the result datagram.

Three cases: for the initiator, three well-formed message 2 from someone who is not the server (a static key of its own, with a certificate of an unknown authority, one with a forged signature, and the real server's certificate stolen), then the real one (C2); for the initiator, three damaged copies of message 2, then the real one; for the responder, three damaged copies of message 3, then the real one.

## `admission`

`[{name, rule, certificate, client_static, build, trust, policies, allow_groups, require_build, fail_closed, now, expect_status, expect_identity}]`.

`certificate` is the handshake form from message 3 (hex). `client_static` is the key the handshake authenticated. `build` is the reported build fingerprint (hex). `policies` are the policies the server **holds**: `[{authority, body, signature, text_form}]`; parse them without the expiry check (a held policy may have expired since it was accepted; that is what the fail-closed cases are about). `expect_status` is the section 5 status; `expect_identity` is `subject@authority` when admitted, else `""`.

Order of checks (E9): authority trusted and signature (1) → parse (1) → that authority's policy present and, when fail-closed, unexpired (6) → kind (1) → not yet valid (1) → expired (2) → revoked (3) → key (1) → group (4) → build (5). The build is checked against the policy of the certificate's own authority (A18). The cases named "two faults" depend on this order; the others have one fault.

## `transport`

`{magic, client_to_server_key, server_to_client_key, datagrams, invalid, refusals}`. `magic` is `ff525641`. The keys are `handshakes[0].split`.

- `datagrams`: `[{direction, type, counter (decimal string), header, nonce, plaintext, datagram, note?}]`. `datagram` is `header | 8-byte little-endian counter | ciphertext | 16-byte tag`, where `header` is the 5 bytes `FF 52 56 41 <type>` and is also the AEAD associated data. `nonce` is the 12-byte AEAD nonce (four zero bytes, then the counter little-endian). Sealing `plaintext` with the key of `direction` at `counter` must give `datagram` exactly; opening it must give `plaintext`. Types: 4 result (server to client only), 5 game data, 7 close (empty).
- `invalid`: `[{name, rule, direction, datagram, expect: "drop"}]`: the receiver of `direction` must drop `datagram`. The receiver of `client_to_server` is a server and accepts types 5 and 7 only; the receiver of `server_to_client` is a client and accepts 4, 5 and 7.
- `refusals`: `[{status, reason (text), datagram}]`: type 6, plain: `FF 52 56 41 06`, `u8 status`, the reason as UTF-8.

## `replay`

`[{name, rule, steps: [{counter (decimal string), expect}]}]`. Each case starts with a fresh window. Every step is a datagram whose tag verified, carrying that counter; `expect` is `"accept"` or `"drop"`. An accepted counter is recorded before the next step. The rule (A11): accept when nothing has been accepted yet, or `counter > top`, or `1 <= top - counter <= 1024` and not accepted before; never accept `counter >= 2^62`.

## `log`

| key | content |
|---|---|
| `authority`, `zero_hash` | `rcl`; 64 zeros |
| `lines` | `[{n, line, line_text, hash}]`: `line` is the exact line bytes (hex, no newline), `line_text` the same as text, `hash` its SHA-256 (what the next line carries in `prev`) |
| `head`, `earlier_head`, `empty_head` | signed heads for all 8 lines, the first 3, and an empty log: `{fields: {authority, count, hash, time}, body, body_lines, signature, signed_by, text_form}` |
| `cases` | `[{name, rule, first_n, prev, lines: [hex], trust, head, expect, at}]` |

A case: check that `lines` are entries `first_n`, `first_n + 1`, ... each carrying the hash of the one before (the first must carry `prev`). If `head` is not `""`, verify it (text form) against `trust` and compare its `count` and `hash` with the number and hash of the last line. `expect` is `valid` or a reason; `at` is the entry number where a chain goes wrong (for a head mismatch, the number of the last line given; 0 otherwise).

A log line is a JSON object with exactly the keys `n, time, type, kind, serial, subject, groups, device, build, label, reason, admin, prev` in that order, no spaces (A16, A17).

## History of the layout

- 2: first file: `authority` line in every body, trust lists, group rules, admission, the log.
- 3: RCLVA datagrams (section 9): `datagram_1..3` in handshakes, the header as associated data, `transport.datagrams` in place of `transport.frames`, `handshakes_recover`, log lines with `kind` and `label`.
- 4: message 1 padding ends in `FF FF` and the datagram is even (E11); the "no certificate" form is a protocol error (E3 as ruled); close is empty (E12).
- 4, one case added (C2): `handshakes_recover` gained its first entry, the forged-but-well-formed message 2. Nothing else in the file changed, so the layout number stays 4.

Unchanged since layout 2: `keys`, `trust_lists`, the small examples, `certificates`, `policies`, `group_rules`, `replay`, and all of `admission` except that its "no certificate" case is gone.
