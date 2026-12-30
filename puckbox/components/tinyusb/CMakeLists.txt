# TinyUSB device stack, fetched by setup.sh.
set(src "${CMAKE_CURRENT_LIST_DIR}/../../_deps/tinyusb/src")
idf_component_register(
  SRCS "${src}/tusb.c" "${src}/common/tusb_fifo.c" "${src}/device/usbd.c" "${src}/device/usbd_control.c"
       "${src}/class/hid/hid_device.c" "${src}/class/vendor/vendor_device.c"
       "${src}/portable/synopsys/dwc2/dcd_dwc2.c" "${src}/portable/synopsys/dwc2/dwc2_common.c"
  INCLUDE_DIRS "${src}" "../../console"
  REQUIRES freertos soc esp_hw_support esp_mm)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error)
