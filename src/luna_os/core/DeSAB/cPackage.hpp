#pragma once

/**
 * @file Package.hpp
 * @brief DeSAB packet representation and wire-format handling.
 *
 * cPackage represents one complete DeSAB packet.
 *
 * The class owns all knowledge required to convert between:
 *
 *     DeSAB raw byte stream <-> cPackage
 *
 * This is intentional.
 *
 * The DeSAB router must not know byte offsets, field ordering, CRC placement
 * or protocol-version-specific packet layouts. It only operates on the
 * semantic symbols exposed by cPackage.
 *
 * cPackage does NOT know anything about:
 *
 * - routing tables,
 * - transport technologies,
 * - UART framing,
 * - Ethernet,
 * - CAN,
 * - Luna services,
 * - cryptographic policy,
 * - or application payload semantics.
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>


namespace nsDeSAB
{

/* -------------------------------------------------------------------------- */
/*                             Global definitions                             */
/* -------------------------------------------------------------------------- */

/**
 * @brief Address used by a participant before the Master SPS assigned a
 *        regular DeSAB address.
 *
 * Address zero is reserved and must never be assigned to a normal operating
 * participant.
 */
inline constexpr uint32_t defADDRESS_UNASSIGNED = 0x00000000U;


/**
 * @brief Global DeSAB broadcast address.
 */
inline constexpr uint32_t defADDRESS_BROADCAST = 0xFFFFFFFFU;


/**
 * @brief System service port.
 *
 * Port zero is reserved for fundamental system communication.
 */
inline constexpr uint16_t defPORT_SYSTEM = 0U;


/**
 * @brief Local payload capacity of one packet object.
 *
 * This value describes the memory reserved by THIS implementation.
 *
 * It is deliberately independent from the DeSAB wire protocol, which uses a
 * 16 bit payload length and can therefore represent significantly larger
 * payloads.
 *
 * A small sensor may use 64 bytes while a large router may later be compiled
 * with 128 bytes or more.
 *
 * TODO:
 * Move this value into the central DeSAB target configuration once the packet
 * pool configuration is implemented.
 */
inline constexpr uint16_t defPAYLOAD_CAPACITY = 64U;


/* -------------------------------------------------------------------------- */
/*                               Protocol IDs                                 */
/* -------------------------------------------------------------------------- */

/**
 * @enum ecProtocol
 * @brief Identifies the exact DeSAB protocol interpretation of a packet.
 *
 * Protocol identifiers are deliberately assigned sequentially.
 *
 * The byte is NOT divided into protocol-family and version bit fields.
 * Whenever a new protocol interpretation is introduced, a new identifier is
 * assigned.
 *
 * The common DeSAB base header is intended to remain backwards compatible
 * between protocol revisions for as long as reasonably possible.
 *
 * If a future protocol requires a genuinely incompatible wire format,
 * cPackage::deserialize() and cPackage::serialize() are the correct places to
 * handle that difference. The router remains unaffected.
 */
enum class ecProtocol : uint8_t
{
    /**
     * No valid protocol assigned.
     *
     * This value must not normally appear in transmitted packets.
     */
    undefined = 0x00U,

    /**
     * Current standard DeSAB protocol.
     */
    desab_1_0 = 0x01U,
};


/* -------------------------------------------------------------------------- */
/*                               Packet flags                                 */
/* -------------------------------------------------------------------------- */

/**
 * @enum ecPackageFlag
 * @brief Control flags contained in the DeSAB base header.
 *
 * These bit positions are part of the wire protocol and must not be changed
 * once deployed.
 */
enum class ecPackageFlag : uint8_t
{
    none = 0x00U,

    /**
     * The sender requests an ACK or NACK for this packet.
     */
    request_ack = (1U << 0),

    /**
     * The payload is part of a larger logical multiframe message.
     *
     * Multiframe metadata is stored inside the payload and is therefore
     * transparent to the generic packet header.
     */
    multiframe = (1U << 1),

    /**
     * This packet is a global DeSAB broadcast.
     */
    broadcast = (1U << 2),

