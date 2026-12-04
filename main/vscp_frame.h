/*
  vscp_frame.h - VSCP general binary protocol frames (UDP and multicast)

  https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_over_binary

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VSCP_FRAME_MAX_DATA 512

typedef struct {
  uint16_t vscp_class;
  uint16_t vscp_type;
  uint8_t guid[16];
  uint16_t size;
  const uint8_t *data; // Points into the buffer given to vscp_frame_decode
} vscp_frame_event_t;

typedef enum {
  VSCP_FRAME_OK = 0,
  VSCP_FRAME_NOT_EVENT, // A valid frame, but not an event (command, reply)
  VSCP_FRAME_BAD_FORMAT,
  VSCP_FRAME_BAD_CRC,
  VSCP_FRAME_NO_KEY,   // Encrypted, but no key (or a key of another size) is set
  VSCP_FRAME_BAD_HMAC, // HMAC missing or wrong
  VSCP_FRAME_DECRYPT,  // Could not be decrypted (wrong key)
  VSCP_FRAME_PLAIN,    // Not encrypted, but a key is set
} vscp_frame_result_t;

/**
 * @brief Set the keys. Call before vscp_frame_decode.
 * @param key AES key, 16, 24 or 32 bytes, or NULL for plain frames only.
 *        When set, only encrypted frames are accepted.
 * @param key_len Size of key
 * @param hmac_key 32-byte HMAC-SHA256 key, or NULL. When set, only
 *        authenticated (version 1) frames are accepted.
 * @return true if the keys could be used
 */
bool vscp_frame_set_keys(const uint8_t *key, size_t key_len, const uint8_t *hmac_key);

/**
 * @brief Decode one datagram
 * @param buf The datagram. Decrypted in place.
 * @param len Size of the datagram
 * @param ev The event, ev->data points into buf
 */
vscp_frame_result_t vscp_frame_decode(uint8_t *buf, size_t len, vscp_frame_event_t *ev);

/**
 * @brief Text for a result
 */
const char *vscp_frame_result_text(vscp_frame_result_t r);

/**
 * @brief AES-128-CBC encrypt with zero padding (websocket login)
 * @param key 16 bytes
 * @param iv 16 bytes
 * @param in Plain text
 * @param len Size of in
 * @param out At least len rounded up to 16 bytes
 * @return Bytes written to out, 0 on error
 */
size_t vscp_aes128_zeropad_encrypt(const uint8_t *key, const uint8_t *iv, const uint8_t *in, size_t len,
                                   uint8_t *out);
