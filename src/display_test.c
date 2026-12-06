/*
 * Display bench test: five horizontal bands, top to bottom
 * red, green, blue, white, black.
 *
 * What a wrong result means:
 *   red and blue swapped          -> flip the BGR bit in madctl (0x08)
 *   cyan/magenta/yellow/black/white -> remove color-invert
 *   noise or nothing, backlight on -> SPI/DC/CS/RST wiring
 */

#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/init.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(display_test, LOG_LEVEL_INF);

#define DISPLAY_NODE DT_CHOSEN(zephyr_display)
#define WIDTH DT_PROP(DISPLAY_NODE, width)

/* RGB565, sent MSB first as the panel expects. */
static const uint16_t bands[] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000};

static uint8_t row[WIDTH * 2];

static int display_test(void)
{
    const struct device *dev = DEVICE_DT_GET(DISPLAY_NODE);
    struct display_capabilities caps;

    if (!device_is_ready(dev)) {
        LOG_ERR("display not ready");
        return 0;
    }

    display_get_capabilities(dev, &caps);

    struct display_buffer_descriptor desc = {
        .buf_size = sizeof(row),
        .width = WIDTH,
        .height = 1,
        .pitch = WIDTH,
    };
    int err = 0;

    for (uint16_t y = 0; y < caps.y_resolution && !err; y++) {
        uint16_t c = bands[y * ARRAY_SIZE(bands) / caps.y_resolution];

        for (int x = 0; x < WIDTH; x++) {
            row[2 * x] = c >> 8;
            row[2 * x + 1] = c & 0xFF;
        }
        err = display_write(dev, 0, y, &desc, row);
    }

    display_blanking_off(dev);
    LOG_INF("display test: %ux%u, pixel format 0x%x, write %s", caps.x_resolution,
            caps.y_resolution, caps.current_pixel_format, err ? "FAILED" : "ok");
    return 0;
}

SYS_INIT(display_test, APPLICATION, 99);
