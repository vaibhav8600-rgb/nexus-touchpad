if(CONFIG_NEXUS_TRACKPAD OR CONFIG_NEXUS_INPUT_PROCESSOR_KEYS)
  zephyr_library()
  # ZMK's own headers (zmk/event_manager.h, zmk/pointing/...) live in the app,
  # not on Zephyr's include path: a module library has to add them.
  zephyr_library_include_directories(${APPLICATION_SOURCE_DIR}/include)
  # Speed over size here: the screen's pixel loops are the hot path, and
  # ZMK builds everything else for size (-Os).
  zephyr_library_compile_options(-O2)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_TRACKPAD src/trackpad.c src/gestures.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_TOUCHPAD_UI src/ui.c src/shortcuts.c src/keys.c
                               src/deck.c src/deck_text.c src/watch.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_TOUCHPAD_EDITOR_BLE src/editor_ble.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_TOUCHPAD_USB_DIRECT src/usb_direct.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_TOUCHPAD_BLE_DIRECT src/ble_direct.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_INPUT_PROCESSOR_USB_GATE src/ip_usb_gate.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_BEHAVIOR_HOST_INFO src/host_info.c)
  # The dongle's side: presses the keys the touchpad sends.
  zephyr_library_sources_ifdef(CONFIG_NEXUS_INPUT_PROCESSOR_KEYS src/ip_keys.c)
endif()
