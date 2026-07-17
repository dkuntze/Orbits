#ifndef CONSTANTS_H
#define CONSTANTS_H

// Guarded so we don't clash with the M_PI / M_E / M_SQRT2 macros that
// <cmath> defines on macOS/Linux. M_TAU is non-standard, always defined here.
#ifndef M_TAU
#define M_TAU 6.283185307179586
#endif
#ifndef M_PI
#define M_PI 3.141592653589793
#endif
#ifndef M_E
#define M_E 2.718281828459045
#endif
#ifndef M_SQRT2
#define M_SQRT2 1.4142135623730951
#endif

#endif
