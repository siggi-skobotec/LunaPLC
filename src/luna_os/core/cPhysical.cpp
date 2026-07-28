/*
 * cPhysical.cpp
 *
 *  Created on: 06.07.2026
 *      Author: skoda
 */

#include "cPhysical.hpp"

void nsLunaRTOS::nsPhysical::cPhysical::AssignMultiply(const cPhysical& a, const cPhysical& b) noexcept
{
    const int64_t rawMantissa = static_cast<int64_t>(a.m_mantissa) * static_cast<int64_t>(b.m_mantissa);
    const int32_t rawExponent = static_cast<int32_t>(a.m_exponent) + static_cast<int32_t>(b.m_exponent);

    const uint64_t combinedPpm = CombinedRelativeErrorPpm(a, b);
    const uint64_t rawError    = AbsoluteErrorFromRelativePpm(rawMantissa, combinedPpm);

    AssignNormalized(rawMantissa, rawError, rawExponent);
}


void nsLunaRTOS::nsPhysical::cPhysical::AssignDivide(const cPhysical& a, const cPhysical& b) noexcept
{
    if (b.m_mantissa == 0)
    {
        // Division durch einen Null-wertigen Container ist ein
        // Logikfehler, den das Compiler-Frontend ausschließen muss.
        // Defensiv: Ergebnis auf 0 mit maximalem Fehler setzen statt
        // undefiniertem Verhalten. Ggf. hier stattdessen den
        // LunaRTOS-Faulthandler aufrufen.
        AssignNormalized(0, 0, static_cast<int32_t>(a.m_exponent) - static_cast<int32_t>(b.m_exponent));
        return;
    }

    // Zähler vor der Integer-Division hochskalieren, damit der
    // Quotient genug signifikante Stellen behält; AssignNormalized()
    // rundet den Überschuss danach wieder weg.
    constexpr int32_t kExtraDigits = 9;
    constexpr int64_t kScale       = 1'000'000'000LL; // 10^kExtraDigits

    const int64_t scaledNumerator = static_cast<int64_t>(a.m_mantissa) * kScale;
    const int64_t rawMantissa     = RoundedDiv(scaledNumerator, static_cast<int64_t>(b.m_mantissa));
    const int32_t rawExponent     = static_cast<int32_t>(a.m_exponent) - static_cast<int32_t>(b.m_exponent) - kExtraDigits;

    const uint64_t combinedPpm = CombinedRelativeErrorPpm(a, b);
    const uint64_t rawError    = AbsoluteErrorFromRelativePpm(rawMantissa, combinedPpm);

    AssignNormalized(rawMantissa, rawError, rawExponent);
}


void nsLunaRTOS::nsPhysical::cPhysical::AssignAddSub(const cPhysical& a, const cPhysical& b, bool negateB) noexcept
{
    // Auf den FEINEREN (numerisch kleineren) der beiden Exponenten
    // ausrichten - dabei geht keine signifikante Stelle verloren,
    // da wir nur hochskalieren (multiplizieren), nie runden müssen.
    const int32_t commonExp = (a.m_exponent < b.m_exponent) ? a.m_exponent : b.m_exponent;

    const int64_t aMant = ScaleUpTo(a.m_mantissa, a.m_exponent, commonExp);
    int64_t       bMant = ScaleUpTo(b.m_mantissa, b.m_exponent, commonExp);
    if (negateB) bMant = -bMant;

    const int64_t rawMantissa = aMant + bMant;

    const int64_t aErr = ScaleUpTo(static_cast<int64_t>(a.m_error), a.m_exponent, commonExp);
    const int64_t bErr = ScaleUpTo(static_cast<int64_t>(b.m_error), b.m_exponent, commonExp);
    const uint64_t rawError = IntegerSqrt(static_cast<uint64_t>(aErr) * static_cast<uint64_t>(aErr) +
                                           static_cast<uint64_t>(bErr) * static_cast<uint64_t>(bErr));

    AssignNormalized(rawMantissa, rawError, commonExp);
}


uint64_t nsLunaRTOS::nsPhysical::cPhysical::CombinedRelativeErrorPpm(const cPhysical& a, const cPhysical& b) noexcept
{
    const uint64_t relA = RelativeErrorPpm(a.m_mantissa, a.m_error);
    const uint64_t relB = RelativeErrorPpm(b.m_mantissa, b.m_error);
    return IntegerSqrt(relA * relA + relB * relB);
}


