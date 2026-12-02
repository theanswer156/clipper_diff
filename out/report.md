# diff() vs diff_clipped() with ApplySafetyOffset::Yes

Clipper2 2.0.1, linked from `deps/clipper2`.

All numbers are in Slic3r scaled units: 1 unit = 1 nm, 1 unit^2 = 1e-12 mm^2.

| case | regime | cause | clip paths (before -> after filter) | safety=No area / width | safety=Yes area / width | offset-first area / width |
|---|---|---|---|---|---|---|
| case_00_minimal | mm-scale (hand-minimized) | chord-self-intersect | 2 -> 2 | 0 / 0 | 372650 / 1002.43 | 0 / 0 |
| case_01 | mm-scale | group-offset-switch | 2 -> 2 | 0 / 0 | 1.96042e+11 / 93629.5 | 0 / 0 |
| case_02 | mm-scale | other | 1 -> 1 | 0 / 0 | 327216 / 82920.8 | 0 / 0 |
| case_03 | layer | other | 16 -> 3 | 0 / 0 | 83597.5 / 3753.22 | 0 / 0 |
| case_04 | self-intersecting | group-offset-switch | 3 -> 2 | 0 / 0 | 1.68806e+06 / 628.899 | 0 / 0 |
| case_05 | self-intersecting | orientation-flip | 1 -> 1 | 0 / 0 | 1.44399e+06 / 582.589 | 0 / 0 |
| case_06 | random | group-offset-switch | 4 -> 3 | 0 / 0 | 91284.5 / 113.726 | 0 / 0 |

`offset-first` is what diff_clipped returns once the safety offset is applied to the whole clip before the bbox filter; it agrees with diff(..., Yes) up to Clipper2 rounding.
