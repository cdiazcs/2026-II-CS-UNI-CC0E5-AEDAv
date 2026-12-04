/** @brief Seno y coseno en punto fijo (escala 1000) con la aproximación entera de Bhaskara I. @file fixed_trig.h @ingroup layouts */

#ifndef AEDAV_FIXED_TRIG_H
#define AEDAV_FIXED_TRIG_H

#include "../types.h"

namespace fixed_trig {

inline constexpr TXX Scale = 1000; // Escala de punto fijo: 1000 representa 1.

/** @brief Seno de pi*p/q (|p| <= q) escalado por Scale, aproximación de Bhaskara I (error < 0.2%). */
constexpr TXX sine(TXX p, TXX q) {
    const TXX sign = p < 0 ? -1 : 1;
    const TXX a = p * sign, b = q - a;
    return sign * Scale * 16 * a * b / (5 * q * q - 4 * a * b);
}

/** @brief Seno de la vuelta 2*pi*k/n para cualquier k entero, reducida antes a [-pi, pi]. */
constexpr TXX turnSine(TXX k, TXX n) {
    TXX p = (2 * k) % (2 * n);
    if (p < 0) p += 2 * n;
    return sine(p > n ? p - 2 * n : p, n);
}

/** @brief Coseno de la vuelta 2*pi*k/n como seno desfasado un cuarto de vuelta. */
constexpr TXX turnCosine(TXX k, TXX n) { return turnSine(4 * k + n, 4 * n); }

}

#endif
