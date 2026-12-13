/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The crypto module: hashes, HMAC, key derivation, secure random bytes and
 * authenticated encryption, all from the vendored Mbed TLS through its PSA
 * crypto API (the same library `hash`, `uuid` and TLS use).
 *
 * Digests and MACs come back as lowercase hex, like hash.sha256; keys,
 * derived keys and random bytes as raw bytes in a str. seal() makes a
 * random 12-byte nonce for each message and puts it in front of the
 * ciphertext, so callers never choose (or reuse) one:
 *
 *     sealed = nonce (12 bytes) || ciphertext || tag (16 bytes)
 */
#include "stdlib/native.h"

#include "mbedtls/platform_util.h"
#include "psa/crypto.h"

#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define NONCE_SIZE  12
#define TAG_SIZE    16
#define MAX_RANDOM  ((int64_t)1 << 20) /* random_bytes: 1 MiB at a time */
#define MAX_DERIVED 1024               /* pbkdf2 and hkdf: bytes of key a call */

static bool start(PlumNative *n, const char *fn) {
    psa_status_t status = psa_crypto_init(); /* once per process; later calls do nothing */
    if (status != PSA_SUCCESS) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the crypto library failed (%d)", fn,
                                 (int)status);
    }
    return true;
}

static bool failed(PlumNative *n, const char *fn, psa_status_t status) {
    return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the crypto library failed (%d)", fn,
                             (int)status);
}

/* ---- Hash names ------------------------------------------------------ */

static const struct {
    const char *name;
    psa_algorithm_t alg;
} hashes[] = {
    {"sha256", PSA_ALG_SHA_256},    {"sha384", PSA_ALG_SHA_384},    {"sha512", PSA_ALG_SHA_512},
    {"sha224", PSA_ALG_SHA_224},    {"sha3-256", PSA_ALG_SHA3_256}, {"sha3-384", PSA_ALG_SHA3_384},
    {"sha3-512", PSA_ALG_SHA3_512}, {"sha3-224", PSA_ALG_SHA3_224}, {"sha1", PSA_ALG_SHA_1},
};

#define HASH_NAMES "sha256, sha384, sha512, sha224, sha3-256, sha3-384, sha3-512, sha3-224 or sha1"

/* The hash named by the str at args[at] ("sha256" when left out). */
static bool get_hash(PlumNative *n, const char *fn, const PlumValue *args, int argc, int at,
                     psa_algorithm_t *alg) {
    if (argc <= at || plum_is_none(args[at])) {
        *alg = PSA_ALG_SHA_256;
        return true;
    }
    const PlumString *s = plum_as_string(args[at]);
    for (size_t i = 0; i < sizeof hashes / sizeof hashes[0]; i++) {
        if (s->len == strlen(hashes[i].name) && memcmp(s->chars, hashes[i].name, s->len) == 0) {
            *alg = hashes[i].alg;
            return true;
        }
    }
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "%s: \"%.*s\" isn't a hash this module has; use " HASH_NAMES, fn,
                             (int)(s->len > 40 ? 40 : s->len), s->chars);
}

static PlumValue hex_value(const uint8_t *bytes, size_t len) {
    static const char digits[] = "0123456789abcdef";
    PlumString *out = plum_string_alloc(len * 2);
    for (size_t i = 0; i < len; i++) {
        out->chars[2 * i] = digits[bytes[i] >> 4];
        out->chars[2 * i + 1] = digits[bytes[i] & 0x0F];
    }
    return plum_obj(&out->obj);
}

/* An int argument that must lie in [low, high]. */
static bool get_count(PlumNative *n, const char *fn, const char *what, const PlumValue *args,
                      int argc, int at, int64_t fallback, int64_t low, int64_t high, int64_t *out) {
    int64_t v = argc <= at || plum_is_none(args[at]) ? fallback : plum_as_int(args[at]);
    if (v < low || v > high) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: %s must be %lld to %lld, not %lld", fn,
                                 what, (long long)low, (long long)high, (long long)v);
    }
    *out = v;
    return true;
}

static const PlumString *opt_str(const PlumValue *args, int argc, int at) {
    return argc <= at || plum_is_none(args[at]) ? NULL : plum_as_string(args[at]);
}

/* ---- Hashes and HMAC ------------------------------------------------- */

