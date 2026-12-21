/*
 * cMemArena.cpp
 *
 *  Created on: 27.05.2026
 *      Author: skoda
 */

 #include "cMemArena.hpp"

 nsLuna_MemArena::cMemArena::cMemArena(void* buffer, size_t buffer_size)
     : memory(static_cast<uint8_t*>(buffer)),
       capacity(buffer_size),
       used(0)
 {
 }

 void nsLuna_MemArena::cMemArena::reset()
 {
     used = 0;
 }

 size_t nsLuna_MemArena::cMemArena::get_used() const
 {
     return used;
 }

 size_t nsLuna_MemArena::cMemArena::get_capacity() const
 {
     return capacity;
 }

 size_t nsLuna_MemArena::cMemArena::get_free() const
 {
     return capacity - used;
 }


void* nsLuna_MemArena::cMemArena::allocate(size_t bytes, size_t alignment) noexcept
{
    if (!memory || !alignment || (alignment & (alignment - 1)) || used > capacity) return nullptr;
    const auto base = reinterpret_cast<uintptr_t>(memory);
    if (used > UINTPTR_MAX - base) return nullptr;
    const auto current = base + used;
    if (alignment - 1 > UINTPTR_MAX - current) return nullptr;
    const auto aligned = (current + alignment - 1) & ~(uintptr_t(alignment) - 1);
    const auto padding = aligned - current;
    if (padding > capacity - used || bytes > capacity - used - padding) return nullptr;
    used += padding + bytes;
    return reinterpret_cast<void*>(aligned);
}
