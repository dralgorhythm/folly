# Kinds of warning the code is clear of: each is an error, so a new one can't hide in a build's output. Only kinds the compiler sees in the source
# itself: one that hangs on the optimiser (maybe-uninitialized, format-truncation) comes and goes with the compiler's version.
set(DBOY_CLEARED parentheses type-limits sign-compare unused-variable unused-but-set-variable misleading-indentation unknown-pragmas
    unused-result)
list(TRANSFORM DBOY_CLEARED PREPEND -Werror=)
# Off, as both say what we mean: a field left out of a braced list is zero, and a name is cut to fit its array (cleared before).
list(APPEND DBOY_CLEARED -Wno-missing-field-initializers -Wno-stringop-truncation)
