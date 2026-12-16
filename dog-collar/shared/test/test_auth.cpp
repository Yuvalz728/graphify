// Host tests for collar_auth. Run: make (fetches meshtastic/Crypto once).
#include "../collar_auth.h"
#include <assert.h>
#include <stdio.h>
using namespace collar_auth;

int main()
{
    // RFC 4231 test case 2: proves the HMAC-SHA256 underneath is standard.
    {
        SHA256 h;
        const char *k = "Jefe", *d = "what do ya want for nothing?";
        uint8_t out[32];
        h.resetHMAC(k, 4);
        h.update(d, strlen(d));
        h.finalizeHMAC(k, 4, out, 32);
        const uint8_t want[4] = {0x5b, 0xdc, 0xc1, 0x46};
        assert(memcmp(out, want, 4) == 0);
    }
    uint8_t key[KEY_LEN], other[KEY_LEN];
    assert(parseKey("000102030405060708090a0b0c0d0e0f101112131415161718191A1B1C1D1E1F", key));
    assert(key[0] == 0 && key[31] == 0x1f);
    assert(!parseKey("00", other));
    uint8_t keep[KEY_LEN];
    memcpy(keep, key, KEY_LEN);
    assert(!parseKey("ff0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1eZZ", key));
    assert(memcmp(keep, key, KEY_LEN) == 0); // a failed parse leaves the key untouched
    static_assert(isHex("0aF9") && !isHex("0g"), "isHex");
    assert(!parseKey("zz0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", other));
    memcpy(other, key, KEY_LEN);
    other[5] ^= 1;

    uint8_t f[32] = {0x11, 7, 0x3c, 0x00}; // GPS_OFF-ish frame + 2 payload bytes
    size_t n = sign(key, 0xA1B2C3D4, f, 4, 42);
    assert(n == 4 + TRAILER_LEN);
    uint32_t c = 0;
    assert(verify(key, 0xA1B2C3D4, f, n, c) == 4 && c == 42);
    c = 7;
    assert(verify(other, 0xA1B2C3D4, f, n, c) == -1 && c == 7); // wrong key; counter untouched
    assert(verify(key, 0xA1B2C3D5, f, n, c) == -1);   // claimed from another node
    for (size_t i = 0; i < n; i++) {                   // any flipped bit is caught
        f[i] ^= 0x80;
        assert(verify(key, 0xA1B2C3D4, f, n, c) == -1);
        f[i] ^= 0x80;
    }
    assert(verify(key, 0xA1B2C3D4, f, 2 + TRAILER_LEN - 1, c) == -1); // too short

    // Sender: reservation survives a reboot without reusing a counter.
    TxCounter tx;
    bool save;
    uint32_t sv = 0, stored = 0;
    tx.begin(stored);
    uint32_t maxUsed = 0;
    for (int i = 0; i < 300; i++) {
        maxUsed = tx.take(save, sv);
        if (save)
            stored = sv;
    }
    assert(stored > maxUsed);
    TxCounter tx2;
    tx2.begin(stored); // reboot
    assert(tx2.take(save, sv) > maxUsed && save);

    // Receiver: replay and old counters rejected, saves sparsely.
    RxGuard rx;
    rx.begin(0, false);
    assert(rx.accept(5, false, save) && save == false);
    assert(!rx.accept(5, false, save)); // replay
    assert(!rx.accept(3, true, save));  // older
    assert(rx.accept(6, true, save) && save);
    assert(rx.accept(6 + RxGuard::SAVE_EVERY, false, save) && save);
    RxGuard rx2;
    rx2.begin(rx.saved, true); // reboot
    assert(!rx2.accept(6, true, save));
    puts("auth tests passed");
    return 0;
}