/* digest(data, algorithm = "sha256"): the hash of the bytes, as hex. */
static bool c_digest(ARGS) {
    const char *fn = "crypto.digest";
    const PlumString *data = plum_as_string(args[0]);
    psa_algorithm_t alg;
    if (!get_hash(n, fn, args, argc, 1, &alg) || !start(n, fn)) {
        return false;
    }
    uint8_t digest[PSA_HASH_MAX_SIZE];
    size_t got = 0;
    psa_status_t status =
        psa_hash_compute(alg, (const uint8_t *)data->chars, data->len, digest, sizeof digest, &got);
    if (status != PSA_SUCCESS) {
        return failed(n, fn, status);
    }
    *result = hex_value(digest, got);
    return true;
}

/*
 * HMAC (RFC 2104) of `data` under `key`. PSA takes no empty HMAC key and
 * none longer than PSA_MAX_KEY_BITS, but HMAC itself fixes both: a key
 * longer than the hash's block is replaced by its hash, and a shorter one
 * is padded with zero bytes, so "" and "\0" are the same key.
 */
static bool hmac(PlumNative *n, const char *fn, psa_algorithm_t hash, const PlumString *key,
                 const uint8_t *data, size_t data_len, uint8_t *mac, size_t *mac_len) {
    if (!start(n, fn)) {
        return false;
    }
    uint8_t short_key[PSA_HASH_MAX_SIZE] = {0};
    const uint8_t *k = (const uint8_t *)key->chars;
    size_t k_len = key->len;
    psa_status_t status = PSA_SUCCESS;
    if (k_len > PSA_HASH_BLOCK_LENGTH(hash)) {
        status = psa_hash_compute(hash, k, k_len, short_key, sizeof short_key, &k_len);
        k = short_key;
    } else if (k_len == 0) {
        k = short_key;
        k_len = 1;
    }
    psa_key_id_t id = 0;
    if (status == PSA_SUCCESS) {
        psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
        psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);
        psa_set_key_algorithm(&attr, PSA_ALG_HMAC(hash));
        status = psa_import_key(&attr, k, k_len, &id);
    }
    if (status == PSA_SUCCESS) {
        status = psa_mac_compute(id, PSA_ALG_HMAC(hash), data, data_len, mac, PSA_HASH_MAX_SIZE,
                                 mac_len);
    }
    psa_destroy_key(id);
    mbedtls_platform_zeroize(short_key, sizeof short_key);
    if (status != PSA_SUCCESS) {
        return failed(n, fn, status);
    }
    return true;
}

/* hmac(key, data, algorithm = "sha256"): the HMAC as hex. */
static bool c_hmac(ARGS) {
    const char *fn = "crypto.hmac";
    const PlumString *data = plum_as_string(args[1]);
    psa_algorithm_t alg;
    if (!get_hash(n, fn, args, argc, 2, &alg)) {
        return false;
    }
    uint8_t mac[PSA_HASH_MAX_SIZE];
    size_t got = 0;
    if (!hmac(n, fn, alg, plum_as_string(args[0]), (const uint8_t *)data->chars, data->len, mac,
              &got)) {
        return false;
    }
    *result = hex_value(mac, got);
    return true;
}

/* equal(a, b): compares the bytes in a time that depends only on the
 * lengths, never on where the first difference is. */
static bool c_equal(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *a = plum_as_string(args[0]);
    const PlumString *b = plum_as_string(args[1]);
    if (a->len != b->len) {
        *result = plum_bool(false);
        return true;
    }
    const volatile unsigned char *x = (const volatile unsigned char *)a->chars;
    const volatile unsigned char *y = (const volatile unsigned char *)b->chars;
    unsigned char diff = 0;
    for (size_t i = 0; i < a->len; i++) {
        diff |= (unsigned char)(x[i] ^ y[i]);
    }
    *result = plum_bool(diff == 0);
    return true;
}

/* ---- Key derivation -------------------------------------------------- */

/* Read `len` bytes out of a set-up derivation into a new str. */
static bool derive_out(PlumNative *n, const char *fn, psa_key_derivation_operation_t *op,
                       psa_status_t status, size_t len, PlumValue *result) {
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_set_capacity(op, len);
    }
    PlumString *out = plum_string_alloc(len);
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_output_bytes(op, (uint8_t *)out->chars, len);
    }
    psa_key_derivation_abort(op);
    if (status != PSA_SUCCESS) {
        plum_release(plum_obj(&out->obj));
        return failed(n, fn, status);
    }
    *result = plum_obj(&out->obj);
    return true;
}