    /**
     * This packet acknowledges another packet.
     *
     * package_id identifies the acknowledged packet.
     */
    acknowledge = (1U << 3),

    /**
     * This packet negatively acknowledges another packet.
     *
     * The payload begins with an ecNackReason value.
     */
    negative_acknowledge = (1U << 4),

    /**
     * The payload contains a system-level message.
     *
     * Examples include participant initialization and messages originating
     * from the Master SPS.
     */
    system_message = (1U << 5),

    /**
     * The payload contains an internal DeSAB network message.
     *
     * Examples include WHO_HAS and I_HAVE routing/discovery messages.
     */
    bus_message = (1U << 6),

    /**
     * Reserved for future use.
     */
    reserved_7 = (1U << 7),
};


/**
 * @brief Bitwise OR helper for ecPackageFlag.
 */
[[nodiscard]]
constexpr ecPackageFlag operator|(
    const ecPackageFlag lhs,
    const ecPackageFlag rhs) noexcept
{
    return static_cast<ecPackageFlag>(
        static_cast<uint8_t>(lhs) |
        static_cast<uint8_t>(rhs));
}


/**
 * @brief Bitwise AND helper for ecPackageFlag.
 */
[[nodiscard]]
constexpr ecPackageFlag operator&(
    const ecPackageFlag lhs,
    const ecPackageFlag rhs) noexcept
{
    return static_cast<ecPackageFlag>(
        static_cast<uint8_t>(lhs) &
        static_cast<uint8_t>(rhs));
}


/**
 * @brief Bitwise NOT helper for ecPackageFlag.
 */
[[nodiscard]]
constexpr ecPackageFlag operator~(
    const ecPackageFlag value) noexcept
{
    return static_cast<ecPackageFlag>(
        ~static_cast<uint8_t>(value));
}


/* -------------------------------------------------------------------------- */
/*                              NACK information                              */
/* -------------------------------------------------------------------------- */

/**
 * @enum ecNackReason
 * @brief Reason contained in the payload of a DeSAB NACK packet.
 *
 * These are network-visible values and therefore form part of the protocol.
 */
enum class ecNackReason : uint8_t
{
    undefined = 0x00U,

    /**
     * The receiving participant does not support the requested protocol.
     */
    protocol_not_supported = 0x01U,

    /**
     * The packet payload exceeds the receiver's local packet capacity.
     */
    payload_oversize = 0x02U,

    /**
     * The receiving participant currently cannot process packets at this
     * rate.
     *
     * This is different from transport-layer PAUSE/RESUME flow control.
     */
    too_fast = 0x03U,

    /**
     * The packet could not be validated using CRC32C.
     *
     * This also covers a reconstructed packet whose transmitted size does not
     * match the payload length encoded in its header.
     */
    crc_error = 0x04U,
};


/* -------------------------------------------------------------------------- */
/*                             Local packet state                             */
/* -------------------------------------------------------------------------- */

/**
 * @enum ecPackageState
 * @brief Runtime state of a packet object inside the DeSAB packet pool.
 *
 * This information exists only locally and is NEVER serialized.
 */
enum class ecPackageState : uint8_t
{
    /**
     * Packet slot is unused and may be allocated.
     */
    free = 0,

    /**
     * Packet has been reserved and is currently being created.
     */
    preparing,

    /**
     * Packet is complete and waiting for the router to transmit it.
     */
    waiting_for_transmit,

    /**
     * Packet has been transmitted and is retained because an ACK/NACK is
     * expected.
     */
    waiting_for_ack,

    /**
     * No usable route is currently known.
     *
     * The router may retain the packet while route discovery is running.
     */
    waiting_for_route,

    /**
     * Packet is addressed to the local participant and is waiting to be
     * delivered to the appropriate service.
     */
    waiting_for_processing,

    /**
     * Packet is currently handed to the receiving service.
     *
     * The service may inspect or copy the packet during this callback.
     * Once the callback returns, the router may immediately release the
     * packet back into the global packet pool.
     */
    processing,
};


