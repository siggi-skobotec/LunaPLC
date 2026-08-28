#pragma once

/**
 * @file cvDeSABReceiveService.hpp
 * @brief Base contract for locally receiving Luna DeSAB services.
 */

#include "cPackage.hpp"

#include <cstdint>


namespace nsDeSAB
{

class cDeSABManager;


/**
 * @class cvDeSABReceiveService
 * @brief Virtual base for a Luna service registered on one local DeSAB port.
 *
 * The base class owns one cPackage receive buffer. The manager copies an
 * already validated, router-owned RX packet into that buffer before invoking
 * onDeSABReceiveRecall(). The router's packet is only borrowed during the
 * manager call and may be reused immediately after that call returns.
 *
 * The default buffer has two states:
 *
 *     available -> reserved/waiting_for_processing -> available
 *
 * A service releases it with releaseDefaultReceiveBuffer() only after its
 * deferred processing no longer needs the packet. Until then another packet
 * for the same service is rejected with the manager-level BUFFER_OVERFLOW
 * result. That result describes exhaustion at the local Luna service boundary,
 * not a transport queue or router packet-pool overflow.
 *
 * A specialized service may override tryReserveReceiveBuffer() and provide a
 * bounded multi-buffer implementation. Such storage remains entirely owned by
 * the service. The manager never allocates or frees service buffers.
 *
 * Registration does not transfer ownership. A registered service must outlive
 * the manager or, at minimum, all calls through that manager. The current API
 * intentionally has no runtime unregister operation because services are
 * expected to be installed during setup and remain present during operation.
 *
 * Concurrency contract: registration, receive enable changes, buffer release
 * and manager delivery must be serialized by the Luna/DeSAB execution context.
 * This class performs no locking and is not an ISR API.
 */
class cvDeSABReceiveService
{
public:
    cvDeSABReceiveService() noexcept = default;
    virtual ~cvDeSABReceiveService() = default;

    cvDeSABReceiveService(const cvDeSABReceiveService&) = delete;
    cvDeSABReceiveService& operator=(const cvDeSABReceiveService&) = delete;
    cvDeSABReceiveService(cvDeSABReceiveService&&) = delete;
    cvDeSABReceiveService& operator=(cvDeSABReceiveService&&) = delete;

    /**
     * @brief Enable or disable admission of new local packets.
     *
     * Disabling reception does not invalidate a packet already accepted into a
     * service buffer. A disabled service remains registered, but the manager
     * returns FIREWALL_REJECTED for subsequent packets addressed to its port.
     */
    void setReceiveEnabled(bool enabled) noexcept
    {
        receive_enabled_ = enabled;
    }

    [[nodiscard]]
    bool isReceiveEnabled() const noexcept
    {
        return receive_enabled_;
    }

    /**
     * @brief Return true after successful registration with a manager.
     */
    [[nodiscard]]
    bool isRegistered() const noexcept
    {
        return manager_ != nullptr;
    }

    /**
     * @brief Return the registered local port, or zero before registration.
     */
    [[nodiscard]]
    uint16_t registeredPort() const noexcept
    {
        return registered_port_;
    }

protected:
    /**
     * @brief Called after a validated packet was copied into @p accepted_buffer.
     *
     * This callback is a recall/daemon trigger, not the packet-processing
     * routine. It must remain bounded and non-blocking. Typical implementations
     * set a flag, signal an existing task or enqueue the supplied buffer pointer
     * into a bounded service-owned queue. Payload parsing and business logic run
     * later in the service's normal processing context.
     *
     * The buffer is owned by the service. With the default single-buffer path,
     * it remains reserved until releaseDefaultReceiveBuffer() is called after
     * deferred processing. The callback must not retain references to the
     * router-owned input packet; it never receives that packet.
     */
    virtual void onDeSABReceiveRecall(cPackage& accepted_buffer) noexcept = 0;

    /**
     * @brief Reserve a service-owned buffer for one incoming packet.
     *
     * The default implementation returns the built-in buffer when available or
     * nullptr while it is still reserved. A bounded multi-buffer service may
     * override this function. Every returned buffer must remain valid through
     * the recall and all deferred processing, and must not be returned again
     * until the service has released it.
     */
    virtual cPackage* tryReserveReceiveBuffer() noexcept;

    /**
     * @brief Access the built-in receive buffer while it is reserved.
     *
     * Returns nullptr when no packet is pending in the default buffer. Services
     * overriding tryReserveReceiveBuffer() normally manage their own buffers and
     * need not use this accessor.
     */
    [[nodiscard]]
    cPackage* defaultReceiveBuffer() noexcept
    {
        return default_buffer_reserved_ ? &default_receive_buffer_ : nullptr;
    }

    [[nodiscard]]
    const cPackage* defaultReceiveBuffer() const noexcept
    {
        return default_buffer_reserved_ ? &default_receive_buffer_ : nullptr;
    }

    /**
     * @brief Release the built-in buffer after deferred processing completes.
     *
     * The packet object is reset for reuse. Any pointer or payload view into it
     * becomes invalid for the previously received packet. Calling this method
     * while no default packet is reserved is a harmless no-op.
     */
    void releaseDefaultReceiveBuffer() noexcept;

private:
    /**
     * The manager installs and traverses the intrusive registration metadata
     * and invokes the protected buffer/recall hooks. No other component may
     * mutate that metadata.
     */
    friend class cDeSABManager;

    /**
     * Non-owning registration marker and back-reference. A non-null value means
     * the service is linked into exactly one manager and must remain stationary
     * and alive for as long as that manager can dispatch packets.
     */
    cDeSABManager* manager_ = nullptr;

    /**
     * Intrusive link to the next registered service. The manager owns the list
     * structure, while every service owns the storage for its own link.
     */
    cvDeSABReceiveService* next_service_ = nullptr;

    /**
     * Exact local DeSAB port assigned during registration. Before registration
     * the zero value is only a sentinel and does not imply a system-port claim.
     */
    uint16_t registered_port_ = 0U;

    /**
     * Admission gate for new packets. Disabling it does not release or alter an
     * already reserved receive buffer.
     */
    bool receive_enabled_ = false;

    /**
     * Built-in service-owned storage used by the default single-buffer policy.
     * Packet content remains valid from manager acceptance until explicit
     * releaseDefaultReceiveBuffer().
     */
    cPackage default_receive_buffer_{};

    /**
     * Sole availability flag for default_receive_buffer_. It is set before the
     * buffer is returned to the manager and cleared only after reset on release,
     * preventing the same storage from being handed out twice concurrently.
     */
    bool default_buffer_reserved_ = false;
};

} // namespace nsDeSAB
