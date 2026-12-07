if(CONFIG_NEXUS_TRACKPAD)
  zephyr_library()
  # ZMK's own headers (zmk/event_manager.h, zmk/pointing/...) live in the app,
  # not on Zephyr's include path: a module library has to add them.
  zephyr_library_include_directories(${APPLICATION_SOURCE_DIR}/include)
  zephyr_library_sources(src/trackpad.c src/gestures.c)
  zephyr_library_sources_ifdef(CONFIG_NEXUS_TOUCHPAD_UI src/ui.c)
endif()
