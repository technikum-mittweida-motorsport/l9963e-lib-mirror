# MISRA C:2012 deviations

Every suppression in `suppressions.txt` (or inline `// cppcheck-suppress misra-c2012-x.y`)
must have an entry here with a justification. Entries are reviewed in every merge request.

| Rule | Scope | Justification |
|---|---|---|
| 20.10 (`##` operator) | `L9963E_FIELD_GET/SET/VAL` in `l9963e_types.h` | Token pasting builds the `_MSK`/`_POS` names of generated register fields. The alternative (passing mask and position separately) doubles every call site and invites mismatched pairs. The macros are covered by `test_regs.c`. |
| 20.7 (macro parameter in parentheses) | `L9963E_FIELD_GET/SET/VAL` in `l9963e_types.h` | The flagged parameter `F` is only an operand of `##` (see 20.10). A token-pasting operand is not an expression and cannot be put in parentheses; MISRA C:2012 excludes it from 20.7, cppcheck 2.13 reports it anyway. All expression parameters (`v`, `x`) are parenthesised. |
| 2.5 (unused macro, advisory) | public headers `include/l9963e/*.h` | The headers are the library API. `l9963e_regs.h` is generated from the datasheet register map (`tools/regsgen/registers.yaml`) and defines `_MSK`/`_POS` for every field so applications can decode any register; the library itself uses only a part of them. The same holds for API helper macros in `l9963e_types.h`. Removing unused definitions would make the API depend on the library's own use. |
| 15.5 (single point of exit, advisory) | all of `src/` | Parameter and status checks return early (`if (st != L9963E_OK) { return st; }`). A single exit would need a status flag or deeper nesting in every function; both make the error paths harder to review. Every function still returns an `l9963e_status_t` on every path, and the unit tests cover the error returns. |
| 8.7 (internal linkage, advisory) | functions in `src/` | Functions reported as "used in one translation unit" are either public API (used by applications, not by `src/`) or internal functions declared in a header so the unit tests, simulator and reference-model tests can call them directly (frame codec, burst decoders, timing helpers). |
