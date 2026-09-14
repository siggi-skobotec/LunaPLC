target_sources(app PRIVATE
    USBService.cpp
    USBTrace.cpp
    cLunaLogBackend.cpp
    cUart.cpp
    cUartE31b.cpp
)
if(CONFIG_LUNA_USB_TRACE)
  include(${CMAKE_CURRENT_LIST_DIR}/usb_trace_sources.cmake)
  zephyr_link_libraries(-Wl,--wrap=usbd_ep_enqueue -Wl,--wrap=udc_submit_ep_event -Wl,--wrap=udc_submit_event)
endif()
