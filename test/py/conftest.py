# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""pytest fixtures: load the C library as a shared object through cffi (ABI mode).

`make shared` builds build/l9963e.dll (Windows) or build/libl9963e.so (Linux).
Override the path with the environment variable L9963E_LIB.
"""
from __future__ import annotations

import os
import pathlib
import sys

import pytest
from cffi import FFI

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))

CDEF = """
typedef enum { L9963E_OK = 0, L9963E_ERR_PARAM, L9963E_ERR_STATE, L9963E_ERR_PORT, L9963E_ERR_TIMEOUT,
               L9963E_ERR_CRC, L9963E_ERR_ECHO, L9963E_ERR_GSW, L9963E_ERR_READBACK, L9963E_ERR_BURST,
               L9963E_ERR_SPECIAL, L9963E_ERR_BUSY, L9963E_ERR_NOT_READY, L9963E_ERR_CONFIG,
               L9963E_ERR_UNSUPPORTED, L9963E_ERR_ACCESS, L9963E_STATUS_COUNT } l9963e_status_t;
typedef struct { bool pa; bool rw_burst; uint8_t dev; uint8_t addr; uint8_t gsw; uint32_t data; uint8_t crc; }
        l9963e_frame_fields_t;
uint8_t l9963e_crc6(const uint8_t frame[5]);
bool l9963e_frame_crc_ok(const uint8_t frame[5]);
void l9963e_frame_encode(const l9963e_frame_fields_t *f, uint8_t out[5]);
void l9963e_frame_decode(const uint8_t in[5], l9963e_frame_fields_t *f);
void l9963e_frame_cmd_read(uint8_t out[5], uint8_t dev, uint8_t addr);
void l9963e_frame_cmd_write(uint8_t out[5], uint8_t dev, uint8_t addr, uint32_t data);
int l9963e_frame_special(const uint8_t in[5]);
l9963e_status_t l9963e_frame_check_answer(const uint8_t in[5], uint8_t dev, uint8_t addr, uint32_t *data,
                                          uint8_t *gsw);
l9963e_status_t l9963e_frame_check_burst(const uint8_t in[5], uint8_t dev, uint8_t cmd, uint8_t index,
                                         uint32_t *data, uint8_t *gsw);
uint32_t l9963e_timing_inter_frame_min_ns(uint8_t n, int iso_freq, uint16_t len_cm, uint16_t eps_x100);
uint64_t l9963e_isqrt64(uint64_t x);
"""


def _lib_path() -> pathlib.Path:
    env = os.environ.get("L9963E_LIB")
    if env:
        return pathlib.Path(env)
    name = "l9963e.dll" if sys.platform == "win32" else "libl9963e.so"
    return ROOT / "build" / name


_FFI = FFI()
_FFI.cdef(CDEF)


@pytest.fixture(scope="session")
def ffi():
    return _FFI


@pytest.fixture(scope="session")
def clib(ffi):
    path = _lib_path()
    if not path.exists():
        pytest.fail(f"shared library {path} missing - run 'make shared' first")
    return ffi.dlopen(str(path))