/* pbkdf2(password, salt, iterations, length = 32, algorithm = "sha256") */
static bool c_pbkdf2(ARGS) {
    const char *fn = "crypto.pbkdf2";
    const PlumString *password = plum_as_string(args[0]);
    const PlumString *salt = plum_as_string(args[1]);
    int64_t iterations = 0, length = 0;
    psa_algorithm_t hash;
    if (!get_count(n, fn, "iterations", args, argc, 2, 0, 1, 0xFFFFFFFF, &iterations) ||
        !get_count(n, fn, "length", args, argc, 3, 32, 1, MAX_DERIVED, &length) ||
        !get_hash(n, fn, args, argc, 4, &hash) || !start(n, fn)) {
        return false;
    }
    psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
    psa_status_t status = psa_key_derivation_setup(&op, PSA_ALG_PBKDF2_HMAC(hash));
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_input_integer(&op, PSA_KEY_DERIVATION_INPUT_COST,
                                                  (uint64_t)iterations);
    }
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT,
                                                (const uint8_t *)salt->chars, salt->len);
    }
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_PASSWORD,
                                                (const uint8_t *)password->chars, password->len);
    }
    return derive_out(n, fn, &op, status, (size_t)length, result);
}

/* hkdf(secret, salt = "", info = "", length = 32, algorithm = "sha256") */
static bool c_hkdf(ARGS) {
    const char *fn = "crypto.hkdf";
    const PlumString *secret = plum_as_string(args[0]);
    const PlumString *salt = opt_str(args, argc, 1);
    const PlumString *info = opt_str(args, argc, 2);
    int64_t length = 0;
    psa_algorithm_t hash;
    if (!get_hash(n, fn, args, argc, 4, &hash)) {
        return false;
    }
    /* 1024 is well within RFC 5869's limit of 255 hash lengths */
    if (!get_count(n, fn, "length", args, argc, 3, 32, 1, MAX_DERIVED, &length) || !start(n, fn)) {
        return false;
    }
    psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
    psa_status_t status = psa_key_derivation_setup(&op, PSA_ALG_HKDF(hash));
    if (status == PSA_SUCCESS && salt != NULL && salt->len > 0) {
        status = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT,
                                                (const uint8_t *)salt->chars, salt->len);
    }
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SECRET,
                                                (const uint8_t *)secret->chars, secret->len);
    }
    if (status == PSA_SUCCESS) {
        status = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_INFO,
                                                info != NULL ? (const uint8_t *)info->chars : NULL,
                                                info != NULL ? info->len : 0);
    }
    return derive_out(n, fn, &op, status, (size_t)length, result);
}

/* ---- Secure random --------------------------------------------------- */

static bool random_into(PlumNative *n, const char *fn, uint8_t *out, size_t len) {
    if (!start(n, fn)) {
        return false;
    }
    psa_status_t status = psa_generate_random(out, len);
    if (status != PSA_SUCCESS) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the system's secure random source failed (%d)", fn,
                                 (int)status);
    }
    return true;
}

/* random_bytes(count): `count` bytes from the system's secure random source. */
static bool c_random_bytes(ARGS) {
    const char *fn = "crypto.random_bytes";
    int64_t count = 0;
    if (!get_count(n, fn, "count", args, argc, 0, 0, 0, MAX_RANDOM, &count)) {
        return false;
    }
    PlumString *out = plum_string_alloc((size_t)count);
    if (count > 0 && !random_into(n, fn, (uint8_t *)out->chars, (size_t)count)) {
        plum_release(plum_obj(&out->obj));
        return false;
    }
    *result = plum_obj(&out->obj);
    return true;
}

/* token(size = 32): `size` random bytes as URL-safe Base64, no padding. */
static bool c_token(ARGS) {
    const char *fn = "crypto.token";
    int64_t size = 0;
    if (!get_count(n, fn, "size", args, argc, 0, 32, 1, 1024, &size)) {
        return false;
    }
    uint8_t bytes[1024];
    if (!random_into(n, fn, bytes, (size_t)size)) {
        return false;
    }
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t len = (size_t)size, out_len = len / 3 * 4 + (len % 3 == 0 ? 0 : len % 3 + 1);
    PlumString *out = plum_string_alloc(out_len);
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)bytes[i] << 16;
        v |= i + 1 < len ? (uint32_t)bytes[i + 1] << 8 : 0;
        v |= i + 2 < len ? (uint32_t)bytes[i + 2] : 0;
        size_t chars = i + 2 < len ? 4 : i + 1 < len ? 3 : 2;
        for (size_t k = 0; k < chars; k++) {
            out->chars[o++] = alphabet[(v >> (18 - 6 * k)) & 0x3F];
        }
    }
    mbedtls_platform_zeroize(bytes, sizeof bytes);
    *result = plum_obj(&out->obj);
    return true;
}

