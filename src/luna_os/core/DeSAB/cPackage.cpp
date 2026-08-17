/**
 * @file Package.cpp
 * @brief Implementation of DeSAB packet handling and wire serialization.
 */

#include "cPackage.hpp"

#include "common/hash.hpp"

#include <cstring>
#include <limits>


namespace nsDeSAB
{

namespace
{

/* -------------------------------------------------------------------------- */
/*                     Wire-format primitive helpers                          */
/* -------------------------------------------------------------------------- */

/**
 * @brief Write one 16 bit value in DeSAB wire byte order.
 *
 * The DeSAB base header uses little-endian multi-byte integer encoding.
 */
inline void write_u16(
    uint8_t*& target,
    const uint16_t value) noexcept
{
    target[0] = static_cast<uint8_t>( value        & 0xFFU);
    target[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);

    target += 2U;
}


/**
 * @brief Write one 32 bit value in DeSAB wire byte order.
 */
inline void write_u32(
    uint8_t*& target,
    const uint32_t value) noexcept
{
    target[0] = static_cast<uint8_t>( value         & 0xFFU);
    target[1] = static_cast<uint8_t>((value >>  8U) & 0xFFU);
    target[2] = static_cast<uint8_t>((value >> 16U) & 0xFFU);
    target[3] = static_cast<uint8_t>((value >> 24U) & 0xFFU);

    target += 4U;
}


/**
 * @brief Read one 16 bit value from DeSAB wire byte order.
 */
inline uint16_t read_u16(
    const uint8_t*& source) noexcept
{
    const uint16_t value =
        static_cast<uint16_t>(
            static_cast<uint16_t>(source[0]) |
            (static_cast<uint16_t>(source[1]) << 8U));

    source += 2U;

    return value;
}


/**
 * @brief Read one 32 bit value from DeSAB wire byte order.
 */
inline uint32_t read_u32(
    const uint8_t*& source) noexcept
{
    const uint32_t value =
        static_cast<uint32_t>(source[0]) |
        (static_cast<uint32_t>(source[1]) <<  8U) |
        (static_cast<uint32_t>(source[2]) << 16U) |
        (static_cast<uint32_t>(source[3]) << 24U);

    source += 4U;

    return value;
}


/**
 * @brief Read a 32 bit value without changing a caller-owned cursor.
 */
inline uint32_t read_u32_at(
    const uint8_t* source) noexcept
{
    return
        static_cast<uint32_t>(source[0]) |
        (static_cast<uint32_t>(source[1]) <<  8U) |
        (static_cast<uint32_t>(source[2]) << 16U) |
        (static_cast<uint32_t>(source[3]) << 24U);
}

} // anonymous namespace


/* -------------------------------------------------------------------------- */
/*                              Packet reset                                  */
/* -------------------------------------------------------------------------- */

/**
 * @brief Reset the complete packet for reuse.
 *
 * The actual payload array is intentionally not cleared.
 *
 * Only payload_length determines which bytes are valid. Avoiding an
 * unnecessary memset() also keeps packet recycling cheap.
 */
void cPackage::reset() noexcept
{
    header_ = sPackageHeader{};

    read_position_ = 0U;

    state_ = ecPackageState::free;

    timeout_ticks_ = 0U;

    retries_remaining_ = 0U;
}


/**
 * @brief Logically remove all payload data.
 */
void cPackage::clear_payload() noexcept
{
    header_.payload_length = 0U;

    read_position_ = 0U;
}


/* -------------------------------------------------------------------------- */
/*                         Wire deserialization                               */
/* -------------------------------------------------------------------------- */

/**
 * @brief Reconstruct this object from one complete raw DeSAB frame.
 *
 * Processing order is deliberately:
 *
 * 1. Decode the fixed base header.
 * 2. Determine the expected complete frame size.
 * 3. Validate CRC32C.
 * 4. Check protocol support.
 * 5. Check local payload capacity.
 * 6. Copy payload into local packet memory.
 *
 * Decoding the header before validating CRC is intentional.
 *
 * If CRC validation fails, the router may still inspect the decoded source,
 * package ID and incoming route to determine whether sending a CRC_ERROR NACK
 * is reasonable.
 *
 * No packet with a failed return value may ever be routed or delivered as
 * valid application data.
 */
ecPackageResult cPackage::deserialize(
    const uint8_t* raw_data,
    const std::size_t raw_size) noexcept
{
    /*
     * Start with a clean logical packet content.
     *
     * Pool-management information is intentionally preserved. The router may
     * already have assigned a lifecycle state to this packet slot.
     */
    header_ = sPackageHeader{};
    read_position_ = 0U;

    if (raw_data == nullptr)
    {
        return ecPackageResult::invalid_argument;
    }

    /*
     * Without the complete 19-byte base header there is not enough information
     * to reconstruct a meaningful DeSAB source or destination.
     */
    if (raw_size < wire_header_size)
    {
        return ecPackageResult::frame_too_short;
    }


    /* ---------------------------------------------------------------------- */
    /* Decode the fixed DeSAB base header.                                    */
    /* ---------------------------------------------------------------------- */

    const uint8_t* cursor = raw_data;

    header_.protocol =
        static_cast<ecProtocol>(*cursor++);

    header_.flags =
        static_cast<ecPackageFlag>(*cursor++);


    header_.destination.address =
        read_u32(cursor);

    header_.destination.port =
        read_u16(cursor);


    header_.source.address =
        read_u32(cursor);

    header_.source.port =
        read_u16(cursor);


    header_.package_id =
        read_u16(cursor);


    header_.hop_count =
        *cursor++;


    header_.payload_length =
        read_u16(cursor);


    /*
     * payload_length is uint16_t, but the complete raw packet is larger than
     * payload_length because it also contains the header and CRC.
     *
     * std::size_t is therefore intentionally used for raw frame sizes.
     */
    const std::size_t expected_size =
        wire_header_size +
        static_cast<std::size_t>(header_.payload_length) +
        wire_crc_size;


    /*
     * A shorter or longer frame cannot contain the CRC at the position defined
     * by this header.
     *
     * From the DeSAB point of view this is equivalent to an integrity failure
     * and is therefore reported as crc_error rather than introducing another
     * network-visible "malformed packet" error.
     */
    if (raw_size != expected_size)
    {
        return ecPackageResult::crc_error;
    }


    /* ---------------------------------------------------------------------- */
    /* Validate CRC32C.                                                       */
    /* ---------------------------------------------------------------------- */

    const std::size_t crc_offset =
        expected_size - wire_crc_size;


    const uint32_t received_crc =
        read_u32_at(raw_data + crc_offset);


    const uint32_t calculated_crc =
        nsCommon::crc32c(
            raw_data,
            crc_offset);


    if (received_crc != calculated_crc)
    {
        return ecPackageResult::crc_error;
    }


    /* ---------------------------------------------------------------------- */
    /* Verify that this cPackage implementation understands the protocol.     */
    /* ---------------------------------------------------------------------- */

    if (!supports_protocol(header_.protocol))
    {
        /*
         * The base header and CRC were successfully reconstructed.
         *
         * Source information is therefore valid enough for the router to
         * generate PROTOCOL_NOT_SUPPORTED when appropriate.
         */
        return ecPackageResult::protocol_not_supported;
    }


    /* ---------------------------------------------------------------------- */
    /* Check whether the payload fits into this local packet implementation.   */
    /* ---------------------------------------------------------------------- */

    if (header_.payload_length > payload_capacity)
    {
        /*
         * CRC has already been validated.
         *
         * The router may therefore safely generate PAYLOAD_OVERSIZE instead
         * of reporting a generic CRC failure.
         */
        return ecPackageResult::payload_overflow;
    }


    /* ---------------------------------------------------------------------- */
    /* Copy validated payload.                                                */
    /* ---------------------------------------------------------------------- */

    if (header_.payload_length != 0U)
    {
        std::memcpy(
            payload_.data(),
            raw_data + wire_header_size,
            header_.payload_length);
    }


    return ecPackageResult::ok;
}


/* -------------------------------------------------------------------------- */
/*                           Wire serialization                               */
/* -------------------------------------------------------------------------- */

/**
 * @brief Serialize this packet into the current DeSAB wire representation.
 *
 * CRC32C is calculated over:
 *
 *     complete DeSAB base header + complete payload
 *
 * The CRC itself is then appended as the final four bytes.
 *
 * Transport framing is deliberately NOT performed here.
 */
ecPackageResult cPackage::serialize(
    uint8_t* raw_data,
    const std::size_t raw_capacity,
    std::size_t& written) const noexcept
{
    written = 0U;


    if (raw_data == nullptr)
    {
        return ecPackageResult::invalid_argument;
    }


    if (!supports_protocol(header_.protocol))
    {
        return ecPackageResult::protocol_not_supported;
    }


    /*
     * header_.payload_length cannot normally exceed payload_capacity because
     * it is private and all mutating methods enforce the limit.
     *
     * Keeping this defensive check makes serialization robust against future
     * internal changes.
     */
    if (header_.payload_length > payload_capacity)
    {
        return ecPackageResult::payload_overflow;
    }


    const std::size_t required_size =
        serialized_size();


    if (raw_capacity < required_size)
    {
        return ecPackageResult::output_buffer_too_small;
    }


    uint8_t* cursor = raw_data;


    /* ---------------------------------------------------------------------- */
    /* Serialize the fixed DeSAB base header.                                 */
    /* ---------------------------------------------------------------------- */

    *cursor++ =
        static_cast<uint8_t>(header_.protocol);

    *cursor++ =
        static_cast<uint8_t>(header_.flags);


    write_u32(
        cursor,
        header_.destination.address);

    write_u16(
        cursor,
        header_.destination.port);


    write_u32(
        cursor,
        header_.source.address);

    write_u16(
        cursor,
        header_.source.port);


    write_u16(
        cursor,
        header_.package_id);


    *cursor++ =
        header_.hop_count;


    write_u16(
        cursor,
        header_.payload_length);


    /* ---------------------------------------------------------------------- */
    /* Serialize opaque application payload.                                 */
    /* ---------------------------------------------------------------------- */

    if (header_.payload_length != 0U)
    {
        std::memcpy(
            cursor,
            payload_.data(),
            header_.payload_length);

        cursor += header_.payload_length;
    }


    /* ---------------------------------------------------------------------- */
    /* Calculate and append CRC32C.                                           */
    /* ---------------------------------------------------------------------- */

    const std::size_t data_size_without_crc =
        static_cast<std::size_t>(
            cursor - raw_data);


    const uint32_t crc =
        nsCommon::crc32c(
            raw_data,
            data_size_without_crc);


    write_u32(
        cursor,
        crc);


    written =
        static_cast<std::size_t>(
            cursor - raw_data);


    return ecPackageResult::ok;
}


/* -------------------------------------------------------------------------- */
/*                           Explicit content copy                            */
/* -------------------------------------------------------------------------- */

/**
 * @brief Copy logical packet contents from another cPackage.
 *
 * Local ownership and lifecycle information belongs to the destination packet
 * object and must therefore not be copied.
 *
 * This distinction is important when a service copies an incoming router-owned
 * packet into its own queue.
 */
void cPackage::copy_from(
    const cPackage& source) noexcept
{
    /*
     * Both objects are the same cPackage type and therefore necessarily have
     * identical local payload capacities.
     */
    header_ = source.header_;


    if (source.header_.payload_length != 0U)
    {
        std::memcpy(
            payload_.data(),
            source.payload_.data(),
            source.header_.payload_length);
    }


    /*
     * A copied packet starts reading from the beginning of its payload.
     */
    read_position_ = 0U;


    /*
     * Intentionally NOT copied:
     *
     * state_
     * timeout_ticks_
     * retries_remaining_
     */
}


/* -------------------------------------------------------------------------- */
/*                              Payload writing                               */
/* -------------------------------------------------------------------------- */

/**
 * @brief Append raw memory to the packet payload.
 */
ecPackageResult cPackage::append(
    const void* data,
    const std::size_t size) noexcept
{
    /*
     * Appending zero bytes is a valid no-op.
     */
    if (size == 0U)
    {
        return ecPackageResult::ok;
    }


    if (data == nullptr)
    {
        return ecPackageResult::invalid_argument;
    }


    if (size > payload_space_remaining())
    {
        return ecPackageResult::payload_overflow;
    }


    std::memcpy(
        payload_.data() + header_.payload_length,
        data,
        size);


    header_.payload_length =
        static_cast<uint16_t>(
            static_cast<std::size_t>(header_.payload_length) +
            size);


    return ecPackageResult::ok;
}


/**
 * @brief Replace the complete payload.
 */
ecPackageResult cPackage::assign_payload(
    const void* data,
    const std::size_t size) noexcept
{
    if (size > payload_capacity)
    {
        return ecPackageResult::payload_overflow;
    }


    if ((data == nullptr) && (size != 0U))
    {
        return ecPackageResult::invalid_argument;
    }


    clear_payload();


    return append(
        data,
        size);
}


/* -------------------------------------------------------------------------- */
/*                              Payload reading                               */
/* -------------------------------------------------------------------------- */

/**
 * @brief Read raw bytes from the current payload cursor.
 */
ecPackageResult cPackage::read(
    void* destination,
    const std::size_t size) noexcept
{
    if (size == 0U)
    {
        return ecPackageResult::ok;
    }


    if (destination == nullptr)
    {
        return ecPackageResult::invalid_argument;
    }


    if (size > unread_size())
    {
        return ecPackageResult::read_out_of_range;
    }


    std::memcpy(
        destination,
        payload_.data() + read_position_,
        size);


    read_position_ =
        static_cast<uint16_t>(
            static_cast<std::size_t>(read_position_) +
            size);


    return ecPackageResult::ok;
}


/**
 * @brief Return number of unread payload bytes.
 */
uint16_t cPackage::unread_size() const noexcept
{
    if (read_position_ >= header_.payload_length)
    {
        return 0U;
    }


    return static_cast<uint16_t>(
        header_.payload_length -
        read_position_);
}


/**
 * @brief Return remaining local payload capacity.
 */
uint16_t cPackage::payload_space_remaining() const noexcept
{
    if (header_.payload_length >= payload_capacity)
    {
        return 0U;
    }


    return static_cast<uint16_t>(
        payload_capacity -
        header_.payload_length);
}


/* -------------------------------------------------------------------------- */
/*                               Flag handling                                */
/* -------------------------------------------------------------------------- */

/**
 * @brief Check whether all requested packet flag bits are set.
 */
bool cPackage::has_flag(
    const ecPackageFlag flag) const noexcept
{
    const uint8_t current =
        static_cast<uint8_t>(
            header_.flags);


    const uint8_t requested =
        static_cast<uint8_t>(
            flag);


    return
        (current & requested) ==
        requested;
}


/**
 * @brief Add one or more packet flags.
 */
void cPackage::set_flag(
    const ecPackageFlag flag) noexcept
{
    header_.flags =
        header_.flags | flag;
}


/**
 * @brief Remove one or more packet flags.
 */
void cPackage::clear_flag(
    const ecPackageFlag flag) noexcept
{
    header_.flags =
        header_.flags & ~flag;
}


/* -------------------------------------------------------------------------- */
/*                              Hop management                                */
/* -------------------------------------------------------------------------- */

/**
 * @brief Increment the packet hop counter.
 *
 * Saturation is intentionally detected rather than allowing an 8 bit wrap
 * from 255 back to zero.
 *
 * The actual permitted DeSAB routing depth will normally be significantly
 * lower and is a router policy, not a responsibility of cPackage.
 */
bool cPackage::increment_hop_count() noexcept
{
    if (header_.hop_count ==
        std::numeric_limits<uint8_t>::max())
    {
        return false;
    }


    ++header_.hop_count;

    return true;
}

} // namespace nsDeSAB