uint64_t nsLunaRTOS::nsPhysical::cPhysical::RelativeErrorPpm(int32_t mantissa, uint8_t error) noexcept
{
    if (mantissa == 0)
        return kMaxRelativeErrorPpm; // relativer Fehler undefiniert -> Garbage-Marker
    const uint64_t absMantissa = (mantissa < 0)
        ? static_cast<uint64_t>(-static_cast<int64_t>(mantissa))
        : static_cast<uint64_t>(mantissa);
    const uint64_t ppm = (static_cast<uint64_t>(error) * 1'000'000ULL) / absMantissa;
    return (ppm > kMaxRelativeErrorPpm) ? kMaxRelativeErrorPpm : ppm;
}


uint64_t nsLunaRTOS::nsPhysical::cPhysical::AbsoluteErrorFromRelativePpm(int64_t rawMantissa, uint64_t ppm) noexcept
{
    const uint64_t absMantissa = (rawMantissa < 0)
        ? static_cast<uint64_t>(-rawMantissa)
        : static_cast<uint64_t>(rawMantissa);
    return (absMantissa * ppm + 500'000ULL) / 1'000'000ULL; // gerundet
}


int64_t nsLunaRTOS::nsPhysical::cPhysical::ScaleUpTo(int64_t value, int32_t fromExp, int32_t toExp) noexcept
{
    int32_t steps = fromExp - toExp;
    while (steps-- > 0) value *= 10;
    return value;
}


int64_t nsLunaRTOS::nsPhysical::cPhysical::RoundedDivBy10(int64_t value) noexcept
{
    const bool neg = value < 0;
    uint64_t v = neg ? static_cast<uint64_t>(-value) : static_cast<uint64_t>(value);
    uint64_t result = (v + 5ULL) / 10ULL;
    return neg ? -static_cast<int64_t>(result) : static_cast<int64_t>(result);
}


int64_t nsLunaRTOS::nsPhysical::cPhysical::RoundedDiv(int64_t numerator, int64_t denominator) noexcept
{
    const bool negResult = (numerator < 0) != (denominator < 0);
    uint64_t n = numerator   < 0 ? static_cast<uint64_t>(-numerator)   : static_cast<uint64_t>(numerator);
    uint64_t d = denominator < 0 ? static_cast<uint64_t>(-denominator) : static_cast<uint64_t>(denominator);
    uint64_t q = (n + d / 2ULL) / d;
    return negResult ? -static_cast<int64_t>(q) : static_cast<int64_t>(q);
}


uint64_t nsLunaRTOS::nsPhysical::cPhysical::IntegerSqrt(uint64_t x) noexcept
{
    uint64_t res = 0;
    uint64_t bit = 1ULL << 62; // höchste Potenz von 4 <= max uint64
    while (bit > x) bit >>= 2;
    while (bit != 0)
    {
        if (x >= res + bit)
        {
            x   -= res + bit;
            res  = (res >> 1) + bit;
        }
        else
        {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}


void nsLunaRTOS::nsPhysical::cPhysical::AssignNormalized(int64_t rawMantissa, uint64_t rawError, int32_t rawExponent) noexcept
{
    while (rawMantissa > kMantissaMax || rawMantissa < kMantissaMin)
    {
        rawMantissa = RoundedDivBy10(rawMantissa);
        rawError    = static_cast<uint64_t>(RoundedDivBy10(static_cast<int64_t>(rawError)));
        ++rawExponent;
    }

    while (rawError > 99)
    {
        rawMantissa = RoundedDivBy10(rawMantissa);
        rawError    = static_cast<uint64_t>(RoundedDivBy10(static_cast<int64_t>(rawError)));
        ++rawExponent;
    }

    // Defensiv: sollte bei einem vom Compiler validierten Programm
    // nie eintreten. Hier ggf. LunaFault()/assert() einhängen.
    if (rawExponent > kExponentMax) rawExponent = kExponentMax;
    if (rawExponent < kExponentMin) rawExponent = kExponentMin;

    m_mantissa = static_cast<int32_t>(rawMantissa);
    m_error    = static_cast<uint8_t>(rawError);
    m_exponent = static_cast<int8_t>(rawExponent);
}





