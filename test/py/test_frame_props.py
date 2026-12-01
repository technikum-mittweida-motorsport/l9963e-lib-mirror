# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Property-based comparison of the C frame layer with the Python reference model."""
from __future__ import annotations

from hypothesis import given, settings
from hypothesis import strategies as st

import l9963e_ref as ref

u40 = st.integers(min_value=0, max_value=(1 << 40) - 1)
dev = st.integers(0, 31)
addr = st.integers(0, 0x7F)
data18 = st.integers(0, 0x3FFFF)


def buf(ffi, b: bytes):
    return ffi.new("uint8_t[5]", list(b))


@settings(max_examples=5000)
@given(u40)
def test_crc_equals_reference(clib, ffi, v):
    b = v.to_bytes(5, "big")
    assert clib.l9963e_crc6(buf(ffi, b)) == ref.crc6(v) == ref.crc6_st_algorithm(b)


@settings(max_examples=2000)
@given(st.integers(0, 1), st.integers(0, 1), dev, addr, st.integers(0, 3), data18)
def test_encode_equals_reference_and_roundtrips(clib, ffi, pa, rw, d, a, gsw, data):
    f = ffi.new("l9963e_frame_fields_t *", {"pa": pa, "rw_burst": rw, "dev": d, "addr": a, "gsw": gsw,
                                            "data": data})
    out = ffi.new("uint8_t[5]")
    clib.l9963e_frame_encode(f, out)
    expected = ref.encode(ref.Frame(pa, rw, d, a, gsw, data))
    assert bytes(out) == expected
    back = ffi.new("l9963e_frame_fields_t *")
    clib.l9963e_frame_decode(out, back)
    assert (back.pa, back.rw_burst, back.dev, back.addr, back.gsw, back.data) == (pa, rw, d, a, gsw, data)
    assert ref.decode(expected) == ref.Frame(pa, rw, d, a, gsw, data, expected[4] & 0x3F)


@given(dev, addr, data18)
def test_commands_equal_reference(clib, ffi, d, a, data):
    out = ffi.new("uint8_t[5]")
    clib.l9963e_frame_cmd_read(out, d, a)
    assert bytes(out) == ref.cmd_read(d, a)
    clib.l9963e_frame_cmd_write(out, d, a, data)
    assert bytes(out) == ref.cmd_write(d, a, data)


@settings(max_examples=3000)
@given(st.integers(1, 31), st.integers(0, 0x5C), data18, st.integers(0, 39), st.integers(1, 6))
def test_bursts_up_to_6_bits_always_detected(clib, ffi, d, a, data, start, length):
    """CRC6 detects every burst error of length <= 6 (and every single-bit error)."""
    good = ref.encode(ref.Frame(0, 0, d, a, 0, data))
    v = int.from_bytes(good, "big")
    length = min(length, 40 - start)
    # burst: first and last bit of the window flipped, inner bits arbitrary (here: all flipped)
    err = ((1 << length) - 1) << start
    bad = (v ^ err).to_bytes(5, "big")
    assert not clib.l9963e_frame_crc_ok(buf(ffi, bad))
    assert clib.l9963e_frame_check_answer(buf(ffi, bad), d, a, ffi.NULL, ffi.NULL) != 0


@given(st.integers(1, 31), st.integers(0, 0x5C), data18, st.integers(0, 3))
def test_valid_answers_accepted_with_data(clib, ffi, d, a, data, gsw):
    ans = ref.encode(ref.Frame(0, 0, d, a, gsw, data))
    out = ffi.new("uint32_t *")
    g = ffi.new("uint8_t *")
    st_ = clib.l9963e_frame_check_answer(buf(ffi, ans), d, a, out, g)
    assert st_ == (clib.L9963E_ERR_GSW if gsw & 2 else clib.L9963E_OK)
    assert out[0] == data and g[0] == gsw


@given(u40)
def test_random_garbage_never_accepted_for_wrong_echo(clib, ffi, v):
    """A random frame is accepted only if it is a well-formed answer for exactly this dev/addr."""
    b = v.to_bytes(5, "big")
    f = ref.decode(b)
    st_ = clib.l9963e_frame_check_answer(buf(ffi, b), 7, 0x21, ffi.NULL, ffi.NULL)
    ok = (ref.special_of(b) is None and ref.crc6(v) == f.crc and f.pa == 0 and f.rw_burst == 0 and f.dev == 7
          and f.addr == 0x21)
    assert (st_ in (clib.L9963E_OK, clib.L9963E_ERR_GSW)) == ok


@given(st.integers(1, 31), st.sampled_from(sorted(ref.BURST_FRAMES)), st.data())
def test_burst_index_validation(clib, ffi, d, cmd, data):
    n = ref.BURST_FRAMES[cmd]
    idx = data.draw(st.integers(0, n - 1))
    addr_field = cmd if idx == 0 else 0x60 | (idx + 1)
    fr = ref.encode(ref.Frame(0, 1, d, addr_field, 0, 0x155))
    assert clib.l9963e_frame_check_burst(buf(ffi, fr), d, cmd, idx, ffi.NULL, ffi.NULL) == clib.L9963E_OK
    other = data.draw(st.integers(0, n - 1).filter(lambda k: k != idx))
    assert clib.l9963e_frame_check_burst(buf(ffi, fr), d, cmd, other, ffi.NULL, ffi.NULL) == clib.L9963E_ERR_BURST


def test_special_frames(clib, ffi):
    names = ["DEFAULT", "NOT_EXPECTED", "TIMEOUT", "BUSY", "CRC_ERROR"]
    for i, name in enumerate(names, start=1):
        b = ref.SPECIAL_FRAMES[name].to_bytes(5, "big")
        assert ref.crc6(ref.SPECIAL_FRAMES[name]) == b[4] & 0x3F, name
        assert clib.l9963e_frame_special(buf(ffi, b)) == i, name
