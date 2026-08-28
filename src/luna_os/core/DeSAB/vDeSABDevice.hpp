// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file vDeSABDevice.hpp
 * @brief Minimal transport-independent contract for a domain attachment.
 */

#include "cPackage.hpp"

#include <cstdint>


namespace nsDeSAB
{

class vDeSABDevice;


/**
 * @brief Physical class of the concrete MCU interface behind a Device.
 *
 * Together with hardwareInstance(), this preserves canonical identities such
 * as UART7 without storing a redundant string such as "uart7". A formatter
 * can reconstruct that diagnostic representation when needed.
 */
enum class ecDeSABDeviceType : uint8_t
{
    uart = 0,
    can,
    ethernet,
    rs485,
    other,
};


/** Immediate outcome of offering one package to a Device. */
enum class ecDeSABDeviceSubmitResult : uint8_t
{
    accepted = 0,
    busy,
    rejected,
};


/**
 * @brief Final physical transmission outcome reported by a Device.
 *
 * ACK/NACK and retry are deliberately absent: those are DeSAB Router
 * transaction semantics and must not leak into a medium-specific Device.
 */
enum class ecDeSABDeviceTransmitOutcome : uint8_t
{
    transmitted = 0,
    failed,
};


/**
 * @brief Completion sink used by a Device after accepting a TX package.
 *
 * The callback is serialized in the DeSAB execution context and must not be
 * issued before submit() returns. completion_context is borrowed unchanged;
 * its lifetime is guaranteed by the Router until this final callback.
 */
class vDeSABDeviceEvents
{
public:
    virtual ~vDeSABDeviceEvents() = default;

    virtual void onDeSABDeviceTransmitFinished(
        vDeSABDevice& device,
        cPackage& packet,
        const void* completion_context,
        ecDeSABDeviceTransmitOutcome outcome) noexcept = 0;
};


/**
 * @class vDeSABDevice
 * @brief One concrete physical attachment usable by one DeSAB Router.
 *
 * A Device abstracts transport behavior but does not own the App's UART, CAN
 * or other physical hardware abstraction. This base also does not prescribe
 * who owns a concrete Luna runtime Device: the Router always stores a
 * non-owning reference, allowing a later Luna Device factory/registry to own
 * concrete wrappers over App-owned hardware.
 *
 * The physical instance number is canonical. UART7 remains instance 7; a
 * Device must not cosmetically renumber it to UART0 merely because it is the
 * first interface attached to a Router.
 */
class vDeSABDevice
{
public:
    vDeSABDevice(
        ecDeSABDeviceType type,
        uint16_t hardware_instance) noexcept
        : type_(type),
          hardware_instance_(hardware_instance)
    {
    }

    virtual ~vDeSABDevice() = default;

    vDeSABDevice(const vDeSABDevice&) = delete;
    vDeSABDevice& operator=(const vDeSABDevice&) = delete;
    vDeSABDevice(vDeSABDevice&&) = delete;
    vDeSABDevice& operator=(vDeSABDevice&&) = delete;

    [[nodiscard]]
    ecDeSABDeviceType type() const noexcept
    {
        return type_;
    }

    [[nodiscard]]
    uint16_t hardwareInstance() const noexcept
    {
        return hardware_instance_;
    }

    /**
     * @brief Try to borrow a fully addressed package for physical sending.
     *
     * Only accepted transfers temporary access to the Device. The Device must
     * report exactly one final callback and cease using the package before the
     * callback returns. busy/rejected retain no pointer or context.
     *
     * Transport-native framing belongs to the Device. DeSAB serialization and
     * integrity remain governed by cPackage/Router semantics; a Device may use
     * cPackage::serialize() but must not invent a second packet format, hash or
     * CRC policy. The Device must not interpret application payload semantics.
     */
    virtual ecDeSABDeviceSubmitResult submit(
        cPackage& packet,
        vDeSABDeviceEvents& events,
        const void* completion_context) noexcept = 0;

private:
    /** Immutable medium class used to derive stable diagnostics. */
    const ecDeSABDeviceType type_;

    /** Immutable physical MCU/peripheral number; never a Router-local alias. */
    const uint16_t hardware_instance_;
};

} // namespace nsDeSAB