/* ---- Authenticated encryption ---------------------------------------- */

/* The cipher named at args[at] ("aes-gcm" when left out), and the key it
 * needs, imported for one use. */
static bool aead_key(PlumNative *n, const char *fn, const PlumString *key, const PlumValue *args,
                     int argc, int at, psa_key_usage_t usage, psa_key_id_t *id,
                     psa_algorithm_t *alg) {
    const PlumString *name = opt_str(args, argc, at);
    bool chacha = false;
    if (name != NULL && name->len == 17 && memcmp(name->chars, "chacha20-poly1305", 17) == 0) {
        chacha = true;
    } else if (name != NULL && !(name->len == 7 && memcmp(name->chars, "aes-gcm", 7) == 0)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: \"%.*s\" isn't a cipher this module has; use \"aes-gcm\" "
                                 "or \"chacha20-poly1305\"",
                                 fn, (int)(name->len > 40 ? 40 : name->len), name->chars);
    }
    if (chacha ? key->len != 32 : key->len != 16 && key->len != 24 && key->len != 32) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the key is %zu bytes; %s takes %s (make one with "
                                 "crypto.new_key())",
                                 fn, key->len, chacha ? "chacha20-poly1305" : "aes-gcm",
                                 chacha ? "32" : "16, 24 or 32");
    }
    if (!start(n, fn)) {
        return false;
    }
    *alg = chacha ? PSA_ALG_CHACHA20_POLY1305 : PSA_ALG_GCM;
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attr, chacha ? PSA_KEY_TYPE_CHACHA20 : PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, key->len * 8);
    psa_set_key_usage_flags(&attr, usage);
    psa_set_key_algorithm(&attr, *alg);
    psa_status_t status = psa_import_key(&attr, (const uint8_t *)key->chars, key->len, id);
    if (status != PSA_SUCCESS) {
        return failed(n, fn, status);
    }
    return true;
}

/* new_key(): 32 random bytes, a key for either cipher. */
static bool c_new_key(ARGS) {
    (void)args;
    (void)argc;
    PlumString *out = plum_string_alloc(32);
    if (!random_into(n, "crypto.new_key", (uint8_t *)out->chars, 32)) {
        plum_release(plum_obj(&out->obj));
        return false;
    }
    *result = plum_obj(&out->obj);
    return true;
}

/* seal(key, message, associated = "", cipher = "aes-gcm"): nonce, ciphertext, tag. */
static bool c_seal(ARGS) {
    const char *fn = "crypto.seal";
    const PlumString *key = plum_as_string(args[0]);
    const PlumString *message = plum_as_string(args[1]);
    const PlumString *ad = opt_str(args, argc, 2);
    if (message->len > PLUM_MAX_STRING - NONCE_SIZE - TAG_SIZE) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the sealed message would be longer than %zu bytes, the most "
                                 "a str can hold",
                                 fn, PLUM_MAX_STRING);
    }
    psa_key_id_t id = 0;
    psa_algorithm_t alg;
    if (!aead_key(n, fn, key, args, argc, 3, PSA_KEY_USAGE_ENCRYPT, &id, &alg)) {
        return false;
    }
    PlumString *out = plum_string_alloc(NONCE_SIZE + message->len + TAG_SIZE);
    uint8_t *nonce = (uint8_t *)out->chars;
    if (!random_into(n, fn, nonce, NONCE_SIZE)) {
        psa_destroy_key(id);
        plum_release(plum_obj(&out->obj));
        return false;
    }
    size_t got = 0;
    psa_status_t status =
        psa_aead_encrypt(id, alg, nonce, NONCE_SIZE, ad != NULL ? (const uint8_t *)ad->chars : NULL,
                         ad != NULL ? ad->len : 0, (const uint8_t *)message->chars, message->len,
                         nonce + NONCE_SIZE, message->len + TAG_SIZE, &got);
    psa_destroy_key(id);
    if (status != PSA_SUCCESS || got != message->len + TAG_SIZE) {
        plum_release(plum_obj(&out->obj));
        return failed(n, fn, status);
    }
    *result = plum_obj(&out->obj);
    return true;
}

