/*
  vscp_frame.c - VSCP general binary protocol frames (UDP and multicast)

  A datagram is one of
    [type][body][CRC]                           plain
    [type][AES-CBC(body, CRC, PKCS#7)][IV]      encrypted (type & 0x0f = 1, 2, 3)
    [55][version/length][...as above...][HMAC]  with a prefix, version 1 = HMAC-SHA256
  The type byte is (frame format << 4) | encryption. Formats 0 and 1 are
  events. The body starts with the VSCP head; the offsets of class, type,
  GUID and data are the same in both formats.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <string.h>

#include <esp_log.h>
#include <psa/crypto.h>

#include "vscp_frame.h"

static const char *TAG = "frame";

static psa_key_id_t s_aes_key;
static size_t s_aes_len;
static psa_key_id_t s_hmac_key;
static bool s_hmac;

// Offsets in the body (the frame without the type byte)
#define BODY_CLASS 13
#define BODY_TYPE  15
#define BODY_GUID  17
#define BODY_SIZE  33
#define BODY_DATA  35
#define BODY_MIN   37 // Without data, with CRC

static bool
crypto_init(void)
{
  static bool done;
  if (!done) {
    done = psa_crypto_init() == PSA_SUCCESS;
  }
  return done;
}

static uint16_t
crc16_ccitt(const uint8_t *p, size_t n)
{
  uint16_t crc = 0xffff;
  while (n--) {
    crc ^= (uint16_t) (*p++) << 8;
    for (int i = 0; i < 8; i++) {
      crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
    }
  }
  return crc;
}

bool
vscp_frame_set_keys(const uint8_t *key, size_t key_len, const uint8_t *hmac_key)
{
  if (!crypto_init()) {
    return false;
  }
  if (s_aes_key) {
    psa_destroy_key(s_aes_key);
    s_aes_key = 0;
  }
  if (s_hmac_key) {
    psa_destroy_key(s_hmac_key);
    s_hmac_key = 0;
  }
  s_aes_len = 0;
  s_hmac    = false;

  if (key && key_len) {
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_CBC_NO_PADDING);
    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, key_len * 8);
    if (psa_import_key(&attr, key, key_len, &s_aes_key) != PSA_SUCCESS) {
      ESP_LOGE(TAG, "AES key not usable");
      return false;
    }
    s_aes_len = key_len;
  }
  if (hmac_key) {
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attr, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attr, 256);
    if (psa_import_key(&attr, hmac_key, 32, &s_hmac_key) != PSA_SUCCESS) {
      ESP_LOGE(TAG, "HMAC key not usable");
      return false;
    }
    s_hmac = true;
  }
  return true;
}

static bool
hmac_ok(const uint8_t *msg, size_t len, const uint8_t *tag)
{
  uint8_t mac[32];
  size_t mac_len;
  if (psa_mac_compute(s_hmac_key, PSA_ALG_HMAC(PSA_ALG_SHA_256), msg, len, mac, sizeof(mac), &mac_len) !=
      PSA_SUCCESS) {
    return false;
  }
  uint8_t diff = 0;
  for (int i = 0; i < 16; i++) { // Constant time compare of the truncated tag
    diff |= mac[i] ^ tag[i];
  }
  return diff == 0;
}

static bool
aes_cbc_decrypt(uint8_t *data, size_t len, const uint8_t *iv)
{
  psa_cipher_operation_t op = PSA_CIPHER_OPERATION_INIT;
  size_t n1 = 0, n2 = 0;
  // Decrypted in place: PSA allows the output to overlap the input exactly
  bool ok = psa_cipher_decrypt_setup(&op, s_aes_key, PSA_ALG_CBC_NO_PADDING) == PSA_SUCCESS &&
            psa_cipher_set_iv(&op, iv, 16) == PSA_SUCCESS &&
            psa_cipher_update(&op, data, len, data, len, &n1) == PSA_SUCCESS &&
            psa_cipher_finish(&op, data + n1, len - n1, &n2) == PSA_SUCCESS && n1 + n2 == len;
  if (!ok) {
    psa_cipher_abort(&op);
  }
  return ok;
}

vscp_frame_result_t
vscp_frame_decode(uint8_t *buf, size_t len, vscp_frame_event_t *ev)
{
  uint8_t *p = buf;
  size_t n   = len;

  // Prefix: 0x55, 3 bits version and 13 bits length
  if (n >= 3 && p[0] == 0x55) {
    int version = p[1] >> 5;
    size_t plen = ((p[1] & 0x1f) << 8) | p[2];
    if (plen != n - 3) {
      return VSCP_FRAME_BAD_FORMAT;
    }
    if (version == 1) {
      if (!s_hmac) {
        return VSCP_FRAME_NO_KEY;
      }
      if (n < 3 + 1 + 16 + 16 || !hmac_ok(p, n - 16, p + n - 16)) {
        return VSCP_FRAME_BAD_HMAC;
      }
      n -= 16;
    }
    else if (version != 0) {
      return VSCP_FRAME_BAD_FORMAT;
    }
    else if (s_hmac) {
      return VSCP_FRAME_BAD_HMAC;
    }
    p += 3;
    n -= 3;
  }
  else if (s_hmac) {
    return VSCP_FRAME_BAD_HMAC; // Only authenticated frames when a HMAC key is set
  }

  if (n < 1) {
    return VSCP_FRAME_BAD_FORMAT;
  }
  int format     = p[0] >> 4;
  int encryption = p[0] & 0x0f;
  if (format > 1) {
    return VSCP_FRAME_NOT_EVENT;
  }
  uint8_t *body = p + 1;
  size_t blen   = n - 1;

  if (!encryption && s_aes_len) {
    return VSCP_FRAME_PLAIN;
  }
  if (encryption) {
    static const size_t key_len[] = { 0, 16, 24, 32 };
    if (encryption > 3 || !s_aes_len || key_len[encryption] != s_aes_len) {
      return VSCP_FRAME_NO_KEY;
    }
    if (blen < 32 || (blen - 16) % 16) {
      return VSCP_FRAME_BAD_FORMAT;
    }
    blen -= 16; // The IV is last
    if (!aes_cbc_decrypt(body, blen, body + blen)) {
      return VSCP_FRAME_DECRYPT;
    }
    uint8_t pad = body[blen - 1];
    if (pad < 1 || pad > 16) {
      return VSCP_FRAME_DECRYPT;
    }
    for (int i = 1; i <= pad; i++) {
      if (body[blen - i] != pad) {
        return VSCP_FRAME_DECRYPT;
      }
    }
    blen -= pad;
  }

  if (blen < BODY_MIN) {
    return VSCP_FRAME_BAD_FORMAT;
  }
  size_t size = (body[BODY_SIZE] << 8) | body[BODY_SIZE + 1];
  if (size > VSCP_FRAME_MAX_DATA || blen != BODY_MIN + size) {
    return VSCP_FRAME_BAD_FORMAT;
  }
  uint16_t crc = (body[BODY_DATA + size] << 8) | body[BODY_DATA + size + 1];
  if (crc16_ccitt(body, BODY_DATA + size) != crc) {
    return VSCP_FRAME_BAD_CRC;
  }

  ev->vscp_class = (body[BODY_CLASS] << 8) | body[BODY_CLASS + 1];
  ev->vscp_type  = (body[BODY_TYPE] << 8) | body[BODY_TYPE + 1];
  memcpy(ev->guid, body + BODY_GUID, 16);
  ev->size = size;
  ev->data = body + BODY_DATA;
  return VSCP_FRAME_OK;
}

const char *
vscp_frame_result_text(vscp_frame_result_t r)
{
  switch (r) {
    case VSCP_FRAME_OK:
      return "ok";
    case VSCP_FRAME_NOT_EVENT:
      return "not an event";
    case VSCP_FRAME_BAD_FORMAT:
      return "bad format";
    case VSCP_FRAME_BAD_CRC:
      return "bad CRC";
    case VSCP_FRAME_NO_KEY:
      return "encrypted, no matching key";
    case VSCP_FRAME_BAD_HMAC:
      return "HMAC missing or wrong";
    case VSCP_FRAME_DECRYPT:
      return "could not decrypt (wrong key?)";
    case VSCP_FRAME_PLAIN:
      return "not encrypted";
  }
  return "?";
}

size_t
vscp_aes128_zeropad_encrypt(const uint8_t *key, const uint8_t *iv, const uint8_t *in, size_t len, uint8_t *out)
{
  if (!crypto_init()) {
    return 0;
  }
  size_t padded = ((len + 15) / 16) * 16;
  if (!padded) {
    padded = 16;
  }
  memset(out, 0, padded);
  memcpy(out, in, len);

  psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_ENCRYPT);
  psa_set_key_algorithm(&attr, PSA_ALG_CBC_NO_PADDING);
  psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&attr, 128);
  psa_key_id_t id;
  if (psa_import_key(&attr, key, 16, &id) != PSA_SUCCESS) {
    return 0;
  }
  psa_cipher_operation_t op = PSA_CIPHER_OPERATION_INIT;
  size_t n1 = 0, n2 = 0;
  bool ok = psa_cipher_encrypt_setup(&op, id, PSA_ALG_CBC_NO_PADDING) == PSA_SUCCESS &&
            psa_cipher_set_iv(&op, iv, 16) == PSA_SUCCESS &&
            psa_cipher_update(&op, out, padded, out, padded, &n1) == PSA_SUCCESS &&
            psa_cipher_finish(&op, out + n1, padded - n1, &n2) == PSA_SUCCESS;
  if (!ok) {
    psa_cipher_abort(&op);
  }
  psa_destroy_key(id);
  return ok ? n1 + n2 : 0;
}
