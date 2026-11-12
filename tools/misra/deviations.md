# MISRA C:2012 deviations

Every suppression in `suppressions.txt` (or inline `// cppcheck-suppress misra-c2012-x.y`)
must have an entry here with a justification. Entries are reviewed in every merge request.

| Rule | Scope | Justification |
|---|---|---|
| 20.10 (`##` operator) | `L9963E_FIELD_GET/SET/VAL` in `l9963e_types.h` | Token pasting builds the `_MSK`/`_POS` names of generated register fields. The alternative (passing mask and position separately) doubles every call site and invites mismatched pairs. The macros are covered by `test_regs.c`. |