/* open(key, sealed, associated = "", cipher = "aes-gcm"): the message, if
 * nothing about it changed. */
static bool c_open(ARGS) {
    const char *fn = "crypto.open";
    const PlumString *key = plum_as_string(args[0]);
    const PlumString *sealed = plum_as_string(args[1]);
    const PlumString *ad = opt_str(args, argc, 2);
    psa_key_id_t id = 0;
    psa_algorithm_t alg;
    if (!aead_key(n, fn, key, args, argc, 3, PSA_KEY_USAGE_DECRYPT, &id, &alg)) {
        return false;
    }
    if (sealed->len < NONCE_SIZE + TAG_SIZE) {
        psa_destroy_key(id);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: a sealed message is at least %d bytes (a %d-byte nonce and "
                                 "a %d-byte tag); this one is %zu",
                                 fn, NONCE_SIZE + TAG_SIZE, NONCE_SIZE, TAG_SIZE, sealed->len);
    }
    const uint8_t *nonce = (const uint8_t *)sealed->chars;
    size_t body = sealed->len - NONCE_SIZE;
    PlumString *out = plum_string_alloc(body - TAG_SIZE);
    size_t got = 0;
    psa_status_t status = psa_aead_decrypt(
        id, alg, nonce, NONCE_SIZE, ad != NULL ? (const uint8_t *)ad->chars : NULL,
        ad != NULL ? ad->len : 0, nonce + NONCE_SIZE, body, (uint8_t *)out->chars, out->len, &got);
    psa_destroy_key(id);
    if (status != PSA_SUCCESS || got != out->len) {
        plum_release(plum_obj(&out->obj));
        if (status == PSA_ERROR_INVALID_SIGNATURE) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "%s: the message doesn't authenticate: it was changed, or "
                                     "the key, the associated data or the cipher is wrong",
                                     fn);
        }
        return failed(n, fn, status);
    }
    *result = plum_obj(&out->obj);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"digest", "(data: str, algorithm: str = \"sha256\") -> str", c_digest,
     "the hash of the bytes as lowercase hex: sha256, sha384, sha512, sha224, sha3-256, "
     "sha3-384, sha3-512, sha3-224, or sha1 (legacy)"},
    {"hmac", "(key: str, data: str, algorithm: str = \"sha256\") -> str", c_hmac,
     "the HMAC of the bytes under the key (RFC 2104), as lowercase hex"},
    {"equal", "(a: str, b: str) -> bool", c_equal,
     "are the two the same bytes? in constant time, for comparing MACs and tokens"},
    {"pbkdf2",
     "(password: str, salt: str, iterations: int, length: int = 32, algorithm: str = "
     "\"sha256\") -> str",
     c_pbkdf2, "a key of length bytes from a password, by PBKDF2 with HMAC (RFC 8018)"},
    {"hkdf",
     "(secret: str, salt: str = \"\", info: str = \"\", length: int = 32, algorithm: str = "
     "\"sha256\") -> str",
     c_hkdf, "a key of length bytes from a secret that is already random, by HKDF (RFC 5869)"},
    {"random_bytes", "(count: int) -> str", c_random_bytes,
     "count bytes (up to 1 MiB) from the system's secure random source"},
    {"token", "(size: int = 32) -> str", c_token,
     "size secure random bytes as URL-safe Base64 text without padding, for session ids and "
     "reset links"},
    {"new_key", "() -> str", c_new_key, "a new random 32-byte key for seal and open"},
    {"seal", "(key: str, message: str, associated: str = \"\", cipher: str = \"aes-gcm\") -> str",
     c_seal,
     "encrypt and authenticate the message with a fresh random nonce: aes-gcm or "
     "chacha20-poly1305"},
    {"open", "(key: str, sealed: str, associated: str = \"\", cipher: str = \"aes-gcm\") -> str",
     c_open, "the message seal made, after checking nothing about it changed"},
};

const PlumNativeModule plum_module_crypto = {
    "crypto",  "hashes, HMAC, key derivation, secure random bytes and authenticated encryption",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
