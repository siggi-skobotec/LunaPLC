/**
 * @file cvDeSABReceiveService.cpp
 * @brief Default receive-buffer implementation for Luna DeSAB services.
 */

#include "cvDeSABReceiveService.hpp"


namespace nsDeSAB
{

/* Reserve the built-in slot before exposing its address to the manager. */
cPackage* cvDeSABReceiveService::tryReserveReceiveBuffer() noexcept
{
    if (default_buffer_reserved_)
    {
        return nullptr;
    }

    /* Remove stale content and local lifecycle data from the previous use. */
    default_receive_buffer_.reset();
    default_buffer_reserved_ = true;

    return &default_receive_buffer_;
}


/* Return the default slot to the service-local pool after deferred handling. */
void cvDeSABReceiveService::releaseDefaultReceiveBuffer() noexcept
{
    if (!default_buffer_reserved_)
    {
        return;
    }

    default_receive_buffer_.reset();
    default_buffer_reserved_ = false;
}

} // namespace nsDeSAB
