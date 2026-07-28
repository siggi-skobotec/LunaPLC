/*
 * cPhysical.hpp
 *
 *  Created on: 06.07.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CORE_CPHYSICAL_HPP_
#define LUNA_OS_CORE_CPHYSICAL_HPP_

#include "cPhysical_Unit.hpp"

namespace nsLunaRTOS::nsPhysical
{

	class cPhysical
	{
	public:
	    static constexpr int32_t kMantissaMax = INT32_MAX;
	    static constexpr int32_t kMantissaMin = INT32_MIN;
	    static constexpr int8_t  kExponentMax = INT8_MAX;
	    static constexpr int8_t  kExponentMin = INT8_MIN;
	
	    // Deckelt die kombinierte relative Unsicherheit (ppm) nach oben, damit
	    // die Summe der Quadrate in CombinedRelativeErrorPpm() sicher in
	    // uint64_t passt - auch im pathologischen Fall mantissa==0.
	    static constexpr uint32_t kMaxRelativeErrorPpm = 1'000'000'000U; // = 1000x, "ungültig/Garbage"-Marker
	
	    constexpr cPhysical() noexcept
	        : m_mantissa(0), m_error(0), m_exponent(0), m_unit(eUnit::Undefined)
	    {}
	
	    // Einheit wird hier EINMALIG festgelegt.
	    constexpr cPhysical(int32_t mantissa, uint8_t error, int8_t exponent, eUnit unit) noexcept
	        : m_mantissa(mantissa), m_error(error), m_exponent(exponent), m_unit(unit)
	    {}
	
	    cPhysical(const cPhysical&) noexcept = default; // voller Copy inkl. Einheit - nur zur Erstinitialisierung nutzen
	
	    // Rein numerische Zuweisung: rührt m_unit bewusst NICHT an.
	    cPhysical& operator=(const cPhysical& rhs) noexcept
	    {
	        m_mantissa = rhs.m_mantissa;
	        m_error    = rhs.m_error;
	        m_exponent = rhs.m_exponent;
	        return *this;
	    }
	
	    constexpr int32_t Mantissa() const noexcept { return m_mantissa; }
	    constexpr uint8_t Error()    const noexcept { return m_error; }
	    constexpr int8_t  Exponent() const noexcept { return m_exponent; }
	    constexpr eUnit   Unit()     const noexcept { return m_unit; }
	
	    // ---- Fabrikfunktionen ----
	
	    // Exakte Konstante / Umrechnungsfaktor / Literal: Fehler = 0.
	    // (Zur Repräsentierbarkeits-Grenze bei extremen Wert/Fehler-
	    //  Verhältnissen siehe Begleittext.)
	    static constexpr cPhysical FromConstant(int32_t value, eUnit unit) noexcept
	    {
	        return cPhysical(value, 0, 0, unit);
	    }
	
	    static cPhysical FromMeasurement(int32_t value, uint8_t error, int8_t exponent, eUnit unit) noexcept
	    {
	        cPhysical result(0, 0, 0, unit);
	        result.AssignNormalized(static_cast<int64_t>(value),
	                                 static_cast<uint64_t>(error),
	                                 static_cast<int32_t>(exponent));
	        return result;
	    }
	
	    // ---- Arithmetik: *this = a (op) b -----------------------------
	    // Die Einheit von *this bleibt unverändert (siehe Klassenvertrag
	    // oben) - der aufrufende, compilergenerierte Code hat *this bereits
	    // in einem Container mit der korrekt deklarierten Ergebniseinheit
	    // abgelegt.
	
	    void AssignMultiply(const cPhysical& a, const cPhysical& b) noexcept;
	
	    void AssignDivide(const cPhysical& a, const cPhysical& b) noexcept;
	
	    void AssignAdd(const cPhysical& a, const cPhysical& b) noexcept
	    {
	        AssignAddSub(a, b, /*negateB=*/false);
	    }
	
	    void AssignSubtract(const cPhysical& a, const cPhysical& b) noexcept
	    {
	        AssignAddSub(a, b, /*negateB=*/true);
	    }
	
	    // Bequemlichkeits-Operatoren für Ausdrücke. Sie liefern ein
	    // TEMPORÄRES Objekt mit Unit==Undefined zurück; die Zuweisung eines
	    // solchen Temporären in einen bereits korrekt typisierten Container
	    // ist unproblematisch, da operator= niemals m_unit anfasst.
	    friend cPhysical operator*(const cPhysical& a, const cPhysical& b) noexcept
	    { cPhysical r; r.AssignMultiply(a, b); return r; }
	    friend cPhysical operator/(const cPhysical& a, const cPhysical& b) noexcept
	    { cPhysical r; r.AssignDivide(a, b); return r; }
	    friend cPhysical operator+(const cPhysical& a, const cPhysical& b) noexcept
	    { cPhysical r; r.AssignAdd(a, b); return r; }
	    friend cPhysical operator-(const cPhysical& a, const cPhysical& b) noexcept
	    { cPhysical r; r.AssignSubtract(a, b); return r; }
	
	private:
	    int32_t m_mantissa;
	    uint8_t m_error;
	    int8_t  m_exponent;
	    eUnit   m_unit;     // 16 Bit, reine Metadaten, einmalig gesetzt
	
	    // ---------------- interne Hilfsfunktionen ----------------
	
	    void AssignAddSub(const cPhysical& a, const cPhysical& b, bool negateB) noexcept;
	
	    // Kombinationsregel (Δa/a)^2 + (Δb/b)^2 - identisch für * und /.
	    static uint64_t CombinedRelativeErrorPpm(const cPhysical& a, const cPhysical& b) noexcept;
	
	    static uint64_t RelativeErrorPpm(int32_t mantissa, uint8_t error) noexcept;
	
	    static uint64_t AbsoluteErrorFromRelativePpm(int64_t rawMantissa, uint64_t ppm) noexcept;
	
	    // Skaliert einen Wert von fromExp auf ein GLEICH FEINES ODER
	    // FEINERES toExp (toExp <= fromExp) - reine Multiplikation, exakt,
	    // kein Rundungsverlust. Wird nur in diese Richtung benutzt (siehe
	    // AssignAddSub: commonExp ist immer das Minimum).
	    static int64_t ScaleUpTo(int64_t value, int32_t fromExp, int32_t toExp) noexcept;
	
	    static int64_t RoundedDivBy10(int64_t value) noexcept;
	
	    static int64_t RoundedDiv(int64_t numerator, int64_t denominator) noexcept;
	
	    static uint64_t IntegerSqrt(uint64_t x) noexcept;
	
	    // Kernstück: iteratives "grober machen", bis (a) die Mantisse in
	    // int32 passt und (b) der Fehler <= 99 ist (2 signifikante Stellen).
	    // Deckt den 95->100-Übertrag automatisch mit ab, ohne Sonderfall.
	    // Schleifenbound: durch int8-Exponentenbreite hart beschränkt (siehe
	    // Begleittext) - für WCET unproblematisch.
	    void AssignNormalized(int64_t rawMantissa, uint64_t rawError, int32_t rawExponent) noexcept;
	
	};

	static_assert(sizeof(cPhysical) == 8, "cPhysical soll ohne Padding 8 Byte belegen");

} // namespace luna::physical


#endif /* LUNA_OS_CORE_CPHYSICAL_HPP_ */
