if(CONFIG_NEXUS_TOUCHPAD_DISPLAY_TEST)
  zephyr_library()
  zephyr_library_sources(src/display_test.c)
endif()
