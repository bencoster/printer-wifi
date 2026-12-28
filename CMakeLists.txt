cmake_minimum_required(VERSION 3.20)
# Build the C runtime in, so the programs need nothing installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
project(printerwifi C)
set(CMAKE_C_STANDARD 11)
add_compile_options(-Wall -Wextra -Wno-missing-field-initializers)
# Leave the folders of the PC it was built on out of the programs.
add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
add_link_options("LINKER:/pdbaltpath:%_PDB%")
add_compile_definitions(UNICODE _UNICODE _WIN32_WINNT=0x0A00)
enable_testing()

# Unmodified Linux driver files, compiled against engine/linux_shim.
file(GLOB RTW88_SOURCES CONFIGURE_DEPENDS third_party/rtw88/*.c)
add_library(linux_shim STATIC engine/linux_shim/shim.c engine/linux_shim/wifi.c)
target_include_directories(linux_shim PUBLIC engine/linux_shim)
target_compile_options(linux_shim PUBLIC -std=gnu11 -mno-ms-bitfields)
target_compile_definitions(linux_shim PUBLIC _CRT_SECURE_NO_WARNINGS)
target_link_libraries(linux_shim PUBLIC bcrypt)
add_library(rtw88 STATIC ${RTW88_SOURCES})
target_include_directories(rtw88 PUBLIC third_party/rtw88)
target_compile_options(rtw88 PRIVATE -Wno-everything -Werror=implicit-function-declaration
  -Werror=int-conversion -Werror=incompatible-pointer-types -Werror=return-type)
target_link_libraries(rtw88 PUBLIC linux_shim)

# Unmodified hostapd files: WPS, and the parts of EAP it needs.
file(GLOB_RECURSE HOSTAP_SOURCES CONFIGURE_DEPENDS third_party/hostap/src/*.c)
# Built through engine/ap/hostap_bignum.c and hostap_time.c.
list(FILTER HOSTAP_SOURCES EXCLUDE REGEX "(tls/.*|os_win32)\\.c$")
add_library(hostap STATIC ${HOSTAP_SOURCES} third_party/hostap/wlantest/ccmp.c engine/ap/hostap_bignum.c engine/ap/hostap_time.c)
target_include_directories(hostap PUBLIC third_party/hostap/src third_party/hostap/src/utils PRIVATE third_party/hostap/src/tls)
target_compile_options(hostap PUBLIC -std=gnu11 "SHELL:-include \"${CMAKE_SOURCE_DIR}/engine/ap/hostap_config.h\""
  PRIVATE -Wno-everything -Werror=implicit-function-declaration -Werror=int-conversion
  -Werror=incompatible-pointer-types -Werror=return-type)
target_compile_definitions(hostap PUBLIC _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
target_link_libraries(hostap PUBLIC ws2_32 advapi32 user32)

# The access point, over radio.h.
add_library(ap STATIC engine/ap/wps_ap.c engine/ap/mlme.c engine/ap/wps_reg.c engine/ap/beacon.c
  engine/ap/wpa.c engine/ap/data.c)
target_compile_options(ap PRIVATE -Wno-unused-parameter -Wno-address-of-packed-member -Wno-sign-compare)
target_link_libraries(ap PUBLIC hostap net)

add_library(chip STATIC engine/radio/reg_io.c engine/radio/chip_power.c engine/radio/efuse.c)
add_library(rx_split STATIC engine/radio/rx_split.c)
add_library(usb STATIC engine/usb/usb_dev.c)
target_link_libraries(usb PUBLIC setupapi winusb ole32)

add_library(radio STATIC engine/radio/radio.c engine/radio/rtw_glue.c engine/radio/rtw_ap.c engine/radio/led_pattern.c engine/radio/firmware.c)
target_compile_options(radio PRIVATE -Wno-sign-compare -Wno-unused-parameter -Wno-address-of-packed-member)
target_link_libraries(radio PUBLIC rtw88 rx_split usb)

add_executable(radio_scan engine/tools/radio_scan.c engine/ap/beacon.c)
target_link_libraries(radio_scan PRIVATE radio)
add_executable(radio_probe engine/tools/radio_probe.c)
target_link_libraries(radio_probe PRIVATE chip usb)
add_executable(driverctl engine/tools/driverctl.c)
target_link_libraries(driverctl PRIVATE setupapi newdev advapi32)

add_executable(test_radio_m0 engine/tests/radio/test_radio_m0.c)
target_link_libraries(test_radio_m0 PRIVATE chip)
add_test(NAME radio_m0 COMMAND test_radio_m0)
add_executable(test_radio_m1 engine/tests/radio/test_radio_m1.c engine/ap/beacon.c)
target_link_libraries(test_radio_m1 PRIVATE linux_shim rx_split)
add_test(NAME radio_m1 COMMAND test_radio_m1)
add_executable(test_rtw_tables engine/tests/radio/test_rtw_tables.c)
target_compile_options(test_rtw_tables PRIVATE -Wno-everything)
target_link_libraries(test_rtw_tables PRIVATE radio)
add_test(NAME rtw_tables COMMAND test_rtw_tables)
add_executable(led_demo engine/tools/led_demo.c)
target_link_libraries(led_demo PRIVATE radio)
add_executable(test_led engine/tests/radio/test_led.c)
target_link_libraries(test_led PRIVATE radio)
add_test(NAME led COMMAND test_led)
add_executable(ap_beacon engine/tools/ap_beacon.c engine/ap/beacon.c)
target_link_libraries(ap_beacon PRIVATE radio)
add_executable(wps_setup engine/tools/wps_setup.c engine/tools/own_key.c)
target_link_libraries(wps_setup PRIVATE ap radio bcrypt crypt32)
target_compile_definitions(wps_setup PRIVATE _CRT_SECURE_NO_WARNINGS)
add_executable(private_net engine/tools/private_net.c engine/tools/own_key.c)
target_link_libraries(private_net PRIVATE ap radio bcrypt crypt32)
target_compile_definitions(private_net PRIVATE _CRT_SECURE_NO_WARNINGS)
# What the tray app starts. It speaks JSON lines on stdin and stdout.
add_executable(printerwifi-engine engine/tools/engine.c engine/tools/own_key.c)
target_link_libraries(printerwifi-engine PRIVATE ap radio bcrypt crypt32)
target_compile_definitions(printerwifi-engine PRIVATE _CRT_SECURE_NO_WARNINGS)
# Provides its own usb_* functions, so it needs no adapter.
add_executable(test_radio_tx engine/tests/radio/test_radio_tx.c engine/ap/beacon.c)
target_compile_options(test_radio_tx PRIVATE -Wno-everything)
target_link_libraries(test_radio_tx PRIVATE radio)
add_test(NAME radio_tx COMMAND test_radio_tx)
# radio.c alone, with the driver replaced.
add_executable(test_radio_thread engine/tests/radio/test_radio_thread.c engine/radio/radio.c engine/radio/led_pattern.c)
add_test(NAME radio_thread COMMAND test_radio_thread)
add_executable(test_hostap_crypto engine/tests/ap/test_hostap_crypto.c)
target_compile_options(test_hostap_crypto PRIVATE -Wno-everything)
target_link_libraries(test_hostap_crypto PRIVATE hostap)
add_test(NAME hostap_crypto COMMAND test_hostap_crypto)
# Provides its own radio.h functions, so it needs no adapter.
add_executable(test_wps_ap engine/tests/ap/test_wps_ap.c engine/tests/ap/wps_ap_guarded.c)
target_compile_options(test_wps_ap PRIVATE -Wno-everything)
target_link_libraries(test_wps_ap PRIVATE ap)
foreach(i 0 1 2 3 4 5 6 7)
  add_test(NAME wps_ap_${i} COMMAND test_wps_ap ${i})
endforeach()

add_library(net STATIC engine/net/net.c engine/net/mdns.c engine/net/canon.c)
add_executable(test_net engine/tests/net/test_net.c)
target_link_libraries(test_net PRIVATE net)
add_test(NAME net COMMAND test_net)

add_executable(test_private_net engine/tests/ap/test_private_net.c engine/tests/ap/wps_ap_guarded.c
  engine/tests/ap/data_fast.c)
target_compile_options(test_private_net PRIVATE -Wno-everything)
target_link_libraries(test_private_net PRIVATE ap)
foreach(i 0 1 2 3 4)
  add_test(NAME private_net_${i} COMMAND test_private_net ${i})
endforeach()

add_executable(test_own_key engine/tests/test_own_key.c engine/tools/own_key.c)
target_link_libraries(test_own_key PRIVATE bcrypt crypt32)
target_compile_definitions(test_own_key PRIVATE _CRT_SECURE_NO_WARNINGS)
add_test(NAME own_key COMMAND test_own_key)
