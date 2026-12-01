/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Fuzz harness for the frame layer.
 *
 * Builds two ways:
 *  - libFuzzer (CI, clang):  clang -fsanitize=fuzzer,address,undefined ... fuzz_frame.c
 *  - standalone (any C99 compiler, -DL9963E_FUZZ_STANDALONE): pseudo-random inputs + replay of
 *    corpus files given on the command line. Used locally and on Windows/MinGW.
 *
 * Invariants checked for every 5-byte window of the input:
 *  - no function crashes, reads out of bounds or loops (sanitizers / timeouts)
 *  - an accepted answer (OK or GSW) is a CRC-valid, non-special, non-burst MISO frame with the
 *    expected device/address feedback, and the reported data equals the decoded payload
 *  - an accepted burst frame carries exactly the expected frame index
 *  - encode(decode(x)) reproduces x for every CRC-valid frame
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "l9963e/l9963e_frame.h"

#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            fprintf(stderr, "invariant failed: %s (%s:%d)\n", #c, __FILE__, __LINE__); \
            abort();                                                          \
        }                                                                     \
    } while (0)

static void check_window(const uint8_t f[5], uint8_t dev, uint8_t addr, uint8_t cmd, uint8_t idx)
{
    l9963e_frame_fields_t x;
    uint32_t data = 0xFFFFFFFFu;
    uint8_t gsw = 0xFFu;
    l9963e_status_t st;
    const bool crc_ok = l9963e_frame_crc_ok(f);
    const l9963e_special_t sp = l9963e_frame_special(f);

    l9963e_frame_decode(f, &x);
    CHECK(x.dev <= 31u && x.addr <= 0x7Fu && x.gsw <= 3u && x.data <= 0x3FFFFu && x.crc <= 0x3Fu);

    st = l9963e_frame_check_answer(f, dev, addr, &data, &gsw);
    if ((st == L9963E_OK) || (st == L9963E_ERR_GSW)) {
        CHECK(crc_ok && (sp == L9963E_SPECIAL_NONE) && !x.pa && !x.rw_burst);
        CHECK((x.dev == dev) && (x.addr == addr) && (data == x.data) && (gsw == x.gsw));
        CHECK((st == L9963E_ERR_GSW) == ((x.gsw & L9963E_GSW_FAULT) != 0u));
    }
    if (sp != L9963E_SPECIAL_NONE) {
        CHECK(st == L9963E_ERR_SPECIAL);
    } else if (!crc_ok) {
        CHECK(st == L9963E_ERR_CRC);
    }

    st = l9963e_frame_check_burst(f, dev, cmd, idx, NULL, NULL);
    if ((st == L9963E_OK) || (st == L9963E_ERR_GSW)) {
        const uint8_t expect = (idx == 0u) ? cmd : (uint8_t)(0x60u | (idx + 1u));
        CHECK(crc_ok && x.rw_burst && !x.pa && (x.dev == dev) && (x.addr == expect));
    }
    st = l9963e_frame_check_broadcast_echo(f, addr, x.data);
    if (st == L9963E_OK) {
        CHECK(crc_ok && x.pa && x.rw_burst && (x.dev == 0u) && (x.addr == addr));
    }
    if (crc_ok) {
        uint8_t again[5];
        l9963e_frame_encode(&x, again);
        CHECK(memcmp(again, f, 5) == 0);
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    size_t i;
    if (size < 9u) {
        return 0;
    }
    /* first 4 bytes choose the expectation, the rest is MISO traffic */
    {
        const uint8_t dev = (uint8_t)(data[0] & 0x1Fu);
        const uint8_t addr = (uint8_t)(data[1] & 0x7Fu);
        const uint8_t cmds[3] = { 0x78u, 0x7Au, 0x7Bu };
        const uint8_t cmd = cmds[data[2] % 3u];
        const uint8_t idx = (uint8_t)(data[3] % l9963e_burst_frame_count(cmd));
        for (i = 4u; (i + 5u) <= size; i++) {
            check_window(&data[i], dev, addr, cmd, idx);
        }
    }
    return 0;
}

#ifdef L9963E_FUZZ_STANDALONE
static uint64_t s_rng = 0x9963E1234567uLL;
static uint8_t rnd8(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 7;
    s_rng ^= s_rng << 17;
    return (uint8_t)(s_rng >> 24);
}

int main(int argc, char **argv)
{
    unsigned long iters = 200000ul;
    unsigned long n;
    int a;
    uint8_t buf[64];

    for (a = 1; a < argc; a++) {
        if (strncmp(argv[a], "-runs=", 6) == 0) {
            iters = strtoul(argv[a] + 6, NULL, 10);
        } else {
            FILE *fp = fopen(argv[a], "rb");
            if (fp != NULL) {
                const size_t len = fread(buf, 1, sizeof(buf), fp);
                fclose(fp);
                (void)LLVMFuzzerTestOneInput(buf, len);
            }
        }
    }
    for (n = 0; n < iters; n++) {
        size_t len = 9u + (size_t)(rnd8() % 40u);
        size_t k;
        for (k = 0; k < len; k++) {
            buf[k] = rnd8();
        }
        /* every 4th input: make the payload a structurally valid frame so deep paths are reached */
        if ((n & 3u) == 0u) {
            l9963e_frame_fields_t x;
            x.pa = (rnd8() & 1u) != 0u;
            x.rw_burst = (rnd8() & 1u) != 0u;
            x.dev = (rnd8() & 1u) ? (uint8_t)(buf[0] & 0x1Fu) : (uint8_t)(rnd8() & 0x1Fu);
            x.addr = (rnd8() & 1u) ? (uint8_t)(buf[1] & 0x7Fu) : (uint8_t)(rnd8() & 0x7Fu);
            x.gsw = (uint8_t)(rnd8() & 3u);
            x.data = ((uint32_t)rnd8() << 10) | rnd8();
            x.crc = 0u;
            l9963e_frame_encode(&x, &buf[4]);
        }
        (void)LLVMFuzzerTestOneInput(buf, len);
    }
    printf("fuzz_frame: %lu random inputs OK\n", iters);
    return 0;
}
#endif