/* -------------------------------------------------------------------------- */
/*                         Local method result codes                          */
/* -------------------------------------------------------------------------- */

/**
 * @enum ecPackageResult
 * @brief Return values of local cPackage operations.
 *
 * These values are NOT transmitted over the network.
 */
enum class ecPackageResult : uint8_t
{
    ok = 0,

    /**
     * Invalid pointer or otherwise invalid function argument.
     */
    invalid_argument,

    /**
     * Incoming raw data is too short to reconstruct the complete DeSAB base
     * header.
     *
     * No useful source information can be assumed in this case.
     */
    frame_too_short,

    /**
     * Packet CRC32C failed or the raw frame size does not match the payload
     * length encoded in the header.
     *
     * The decoded header remains available so the router may still decide
     * whether a CRC_ERROR NACK can safely be sent.
     */
    crc_error,

    /**
     * The packet uses a protocol whose wire representation is not supported
     * by this implementation.
     */
    protocol_not_supported,

    /**
     * Payload does not fit into the local cPackage payload buffer.
     */
    payload_overflow,

    /**
     * Destination buffer passed to serialize() is too small.
     */
    output_buffer_too_small,

    /**
     * Attempt to read beyond the currently valid payload.
     */
    read_out_of_range,
};


/* -------------------------------------------------------------------------- */
/*                                  Endpoint                                  */
/* -------------------------------------------------------------------------- */

/**
 * @struct sEndpoint
 * @brief Complete DeSAB endpoint consisting of address and service port.
 *
 * DeSAB deliberately treats address and port as one logical unit.
 *
 * This is comparable to:
 *
 *     192.168.6.11:10000
 *
 * in an IP-based network.
 */
struct sEndpoint
{
    uint32_t address = defADDRESS_UNASSIGNED;
    uint16_t port    = 0U;

    [[nodiscard]]
    constexpr bool is_unassigned() const noexcept
    {
        return address == defADDRESS_UNASSIGNED;
    }

    [[nodiscard]]
    constexpr bool is_broadcast() const noexcept
    {
        return address == defADDRESS_BROADCAST;
    }

    [[nodiscard]]
    constexpr bool operator==(
        const sEndpoint& other) const noexcept
    {
        return
            (address == other.address) &&
            (port == other.port);
    }

    [[nodiscard]]
    constexpr bool operator!=(
        const sEndpoint& other) const noexcept
    {
        return !(*this == other);
    }
};


/* -------------------------------------------------------------------------- */
/*                              DeSAB base header                             */
/* -------------------------------------------------------------------------- */

/**
 * @struct sPackageHeader
 * @brief Logical representation of the DeSAB base header.
 *
 * IMPORTANT:
 *
 * This C++ structure is NOT copied directly to or from the wire.
 *
 * Compiler padding and alignment must never influence the network protocol.
 * cPackage::serialize() and cPackage::deserialize() explicitly encode and
 * decode every field.
 *
 * Current wire representation:
 *
 * Offset  Size   Field
 * --------------------------------------------------------------------------
 *   0      1     protocol
 *   1      1     flags
 *
 *   2      4     destination.address
 *   6      2     destination.port
 *
 *   8      4     source.address
 *  12      2     source.port
 *
 *  14      2     package_id
 *  16      1     hop_count
 *  17      2     payload_length
 *
 * --------------------------------------------------------------------------
 *                 19 byte base header
 *
 * Multi-byte header fields are serialized little endian.
 *
 * Payload contents are NOT interpreted by cPackage and may use whatever
 * representation the corresponding higher protocol defines.
 */
struct sPackageHeader
{
    ecProtocol protocol = ecProtocol::desab_1_0;

    ecPackageFlag flags = ecPackageFlag::none;

    sEndpoint destination{};

    sEndpoint source{};

    /**
     * Packet sequence number.
     *
     * Used primarily for ACK/NACK correlation, retransmission and duplicate
     * detection.
     */
    uint16_t package_id = 0U;

