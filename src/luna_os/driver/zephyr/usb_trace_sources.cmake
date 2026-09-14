# SPDX-License-Identifier: Apache-2.0
# Instrument build-local copies; refuse unknown upstream revisions.
function(luna_trace_source target relative digest)
  set(source "${ZEPHYR_BASE}/${relative}")
  file(SHA256 "${source}" actual)
  if(NOT actual STREQUAL digest)
    message(FATAL_ERROR "Review USB diagnostics for changed source: ${relative}")
  endif()
  file(READ "${source}" code)
  get_filename_component(name "${source}" NAME)
  set(preamble "#include <stdint.h>\nextern void luna_usb_trace_marker(unsigned, unsigned, uint32_t);\n")
  if(name STREQUAL "udc_common.c")
    string(APPEND preamble "struct device; struct net_buf;\nextern int __wrap_udc_submit_ep_event(const struct device*, struct net_buf*, int);\n")
    string(REPLACE "udc_submit_ep_event(dev, buf, -ECONNABORTED)" "__wrap_udc_submit_ep_event(dev, buf, -ECONNABORTED)" code "${code}")
    string(REPLACE "udc_submit_ep_event(dev, buf, -ECONNRESET)" "__wrap_udc_submit_ep_event(dev, buf, -ECONNRESET)" code "${code}")
  elseif(name STREQUAL "udc_kinetis.c")
    string(REPLACE "token_pid = bd->get.tok_pid;" "luna_usb_trace_marker(10, ep, status | ((uint32_t)ep_cfg->stat.odd << 8) | ((uint32_t)ep_cfg->stat.busy << 9));\n\tluna_usb_trace_marker(11, ep, bd->bd_fields);\n\ttoken_pid = bd->get.tok_pid;" code "${code}")
    string(REPLACE "usbfsotg_bd_set_ctrl(bd, len, data_ptr, cfg->stat.data1);" "usbfsotg_bd_set_ctrl(bd, len, data_ptr, cfg->stat.data1);\n\tluna_usb_trace_marker(12, cfg->addr, cfg->stat.odd | ((uint32_t)cfg->stat.data1 << 1) | ((uint32_t)len << 16));" code "${code}")
    string(REPLACE "base->ADDR = 0U;" "luna_usb_trace_marker(13, 0, status);\n\t\tbase->ADDR = 0U;" code "${code}")
    string(REPLACE "LOG_DBG(\"Enable ep 0x%02x\", cfg->addr);" "luna_usb_trace_marker(14, cfg->addr, cfg->stat.odd | ((uint32_t)cfg->stat.busy << 1));\n\tLOG_DBG(\"Enable ep 0x%02x\", cfg->addr);" code "${code}")
    string(REPLACE "LOG_DBG(\"Disable ep 0x%02x\", cfg->addr);" "luna_usb_trace_marker(15, cfg->addr, cfg->stat.odd | ((uint32_t)cfg->stat.busy << 1));\n\tLOG_DBG(\"Disable ep 0x%02x\", cfg->addr);" code "${code}")
    string(APPEND code [=[

/* Read-only, bounded snapshot; no driver lock or hardware mutation. */
void luna_usb_trace_driver(uint32_t *out)
{
    const struct device *dev = DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0));
    const struct usbfsotg_config *config = dev->config;
    struct udc_ep_config *cfg = udc_get_ep_cfg(dev, 0x82);
    unsigned key = irq_lock();
    out[0] = cfg->stat.enabled | (cfg->stat.halted << 1) |
             (cfg->stat.data1 << 2) | (cfg->stat.odd << 3) | (cfg->stat.busy << 4);
    out[1] = config->base->ISTAT;
    out[2] = config->base->ERRSTAT;
    out[3] = config->base->CTL;
    out[4] = config->base->STAT;
    out[5] = config->base->ENDPOINT[2].ENDPT;
    out[6] = ((volatile struct usbfsotg_bd *)config->bdt)[10].bd_fields;
    out[7] = ((volatile struct usbfsotg_bd *)config->bdt)[11].bd_fields;
    irq_unlock(key);
}
]=])
  else()
    string(REPLACE "bi = udc_get_buf_info(buf);" "bi = udc_get_buf_info(buf);\n\tluna_usb_trace_marker(16, bi->ep, (uint32_t)err);" code "${code}")
    string(REPLACE "atomic_clear_bit(&data->state, CDC_ACM_TX_FIFO_BUSY);" "atomic_clear_bit(&data->state, CDC_ACM_TX_FIFO_BUSY);\n\tluna_usb_trace_marker(17, cdc_acm_get_bulk_in(c_data), (uint32_t)atomic_get(&data->state));" code "${code}")
    string(APPEND code [=[

void luna_usb_trace_cdc(uint32_t *out)
{
    const struct device *dev = DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
    struct cdc_acm_uart_data *data = dev->data;
    unsigned key = irq_lock();
    out[0] = atomic_get(&data->state);
    out[1] = ring_buf_size_get(data->tx_fifo.rb);
    out[2] = ring_buf_size_get(data->rx_fifo.rb);
    irq_unlock(key);
}
]=])
  endif()
  set(generated "${CMAKE_CURRENT_BINARY_DIR}/usb_trace_generated/${name}")
  file(WRITE "${generated}" "${preamble}${code}")
  get_target_property(sources ${target} SOURCES)
  list(FILTER sources EXCLUDE REGEX "(^|/)${name}$")
  set_property(TARGET ${target} PROPERTY SOURCES "${sources}")
  target_sources(${target} PRIVATE "${generated}")
  get_filename_component(directory "${source}" DIRECTORY)
  target_include_directories(${target} PRIVATE "${directory}")
endfunction()
luna_trace_source(drivers__usb__udc drivers/usb/udc/udc_common.c c1a00e7dbaecef31974765ba69c50653144b32416228d86dc1dac100baf84318)
luna_trace_source(drivers__usb__udc drivers/usb/udc/udc_kinetis.c f8bc1f22b44c0591e1846d0092591e8ef837866939d8804c5dc4234a4fce83fa)
luna_trace_source(subsys__usb__device_next subsys/usb/device_next/class/usbd_cdc_acm.c 74dd26f36e8c469a08e8784bf1cd6278f5f08653f9c7fcdea82d5a04aae2bca1)
