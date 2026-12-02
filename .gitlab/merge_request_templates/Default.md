## What and why

<!-- One or two sentences. Link the issue: Closes #... -->

## How it was tested

- [ ] `make ci` passes
- [ ] `make all SANITIZE=1` passes
- [ ] new / changed public functions have tests and a line in `docs/test-matrix.md`
- [ ] registers changed only via `tools/regsgen/registers.yaml` + `make gen`
- [ ] tested on hardware: <!-- setup and result, or "software only" -->

## Safety-relevant?

<!-- Measurement, limits, balancing, diagnostics, fault line, timing: describe the bench evidence
     or write "software-tested only". -->

## Checklist

- [ ] commits are signed off (`git commit -s`, Developer Certificate of Origin)
- [ ] new files have the SPDX lines, existing copyright lines kept
- [ ] docs updated (README / docs/) where behaviour changed