    /**
     * Number of routing hops already passed by this packet.
     *
     * Locally generated packets start at zero.
     */
    uint8_t hop_count = 0U;

    /**
     * Number of valid payload bytes.
     */
    uint16_t payload_length = 0U;
};


/* -------------------------------------------------------------------------- */
/*                                  cPackage                                  */
/* -------------------------------------------------------------------------- */

/**
 * @class cPackage
 * @brief Complete in-memory representation of one DeSAB packet.
 *
 * cPackage owns knowledge about:
 *
 * - the DeSAB base header,
 * - the local payload buffer,
 * - wire serialization,
 * - wire deserialization,
 * - CRC32C validation,
 * - packet-content copying,
 * - and local packet lifecycle information.
 *
 * cPackage deliberately does NOT own:
 *
 * - routing,
 * - transport-medium handling,
 * - service dispatching,
 * - network policy,
 * - cryptography,
 * - or application payload interpretation.
 *
 * All packet instances are intended to be created statically as part of one
 * fixed packet pool. Dynamic allocation is neither required nor expected.
 */
class cPackage
{
public:

    /* ---------------------------------------------------------------------- */
    /*                        Wire-format constants                           */
    /* ---------------------------------------------------------------------- */

    /**
     * Size of the current DeSAB base header on the wire.
     */
    static constexpr std::size_t wire_header_size = 19U;

    /**
     * Size of the CRC32C trailer.
     */
    static constexpr std::size_t wire_crc_size = sizeof(uint32_t);

    /**
     * Maximum payload capacity of this local packet implementation.
     */
    static constexpr std::size_t payload_capacity =
        defPAYLOAD_CAPACITY;

    /**
     * Maximum serialized frame size this local cPackage can generate.
     */
    static constexpr std::size_t max_serialized_size =
        wire_header_size +
        payload_capacity +
        wire_crc_size;


    cPackage() noexcept = default;
    ~cPackage() = default;

    /**
     * Implicit C++ copying is intentionally disabled.
     *
     * A normal copy operation would also imply copying local packet-pool
     * management information.
     *
     * Use copy_from() when packet CONTENT must explicitly be copied.
     */
    cPackage(const cPackage&) = delete;
    cPackage& operator=(const cPackage&) = delete;

    cPackage(cPackage&&) = delete;
    cPackage& operator=(cPackage&&) = delete;


    /* ---------------------------------------------------------------------- */
    /*                          Packet lifecycle                              */
    /* ---------------------------------------------------------------------- */

    /**
     * @brief Reset the complete packet for reuse by the packet pool.
     *
     * Payload memory itself is not cleared because payload_length determines
     * which bytes are logically valid.
     */
    void reset() noexcept;


    /**
     * @brief Remove the current payload without resetting addressing or other
     *        header information.
     */
    void clear_payload() noexcept;


    /* ---------------------------------------------------------------------- */
    /*                         Wire representation                            */
    /* ---------------------------------------------------------------------- */

    /**
     * @brief Reconstruct this packet from one raw DeSAB frame.
     *
     * The input buffer must already have been reconstructed by the underlying
     * transport driver.
     *
     * UART-specific framing, escaping and XOR masking therefore have already
     * been removed before this method is called.
     *
     * CRC32C is validated by this method.
     *
     * If CRC validation fails after a complete base header was reconstructed,
     * the decoded header intentionally remains available. The router may use
     * source, package ID and incoming route information to decide whether a
     * CRC_ERROR NACK is appropriate.
     *
     * @param raw_data Raw DeSAB frame.
     * @param raw_size Number of bytes in raw_data.
     *
     * @return Result of the reconstruction and validation.
     */
    ecPackageResult deserialize(
        const uint8_t* raw_data,
        std::size_t raw_size) noexcept;


    /**
     * @brief Serialize this packet into one complete raw DeSAB frame.
     *
     * The generated frame contains:
     *
     *     [DeSAB header][payload][CRC32C]
     *
     * Transport-specific framing is NOT added.
     *
     * @param raw_data Output buffer.
     * @param raw_capacity Available size of the output buffer.
     * @param written Receives the number of generated bytes.
     *
     * @return Result of the serialization operation.
     */
    ecPackageResult serialize(
        uint8_t* raw_data,
        std::size_t raw_capacity,
        std::size_t& written) const noexcept;


