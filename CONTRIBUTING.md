# Contributing to l9963e-lib

Thanks for helping. This library drives a battery monitor in a high-voltage accumulator, so
we are picky about tests and evidence, and friendly about everything else.

## Ways to help

- **Report a bug**: open an issue with the *Bug* template. Chip revision, MCU, port, chain
  length, isoSPI speed and a trace or log help most.
- **Report hardware results**: ran the HIL tests (`test/hil/`) on your own chain? Open an
  issue with the *Hardware report* template. Every row in
  [docs/test-matrix.md](docs/test-matrix.md) that gets confirmed on a second setup is worth a lot.
- **Datasheet questions / errata**: found a place where the chip behaves differently from the
  datasheet? Open an issue; confirmed cases go to [docs/errata.md](docs/errata.md).
- **Code**: fixes, new ports (`examples/`), tests, documentation. For larger changes open an
  issue first so we can agree on the design before you write it.

## Merge requests

1. Fork the project and branch off `main` (`fix/...`, `feat/...`, `docs/...`).
2. Keep one topic per merge request.
3. Run the checks below; the CI runs them again on every push.
4. Open the merge request with the template and fill in what you tested and how.

### Checks

```sh
make ci                   # generated files up to date, unit + sim + C++ tests, Python model, MISRA
make all SANITIZE=1       # unit tests with ASan/UBSan
make fuzz SANITIZE=1      # short fuzzing run
```

Details and the test strategy: [docs/testing.md](docs/testing.md). `make cross` (big-endian
PowerPC) needs the ST SPC5 toolchain; if you don't have it, say so in the merge request and we
run it.

### Rules for the code

- **C99**, no compiler extensions, no dynamic memory, no C bit-fields (the library must stay
  endian-independent). The C++ wrapper stays header-only C++11 without exceptions and RTTI.
- **MISRA C:2012**: new deviations only with a reason in
  [tools/misra/deviations.md](tools/misra/deviations.md).
- **Every public function returns `l9963e_status_t`** and gets tests: a unit or simulator test
  in `test/`, a line in [docs/test-matrix.md](docs/test-matrix.md), and a HIL test in
  `test/hil/` if hardware can show something software cannot.
- **Registers are generated**: change `tools/regsgen/registers.yaml`, then run `make gen`.
  Never edit `include/l9963e/l9963e_regs*.h` by hand (`make gen-check` fails if you do).
- **Datasheet references**: cite the section, table or equation (`DS 4.7.3.1`, `DS eq. 20`)
  in the code or the commit message wherever behaviour comes from the datasheet.
- **Safety-relevant changes** (measurement, limits, balancing, diagnostics, fault line,
  timing): describe the hardware evidence in the merge request, or mark it clearly as
  "software-tested only". We will not merge such a change into a release without a bench run.

### Commit messages

Conventional style: `type(scope): summary`, e.g. `fix(meas): ...`, `test(hil): ...`,
`docs: ...`. Types: `feat`, `fix`, `test`, `docs`, `build`, `refactor`, `chore`. English or
German, both are fine.

## License of contributions

The library is licensed under **GPL-3.0-or-later** (see [LICENSE](LICENSE) and
[LICENSE-TMM.md](LICENSE-TMM.md)). By submitting a contribution you agree that it is licensed
under the same terms ("inbound = outbound"), and you confirm that you have the right to do so,
as described in the [Developer Certificate of Origin](https://developercertificate.org/).
Sign your commits off to say so:

```sh
git commit -s
```

New source files carry the two SPDX lines at the top:

```c
/* SPDX-FileCopyrightText: 2026 Your Name */
/* SPDX-License-Identifier: GPL-3.0-or-later */
```

In files you change substantially, add your own `SPDX-FileCopyrightText` line below the
existing ones. Do not remove existing copyright lines (GPLv3 section 7b, see LICENSE-TMM.md).
Do not copy code from the ST AutoDevKit driver or other sources with an incompatible license.

## Conduct

Be kind, be precise, assume good intent. Critique code and measurements, not people.
Maintainers may close issues and merge requests that are not respectful.

## Contact

Issues and merge requests on
[gitlab.com/tm-motorsport/l9963e-lib](https://gitlab.com/tm-motorsport/l9963e-lib).
Maintainer: Moritz Kockert, Formula Student Team TMM (Technikum Mittweida Motorsport).
