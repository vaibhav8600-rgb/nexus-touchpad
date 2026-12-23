/*
 * A touchpad that stops helps itself: a crash, or a screen that no longer
 * draws, restarts it (about a second) where it stood still until someone
 * pressed reset. Why is kept over the restart, if the bootloader leaves that
 * memory alone, and logged after it, twice: a log opened late has missed the
 * first.
 */
#include <soc.h>
#include <zephyr/fatal.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include "watch.h"

LOG_MODULE_REGISTER(watch, LOG_LEVEL_INF);

#define LOOK_S 5
#define STUCK 3 /* looks: 15 to 20 s without drawing, where the longest page takes one */
#define MAGIC 0x4E585754
#define SCREEN 0xFF /* no crash: the screen stopped */

/*
 * After a flash the bootloader jumps into the firmware without a reset, and
 * what it leaves behind (its USB was running) could stop that first start: a
 * blank screen, or one that froze later. It begins with the reset button, as
 * a flash does, so after that button there is one real restart, before
 * anything else runs.
 *
 * The button's flag is cleared first, or it would restart for ever: a restart
 * does not clear it, and SREQ cannot tell the second start from the first,
 * the chip's own start-up code (errata 136) drops it while the flag is set.
 */
static int clean_start(void) {
#if IS_ENABLED(CONFIG_SOC_SERIES_NRF52X)
    if (NRF_POWER->RESETREAS & POWER_RESETREAS_RESETPIN_Msk) {
        NRF_POWER->RESETREAS = UINT32_MAX; /* a one clears */
        NVIC_SystemReset();
    }
#endif
    return 0;
}
SYS_INIT(clean_start, PRE_KERNEL_1, 0);

/* Not cleared by a restart. */
static __noinit struct {
    uint32_t magic, reason, pc, lr, up_s, page;
} last;

static struct k_work_q *ui;
static const uint8_t *shown;
static atomic_t unanswered; /* looks since the screen's thread last had time */

static void end(uint32_t reason, uint32_t pc, uint32_t lr) {
    last.reason = reason;
    last.pc = pc;
    last.lr = lr;
    last.up_s = k_uptime_get_32() / MSEC_PER_SEC;
    last.page = shown ? *shown : 0;
    last.magic = MAGIC;
    sys_reboot(SYS_REBOOT_WARM);
}

/* In place of Zephyr's, which stops everything until a reset. */
void k_sys_fatal_error_handler(unsigned int reason, const struct arch_esf *esf) {
    end(reason, esf ? esf->basic.pc : 0, esf ? esf->basic.lr : 0);
    CODE_UNREACHABLE;
}

static void answer_fn(struct k_work *work) {
    atomic_clear(&unanswered);
}
static K_WORK_DEFINE(answer, answer_fn);

/* By way of the system's queue: the touches are read there, it has to live
 * as well. */
static void ask_fn(struct k_work *work) {
    k_work_submit_to_queue(ui, &answer);
}
static K_WORK_DEFINE(ask, ask_fn);

/* From the clock's interrupt: no thread that is stuck can hold it up. */
static void look_fn(struct k_timer *timer) {
    static uint8_t told;

    if (last.magic == MAGIC && told < 2) {
        if (last.reason == SCREEN) {
            LOG_ERR("restarted: the screen stopped on page %u, up %u s", last.page, last.up_s);
        } else {
            LOG_ERR("restarted: crash %u at 0x%x from 0x%x, page %u, up %u s", last.reason,
                    last.pc, last.lr, last.page, last.up_s);
        }
        if (++told == 2) {
            last.magic = 0;
        }
    }
    if (atomic_inc(&unanswered) >= STUCK) {
        end(SCREEN, 0, 0);
    }
    k_work_submit(&ask);
}
static K_TIMER_DEFINE(look, look_fn, NULL);

void watch_start(struct k_work_q *q, const uint8_t *page) {
    ui = q;
    shown = page;
    k_timer_start(&look, K_SECONDS(LOOK_S), K_SECONDS(LOOK_S));
}
