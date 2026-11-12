# Test strategy

The library has its own test suite, independent of any application. Rule: **everything that
can be tested in software is tested in software; every public function is additionally tested
on hardware.** Status per function: [test-matrix.md](test-matrix.md).

## Test types

| Type | Where | Tool | Runs |
|---|---|---|---|
| Unit tests | `test/unit/` | Unity (C99) | every push, host and target |
| Simulator scenarios | `test/sim/` | Unity + `sim/` chain model | every push |
| C++ wrapper | `test/cpp/` | Unity from C++11 (`-fno-exceptions -fno-rtti`) | every push |
| Reference model | `test/py/` | pytest + Hypothesis via cffi | every push |
| Fuzzing | `test/fuzz/` | libFuzzer (CI) / standalone driver (any compiler) | short every push, long nightly |
| Trace record & replay | `trace/`, `test/sim/test_trace.c`, `test/traces/` | recorder port (target) + replay port (host) | every push |
| Static analysis | – | cppcheck MISRA C:2012 addon | every push |
| Mutation testing | – | Mull | nightly |
| Big-endian build | – | PowerPC VLE GCC 4.9.4 (`make cross`) | developer PC |
| Hardware-in-the-loop | `test/hil/` | Unity tests against a real chain; built against the simulator on every push (`make hil-sim`) | per release / bench session |

## Independent reference model

`test/py/l9963e_ref` re-implements CRC, frames and the timing formula directly from the
datasheet with *different algorithms* (textbook polynomial division instead of a lookup table,
floating point instead of integer picoseconds). `test/py/gen_golden.py` turns it into
`test/unit/golden_vectors.h`, so the C unit tests check against the model, not against
themselves. The five special frames of DS Table 30 serve as datasheet-given CRC vectors.

## Running locally

```sh
make test                 # unit tests
make py                   # property-based comparison with the reference model
make fuzz FUZZ_RUNS=1000000
make coverage
make misra CPPCHECK=/path/to/cppcheck
```

## Hardware tests

Hardware tests reuse the Unity test cases with a real port (`test/hil/`). Where software alone
cannot prove an effect (balancing current, FAULT line, GPIO outputs, sleep/wake-up, waveforms),
a test prints the action to take and the expected observation and waits for a confirmation on
the serial console. Each HIL run records a trace for the replay tests.
