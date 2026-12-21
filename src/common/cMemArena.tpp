#ifndef INC_CMEMARENA_TPP_
#define INC_CMEMARENA_TPP_

#include <new>


/**
 * @warning reset() invalidates all objects allocated from the arena.
 *          Destructors are not called. Therefore, objects allocated in this
 *          arena must not own external resources and should be treated as
 *          trivially destructible runtime data.
 */
template<typename T, typename... Args>
T* nsLuna_MemArena::cMemArena::create(Args&&... args)
{

    void* place = allocate(sizeof(T), alignof(T));
    if (!place) return nullptr;
    return new (place) T(static_cast<Args&&>(args)...);
}

constexpr size_t nsLuna_MemArena::cMemArena::align_up(size_t value, size_t alignment)
{
    return (value + alignment - 1U) & ~(alignment - 1U);
}

#endif