    /**
     * @brief Return the required serialized size of this packet.
     */
    [[nodiscard]]
    std::size_t serialized_size() const noexcept
    {
        return
            wire_header_size +
            static_cast<std::size_t>(header_.payload_length) +
            wire_crc_size;
    }


    /* ---------------------------------------------------------------------- */
    /*                          Explicit packet copy                          */
    /* ---------------------------------------------------------------------- */

    /**
     * @brief Copy packet CONTENT from another cPackage.
     *
     * This method copies:
     *
     * - protocol,
     * - flags,
     * - source and destination,
     * - package ID,
     * - hop count,
     * - payload length,
     * - payload bytes.
     *
     * It deliberately does NOT copy:
     *
     * - packet-pool state,
     * - timeout counters,
     * - retry counters,
     * - read cursor position.
     *
     * This is particularly useful for receiving services.
     *
     * A service may copy an incoming router-owned packet into its own local
     * storage during the receive callback. Once the callback returns, the
     * original router packet may immediately be released back to the global
     * packet pool.
     *
     * @param source Packet whose logical contents shall be copied.
     */
    void copy_from(
        const cPackage& source) noexcept;


    /* ---------------------------------------------------------------------- */
    /*                           Payload writing                              */
    /* ---------------------------------------------------------------------- */

    /**
     * @brief Append raw bytes to the payload.
     *
     * The bytes are copied exactly as supplied.
     *
     * No endian conversion, floating-point conversion or type interpretation
     * is performed.
     *
     * Typical usage:
     *
     *     uint32_t value = 1234;
     *     packet.append(&value, sizeof(value));
     *
     * @param data Pointer to source memory.
     * @param size Number of bytes to append.
     */
    ecPackageResult append(
        const void* data,
        std::size_t size) noexcept;


    /**
     * @brief Replace the complete payload with a raw memory block.
     */
    ecPackageResult assign_payload(
        const void* data,
        std::size_t size) noexcept;


    /* ---------------------------------------------------------------------- */
    /*                            Payload reading                             */
    /* ---------------------------------------------------------------------- */

    /**
     * @brief Read bytes from the current payload read position.
     *
     * Successful reads advance the internal read cursor.
     *
     * Typical usage:
     *
     *     uint32_t value;
     *     packet.read(&value, sizeof(value));
     */
    ecPackageResult read(
        void* destination,
        std::size_t size) noexcept;


    /**
     * @brief Reset the payload read cursor.
     */
    void rewind() noexcept
    {
        read_position_ = 0U;
    }


    [[nodiscard]]
    uint16_t read_position() const noexcept
    {
        return read_position_;
    }


    [[nodiscard]]
    uint16_t unread_size() const noexcept;


    /* ---------------------------------------------------------------------- */
    /*                            Payload access                              */
    /* ---------------------------------------------------------------------- */

    [[nodiscard]]
    uint8_t* payload_data() noexcept
    {
        return payload_.data();
    }


    [[nodiscard]]
    const uint8_t* payload_data() const noexcept
    {
        return payload_.data();
    }


    [[nodiscard]]
    uint16_t payload_size() const noexcept
    {
        return header_.payload_length;
    }


    [[nodiscard]]
    uint16_t payload_space_remaining() const noexcept;


    [[nodiscard]]
    bool payload_empty() const noexcept
    {
        return header_.payload_length == 0U;
    }


    /* ---------------------------------------------------------------------- */
    /*                         Semantic header symbols                        */
    /* ---------------------------------------------------------------------- */

    [[nodiscard]]
    ecProtocol protocol() const noexcept
    {
        return header_.protocol;
    }


    void set_protocol(
        const ecProtocol protocol) noexcept
    {
        header_.protocol = protocol;
    }


