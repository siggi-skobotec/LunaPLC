/*
 * hash.h
 *
 *  Created on: 14.08.2026
 *      Author: skoda
 */

#ifndef SRC_COMMON_HASH_HPP_
#define SRC_COMMON_HASH_HPP_


#pragma once

/**
 * @file hash.h
 * @brief Common hash and checksum abstraction used by Luna OS.
 *
 * This header intentionally acts as a small gateway between Luna OS and the
 * checksum implementation provided by the underlying framework.
 *
 * Luna OS is currently designed around Zephyr, therefore the Zephyr CRC
 * implementation is used whenever it is available.
 *
 * Higher-level components such as DeSAB must not include Zephyr CRC headers
 * directly. They include this file instead.
 *
 * This keeps framework-specific dependencies concentrated in one location and
 * makes it possible to add another backend later without modifying users of
 * the hash API.
 */

#include <cstddef>
#include <cstdint>


#if defined(__has_include)

    #if __has_include(<zephyr/sys/crc.h>)

        #include <zephyr/sys/crc.h>

        #define LUNA_COMMON_HASH_BACKEND_ZEPHYR 1

    #else

        #error "No CRC backend available for Luna common/hash.h"

    #endif

#else

    /*
     * Luna currently requires a C++17-capable toolchain. All supported
     * toolchains therefore normally provide __has_include().
     *
     * This fallback keeps the expected Zephyr configuration explicit.
     */
    #include <zephyr/sys/crc.h>

	#define LUNA_COMMON_HASH_BACKEND_ZEPHYR 1

#endif


	namespace nsCommon
	{
	
	/**
	 * @brief Calculate CRC32C (Castagnoli) over one continuous memory block.
	 *
	 * The exact implementation is deliberately hidden from callers.
	 *
	 * DeSAB and other Luna components must use this wrapper instead of calling
	 * the Zephyr CRC implementation directly.
	 *
	 * @param data Pointer to the first byte to process.
	 * @param size Number of bytes to process.
	 *
	 * @return Calculated CRC32C value.
	 *
	 * @note
	 * If size is greater than zero, data must point to a valid memory region of
	 * at least size bytes.
	 */
	[[nodiscard]]
	inline uint32_t crc32c(
	    const uint8_t* data,
	    const std::size_t size) noexcept
	{
	#if defined(LUNA_COMMON_HASH_BACKEND_ZEPHYR)
	
	    /*
	     * crc32_c() supports calculations split across multiple blocks.
	     *
	     * Luna's generic one-shot wrapper presents one complete block, therefore
	     * both first_pkt and last_pkt are true.
	     */
	    return ::crc32_c(
	        0U,
	        data,
	        size,
	        true,
	        true);
	
	#else
	
	    /*
	     * A future non-Zephyr backend can be added here without changing any
	     * higher-level Luna component.
	     */
	    #error "CRC32C backend not implemented"
	
	#endif
	}

} // namespace nsCommon





#endif /* SRC_COMMON_HASH_HPP_ */
