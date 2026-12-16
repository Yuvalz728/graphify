// Message signing and replay protection for collar_proto frames.
// Every frame gets a trailer: u32 counter (LE) + first 8 bytes of HMAC-SHA256(key, from || frame || counter).
// The key is a second 32-byte secret, separate from the channel PSK, built into base and collar only.
// Uses SHA256 from meshtastic/Crypto (already a Meshtastic dependency on ESP32 and nRF52).
#pragma once
#include <SHA256.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace collar_auth
{

constexpr size_t KEY_LEN = 32, TAG_LEN = 8, TRAILER_LEN = 4 + TAG_LEN;
static_assert(TRAILER_LEN == 12, "keep collar_proto::AUTH_TRAILER_LEN in step");

constexpr bool isHex(const char *s)
{
    return !*s || (((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f') || (*s >= 'A' && *s <= 'F')) && isHex(s + 1));
}

// 64 hex chars -> 32 bytes. Returns false on a bad string and leaves key untouched.
inline bool parseKey(const char *hex, uint8_t out[KEY_LEN])
{
    if (strlen(hex) != KEY_LEN * 2)
        return false;
    uint8_t key[KEY_LEN];
    for (size_t i = 0; i < KEY_LEN * 2; i++) {
        char c = hex[i];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0)
            return false;
        key[i / 2] = (uint8_t)(i % 2 ? key[i / 2] | v : v << 4);
    }
    memcpy(out, key, KEY_LEN);
    return true;
}

inline void tag(const uint8_t key[KEY_LEN], uint32_t from, const uint8_t *frame, size_t len, uint32_t counter,
                uint8_t out[TAG_LEN])
{
    uint8_t f[4] = {(uint8_t)from, (uint8_t)(from >> 8), (uint8_t)(from >> 16), (uint8_t)(from >> 24)};
    uint8_t c[4] = {(uint8_t)counter, (uint8_t)(counter >> 8), (uint8_t)(counter >> 16), (uint8_t)(counter >> 24)};
    SHA256 h;
    h.resetHMAC(key, KEY_LEN);
    h.update(f, 4); // binds the sender, so a frame can't be replayed as if another node sent it
    h.update(frame, len);
    h.update(c, 4);
    h.finalizeHMAC(key, KEY_LEN, out, TAG_LEN);
}

// Appends the trailer after frame[0..len). frame must have TRAILER_LEN spare bytes. Returns the new length.
inline size_t sign(const uint8_t key[KEY_LEN], uint32_t from, uint8_t *frame, size_t len, uint32_t counter)
{
    for (int i = 0; i < 4; i++)
        frame[len + i] = (uint8_t)(counter >> (8 * i));
    tag(key, from, frame, len, counter, frame + len + 4);
    return len + TRAILER_LEN;
}

// Checks the trailer. Returns the frame length without it, or -1 if too short or the tag is wrong.
inline int verify(const uint8_t key[KEY_LEN], uint32_t from, const uint8_t *frame, size_t len, uint32_t &counter)
{
    if (len < 2 + TRAILER_LEN)
        return -1;
    size_t n = len - TRAILER_LEN;
    uint32_t c = frame[n] | frame[n + 1] << 8 | frame[n + 2] << 16 | (uint32_t)frame[n + 3] << 24;
    uint8_t want[TAG_LEN];
    tag(key, from, frame, n, c, want);
    uint8_t diff = 0; // constant time
    for (size_t i = 0; i < TAG_LEN; i++)
        diff |= want[i] ^ frame[n + 4 + i];
    if (diff)
        return -1;
    counter = c; // only a verified counter reaches the caller
    return (int)n;
}

// Sender counter that never repeats across reboots, with few flash writes:
// flash holds a reservation; counters below it may have been used, so a reboot starts there.
struct TxCounter {
    static constexpr uint32_t BLOCK = 256; // one flash write per 256 frames (~4 h of base traffic)
    uint32_t next = 0, reserved = 0;
    void begin(uint32_t stored) { next = reserved = stored; }
    // Next counter. If saveValue is set, write it to flash BEFORE sending.
    uint32_t take(bool &mustSave, uint32_t &saveValue)
    {
        mustSave = next >= reserved;
        if (mustSave)
            saveValue = reserved = next + BLOCK;
        return next++;
    }
};

// Receiver: accepts only counters above the last accepted one.
// Saves to flash on every important frame (commands, alerts) and every SAVE_EVERY routine frame.
// shortcut: after a reboot, up to SAVE_EVERY recent routine frames (beacons) could be replayed once each;
// save every frame instead if that ever matters (costs flash wear).
struct RxGuard {
    static constexpr uint32_t SAVE_EVERY = 32;
    uint32_t last = 0, saved = 0;
    bool any = false;
    void begin(uint32_t stored, bool have)
    {
        last = saved = stored;
        any = have;
    }
    bool accept(uint32_t c, bool important, bool &mustSave)
    {
        mustSave = false;
        if (any && c <= last)
            return false;
        any = true;
        last = c;
        mustSave = important || c - saved >= SAVE_EVERY;
        if (mustSave)
            saved = c;
        return true;
    }
};

} // namespace collar_auth
