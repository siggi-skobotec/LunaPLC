/*
 * cMemArena.hpp
 *
 *  Created on: 27.05.2026
 *      Author: skoda
 */

#ifndef INC_CMEMARENA_HPP_
#define INC_CMEMARENA_HPP_

#include <stddef.h> // size_t
#include <stdint.h> // uint8_t

namespace nsLuna_MemArena
{

/**
 * @brief Simple linear arena allocator for deterministic memory management.
 *
 * The arena manages a caller-provided memory block and allocates objects from
 * it in a strictly linear fashion. Individual objects cannot be freed. Instead,
 * the complete arena can be reset at once.
 *
 * This allocation strategy is useful for temporary object graphs, parse trees,
 * configuration data, or runtime structures that are created as one unit and
 * discarded as one unit.
 *
 * @note The arena does not own the memory block. The caller is responsible for
 *       providing valid memory and keeping it alive for as long as the arena
 *       and all allocated objects are used.
 *
 * @warning reset() invalidates all objects allocated from the arena.
 *          Destructors are not called. Therefore, objects allocated in this
 *          arena must not own external resources and should be treated as
 *          trivially destructible runtime data.
 */
class cMemArena
{
private:
    /**
     * @brief Pointer to the beginning of the managed memory block.
     */
    uint8_t* memory = nullptr;

    /**
     * @brief Total size of the managed memory block in bytes.
     */
    size_t capacity = 0;

    /**
     * @brief Number of bytes already used inside the memory block.
     */
    size_t used = 0;

    /**
     * @brief Aligns a value upwards to the next multiple of alignment.
     *
     * This helper is used to ensure that objects created in the arena are placed
     * at addresses that satisfy their required alignment.
     *
     * @param value Value to align.
     * @param alignment Required alignment. Must be a power of two.
     * @return Aligned value.
     */
    static constexpr size_t align_up(size_t value, size_t alignment);

public:
    /**
     * @brief Creates an arena over a caller-provided memory block.
     *
     * The arena starts empty and will allocate objects from the given buffer.
     * The buffer may be located in static memory, on the stack, or on the heap.
     *
     * @param buffer Pointer to the memory block used by the arena.
     * @param buffer_size Size of the memory block in bytes.
     */
    cMemArena(void* buffer, size_t buffer_size);

    /**
     * @brief Resets the arena to its initial empty state.
     *
     * After calling this function, all previously allocated objects are
     * invalid. The memory is not cleared and destructors are not called.
     *
     * This operation is constant-time.
     */
    void reset();
    /** Checked absolute-address alignment. Setup only; nullptr on exhaustion. */
    void* allocate(size_t bytes, size_t alignment) noexcept;

    /**
     * @brief Creates an object inside the arena.
     *
     * The object is constructed in-place using placement new. The arena advances
     * its internal allocation pointer by the aligned size of the object.
     *
     * @tparam T Type of object to create.
     * @tparam Args Constructor argument types.
     * @param args Arguments forwarded to the constructor of T.
     * @return Pointer to the created object, or nullptr if the arena does not
     *         have enough remaining memory.
     *
     * @warning Objects created this way are not destroyed individually. A later
     *          reset() only invalidates them logically and does not call their
     *          destructors.
     */
    template<typename T, typename... Args>
    T* create(Args&&... args);

    /**
     * @brief Returns the number of bytes currently used by the arena.
     *
     * This includes alignment padding between allocated objects.
     *
     * @return Used memory in bytes.
     */
    size_t get_used() const;

    /**
     * @brief Returns the total capacity of the arena.
     *
     * @return Arena capacity in bytes.
     */
    size_t get_capacity() const;

    /**
     * @brief Returns the number of bytes still available in the arena.
     *
     * @return Remaining free memory in bytes.
     */
    size_t get_free() const;
};

} // namespace nsLuna_MEM

#include "cMemArena.tpp"



#endif /* INC_CMEMARENA_HPP_ */