    [[nodiscard]]
    ecPackageFlag flags() const noexcept
    {
        return header_.flags;
    }


    void set_flags(
        const ecPackageFlag flags) noexcept
    {
        header_.flags = flags;
    }


    [[nodiscard]]
    const sEndpoint& destination() const noexcept
    {
        return header_.destination;
    }


    void set_destination(
        const sEndpoint& destination) noexcept
    {
        header_.destination = destination;
    }


    [[nodiscard]]
    const sEndpoint& source() const noexcept
    {
        return header_.source;
    }


    void set_source(
        const sEndpoint& source) noexcept
    {
        header_.source = source;
    }


    [[nodiscard]]
    uint16_t package_id() const noexcept
    {
        return header_.package_id;
    }


    void set_package_id(
        const uint16_t package_id) noexcept
    {
        header_.package_id = package_id;
    }


    [[nodiscard]]
    uint8_t hop_count() const noexcept
    {
        return header_.hop_count;
    }


    void set_hop_count(
        const uint8_t hop_count) noexcept
    {
        header_.hop_count = hop_count;
    }


    /**
     * @brief Increment the hop counter unless it is already saturated.
     *
     * @return true when incremented, false when already at 255.
     */
    bool increment_hop_count() noexcept;


    [[nodiscard]]
    bool has_flag(
        ecPackageFlag flag) const noexcept;


    void set_flag(
        ecPackageFlag flag) noexcept;


    void clear_flag(
        ecPackageFlag flag) noexcept;


    /* ---------------------------------------------------------------------- */
    /*                         Local pool management                          */
    /* ---------------------------------------------------------------------- */

    [[nodiscard]]
    ecPackageState state() const noexcept
    {
        return state_;
    }


    void set_state(
        const ecPackageState state) noexcept
    {
        state_ = state;
    }


    /**
     * @brief Generic state timeout expressed in router ticks.
     *
     * cPackage deliberately has no knowledge about milliseconds, Luna timers
     * or Zephyr timing APIs.
     */
    [[nodiscard]]
    uint32_t timeout_ticks() const noexcept
    {
        return timeout_ticks_;
    }


    void set_timeout_ticks(
        const uint32_t ticks) noexcept
    {
        timeout_ticks_ = ticks;
    }


    [[nodiscard]]
    uint8_t retries_remaining() const noexcept
    {
        return retries_remaining_;
    }


    void set_retries_remaining(
        const uint8_t retries) noexcept
    {
        retries_remaining_ = retries;
    }


    /**
     * @brief Test whether this implementation understands the wire format
     *        belonging to a protocol ID.
     *
     * Future protocol revisions that keep the same base packet layout can
     * simply be added here.
     */
    [[nodiscard]]
    static constexpr bool supports_protocol(
        const ecProtocol protocol) noexcept
    {
        switch (protocol)
        {
            case ecProtocol::desab_1_0:
                return true;

            default:
                return false;
        }
    }


private:

    /**
     * Logical header representation.
     *
     * It is deliberately private so that all wire-format details remain
     * encapsulated inside cPackage.
     */
    sPackageHeader header_{};


    /**
     * Fixed local payload memory.
     */
    std::array<uint8_t, payload_capacity> payload_{};


    /**
     * Local sequential payload read cursor.
     */
    uint16_t read_position_ = 0U;


    /**
     * Current packet-pool lifecycle state.
     */
    ecPackageState state_ = ecPackageState::free;


    /**
     * Generic timeout used by the router.
     */
    uint32_t timeout_ticks_ = 0U;


    /**
     * Number of retries still allowed by the router.
     */
    uint8_t retries_remaining_ = 0U;
};


static_assert(
    sizeof(uint16_t) == 2U,
    "DeSAB requires a 16 bit uint16_t");

static_assert(
    sizeof(uint32_t) == 4U,
    "DeSAB requires a 32 bit uint32_t");

static_assert(
    defPAYLOAD_CAPACITY <= UINT16_MAX,
    "Local DeSAB payload capacity must fit into payload_length");

} // namespace nsDeSAB