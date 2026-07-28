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

