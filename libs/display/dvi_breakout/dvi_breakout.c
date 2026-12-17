#include "display.h"

#include "../../storage/pins.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/psram.h"
#include "hardware/structs/bus_ctrl.h"
#include "hardware/structs/hstx_ctrl.h"
#include "hardware/structs/hstx_fifo.h"
#include "hardware/xip_cache.h"
#include "pico/platform.h"
#include "pico/stdlib.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DISPLAY_WIDTH 320u
#define DISPLAY_HEIGHT 240u

#define TMDS_CTRL_00 0x354u
#define TMDS_CTRL_01 0x0abu
#define TMDS_CTRL_10 0x154u
#define TMDS_CTRL_11 0x2abu

#define SYNC_V0_H0                                                            \
  (TMDS_CTRL_00 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V0_H1                                                            \
  (TMDS_CTRL_01 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V1_H0                                                            \
  (TMDS_CTRL_10 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V1_H1                                                            \
  (TMDS_CTRL_11 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))

#define MODE_H_FRONT_PORCH 16u
#define MODE_H_SYNC_WIDTH 96u
#define MODE_H_BACK_PORCH 48u
#define MODE_H_ACTIVE_PIXELS 640u

#define MODE_V_FRONT_PORCH 10u
#define MODE_V_SYNC_WIDTH 2u
#define MODE_V_BACK_PORCH 33u
#define MODE_V_ACTIVE_LINES 480u
#define MODE_V_BLANK_LINES                                                   \
  (MODE_V_FRONT_PORCH + MODE_V_SYNC_WIDTH + MODE_V_BACK_PORCH)
#define MODE_V_TOTAL_LINES (MODE_V_BLANK_LINES + MODE_V_ACTIVE_LINES)

#define HSTX_CMD_RAW (0x0u << 12)
#define HSTX_CMD_RAW_REPEAT (0x1u << 12)
#define HSTX_CMD_TMDS (0x2u << 12)
#define HSTX_CMD_NOP (0xfu << 12)

#define DVI_DMA_IRQ_INDEX 1u
#define DVI_HSTX_CLOCK_HZ 125000000u
#define DVI_FRAMEBUFFER_BYTES                                                  \
  ((size_t)DISPLAY_WIDTH * (size_t)DISPLAY_HEIGHT * sizeof(uint16_t))
#define DVI_FRAMEBUFFER_WORDS (DVI_FRAMEBUFFER_BYTES / sizeof(uint32_t))
#define DVI_PSRAM_CACHED_BASE ((uintptr_t)0x11000000u)
#define DVI_PSRAM_UNCACHED_BASE ((uintptr_t)0x15000000u)
#define DVI_PSRAM_XIP_OFFSET ((uintptr_t)0x01000000u)

_Static_assert((DVI_FRAMEBUFFER_BYTES % sizeof(uint32_t)) == 0u,
               "The DVI framebuffer must contain a whole number of words");

/* Keep these command lists in RAM. Their padding prevents a command-only DMA
 * block from completing faster than the interrupt handler can reload it. */
static uint32_t vblank_line_vsync_off[] = {
    HSTX_CMD_RAW_REPEAT | MODE_H_FRONT_PORCH,
    SYNC_V1_H1,
    HSTX_CMD_RAW_REPEAT | MODE_H_SYNC_WIDTH,
    SYNC_V1_H0,
    HSTX_CMD_RAW_REPEAT | (MODE_H_BACK_PORCH + MODE_H_ACTIVE_PIXELS),
    SYNC_V1_H1,
    HSTX_CMD_NOP,
};

static uint32_t vblank_line_vsync_on[] = {
    HSTX_CMD_RAW_REPEAT | MODE_H_FRONT_PORCH,
    SYNC_V0_H1,
    HSTX_CMD_RAW_REPEAT | MODE_H_SYNC_WIDTH,
    SYNC_V0_H0,
    HSTX_CMD_RAW_REPEAT | (MODE_H_BACK_PORCH + MODE_H_ACTIVE_PIXELS),
    SYNC_V0_H1,
    HSTX_CMD_NOP,
};

static uint32_t vactive_line[] = {
    HSTX_CMD_RAW_REPEAT | MODE_H_FRONT_PORCH,
    SYNC_V1_H1,
    HSTX_CMD_NOP,
    HSTX_CMD_RAW_REPEAT | MODE_H_SYNC_WIDTH,
    SYNC_V1_H0,
    HSTX_CMD_NOP,
    HSTX_CMD_RAW_REPEAT | MODE_H_BACK_PORCH,
    SYNC_V1_H1,
    HSTX_CMD_TMDS | MODE_H_ACTIVE_PIXELS,
};

static uint16_t scanline_buffers[2][MODE_H_ACTIVE_PIXELS]
    __attribute__((aligned(4)));
static const uint16_t *active_framebuffer;
static const uint16_t *psram_scanout_framebuffer;
static uint32_t *psram_dma_framebuffer;

static uint dma_ping;
static uint dma_pong;
static uint dma_framebuffer_copy;
static bool completed_channel_is_pong;
static uint v_scanline;
static bool vactive_cmdlist_posted;
static uint prepared_scanline_buffer;
static bool display_initialized;
static bool scanout_started;

static void set_debug_stage(volatile uint32_t *debug_stage, uint32_t stage) {
  if (debug_stage != NULL)
    *debug_stage = stage;
}

static void __scratch_x("dvi") prepare_scanline(uint output_line,
                                                 uint buffer_index) {
  uint16_t *destination = scanline_buffers[buffer_index];
  const uint16_t *framebuffer =
      __atomic_load_n(&active_framebuffer, __ATOMIC_ACQUIRE);

  if (framebuffer == NULL) {
    for (uint x = 0; x < MODE_H_ACTIVE_PIXELS; ++x)
      destination[x] = 0;
    return;
  }

  const uint16_t *source =
      framebuffer + (output_line >> 1u) * DISPLAY_WIDTH;
  for (uint x = 0; x < DISPLAY_WIDTH; ++x) {
    uint16_t pixel = source[x];
    destination[x * 2u] = pixel;
    destination[x * 2u + 1u] = pixel;
  }
}

static void __scratch_x("dvi") dvi_dma_irq_handler(void) {
  uint channel_number = completed_channel_is_pong ? dma_pong : dma_ping;
  dma_channel_hw_t *channel = &dma_hw->ch[channel_number];

  dma_irqn_acknowledge_channel(DVI_DMA_IRQ_INDEX, channel_number);
  completed_channel_is_pong = !completed_channel_is_pong;

  if (v_scanline == 0u) {
    /* The final active line uses buffer 1, so buffer 0 is already safe to
     * refresh while the first vertical-blank line is queued. */
    prepare_scanline(0u, 0u);
    prepared_scanline_buffer = 0u;
  }

  if (v_scanline >= MODE_V_FRONT_PORCH &&
      v_scanline < MODE_V_FRONT_PORCH + MODE_V_SYNC_WIDTH) {
    channel->read_addr = (uintptr_t)vblank_line_vsync_on;
    channel->transfer_count = count_of(vblank_line_vsync_on);
  } else if (v_scanline < MODE_V_BLANK_LINES) {
    channel->read_addr = (uintptr_t)vblank_line_vsync_off;
    channel->transfer_count = count_of(vblank_line_vsync_off);
  } else if (!vactive_cmdlist_posted) {
    channel->read_addr = (uintptr_t)vactive_line;
    channel->transfer_count = count_of(vactive_line);
    vactive_cmdlist_posted = true;
  } else {
    uint output_line = v_scanline - MODE_V_BLANK_LINES;
    channel->read_addr =
        (uintptr_t)scanline_buffers[prepared_scanline_buffer];
    channel->transfer_count = MODE_H_ACTIVE_PIXELS / 2u;
    vactive_cmdlist_posted = false;

    /* An even output line and the following odd line use the same source row.
     * After the odd line has been queued, build the next doubled scanline in
     * the other buffer while DMA transmits the current one. */
    if ((output_line & 1u) != 0u && output_line + 1u < MODE_V_ACTIVE_LINES) {
      uint next_buffer = prepared_scanline_buffer ^ 1u;
      prepare_scanline(output_line + 1u, next_buffer);
      prepared_scanline_buffer = next_buffer;
    }
  }

  if (!vactive_cmdlist_posted)
    v_scanline = (v_scanline + 1u) % MODE_V_TOTAL_LINES;
}

static void configure_hstx_output_pair(uint lane, uint positive_pin,
                                       uint negative_pin) {
  uint32_t lane_data_select =
      (lane * 10u) << HSTX_CTRL_BIT0_SEL_P_LSB |
      (lane * 10u + 1u) << HSTX_CTRL_BIT0_SEL_N_LSB;
  uint positive_output = positive_pin - DVI_HSTX_FIRST_PIN;
  uint negative_output = negative_pin - DVI_HSTX_FIRST_PIN;

  hstx_ctrl_hw->bit[positive_output] = lane_data_select;
  hstx_ctrl_hw->bit[negative_output] =
      lane_data_select | HSTX_CTRL_BIT0_INV_BITS;
}

static void configure_hstx(void) {
  hstx_ctrl_hw->csr = 0;

  /* The application framebuffer is conventional RGB565. Each 16-bit encoded
   * shift sends one pixel: lane 0 = blue, lane 1 = green, lane 2 = red. */
  hstx_ctrl_hw->expand_tmds =
      4u << HSTX_CTRL_EXPAND_TMDS_L2_NBITS_LSB |
      8u << HSTX_CTRL_EXPAND_TMDS_L2_ROT_LSB |
      5u << HSTX_CTRL_EXPAND_TMDS_L1_NBITS_LSB |
      3u << HSTX_CTRL_EXPAND_TMDS_L1_ROT_LSB |
      4u << HSTX_CTRL_EXPAND_TMDS_L0_NBITS_LSB |
      29u << HSTX_CTRL_EXPAND_TMDS_L0_ROT_LSB;
  hstx_ctrl_hw->expand_shift =
      2u << HSTX_CTRL_EXPAND_SHIFT_ENC_N_SHIFTS_LSB |
      16u << HSTX_CTRL_EXPAND_SHIFT_ENC_SHIFT_LSB |
      1u << HSTX_CTRL_EXPAND_SHIFT_RAW_N_SHIFTS_LSB |
      0u << HSTX_CTRL_EXPAND_SHIFT_RAW_SHIFT_LSB;

  for (uint output = 0; output <= DVI_HSTX_LAST_PIN - DVI_HSTX_FIRST_PIN;
       ++output)
    hstx_ctrl_hw->bit[output] = 0;

  hstx_ctrl_hw->bit[DVI_TXC_POS_PIN - DVI_HSTX_FIRST_PIN] =
      HSTX_CTRL_BIT0_CLK_BITS;
  hstx_ctrl_hw->bit[DVI_TXC_NEG_PIN - DVI_HSTX_FIRST_PIN] =
      HSTX_CTRL_BIT0_CLK_BITS | HSTX_CTRL_BIT0_INV_BITS;
  configure_hstx_output_pair(0u, DVI_TX0_POS_PIN, DVI_TX0_NEG_PIN);
  configure_hstx_output_pair(1u, DVI_TX1_POS_PIN, DVI_TX1_NEG_PIN);
  configure_hstx_output_pair(2u, DVI_TX2_POS_PIN, DVI_TX2_NEG_PIN);

  for (uint pin = DVI_HSTX_FIRST_PIN; pin <= DVI_HSTX_LAST_PIN; ++pin)
    gpio_set_function(pin, GPIO_FUNC_HSTX);
}

static void configure_dma_channel(uint channel, uint chain_to) {
  dma_channel_config config = dma_channel_get_default_config(channel);
  channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
  channel_config_set_read_increment(&config, true);
  channel_config_set_write_increment(&config, false);
  channel_config_set_chain_to(&config, chain_to);
  channel_config_set_dreq(&config, DREQ_HSTX);
  channel_config_set_high_priority(&config, true);

  dma_channel_configure(channel, &config, &hstx_fifo_hw->fifo,
                        vblank_line_vsync_off,
                        count_of(vblank_line_vsync_off), false);
}

static void configure_framebuffer_copy_dma(void) {
  dma_channel_config config =
      dma_channel_get_default_config(dma_framebuffer_copy);
  channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
  channel_config_set_read_increment(&config, true);
  channel_config_set_write_increment(&config, true);
  channel_config_set_dreq(&config, DREQ_FORCE);
  channel_config_set_high_priority(&config, false);

  dma_channel_configure(dma_framebuffer_copy, &config, psram_dma_framebuffer,
                        NULL, DVI_FRAMEBUFFER_WORDS, false);
}

void display_init(const e3d_IHardware *hardware) {
  (void)hardware;

  active_framebuffer = NULL;
  psram_scanout_framebuffer = NULL;
  psram_dma_framebuffer = NULL;
  display_initialized = false;
  scanout_started = false;

  if (!psram_is_available() || psram_get_size() < DVI_FRAMEBUFFER_BYTES)
    panic("DVI requires at least %u bytes of initialized PSRAM",
          (unsigned int)DVI_FRAMEBUFFER_BYTES);

  /* The cached and uncached XIP aliases address the same PSRAM. DMA writes
   * through the uncached alias so the copy cannot evict executable code from
   * the XIP cache. Scanout uses the cached alias for fast sequential reads. */
  psram_scanout_framebuffer =
      (const uint16_t *)DVI_PSRAM_CACHED_BASE;
  psram_dma_framebuffer = (uint32_t *)DVI_PSRAM_UNCACHED_BASE;

  /* e3d_InitEngine overclocks clk_sys to 300 MHz. Give HSTX its own stable
   * 125 MHz clock, which produces a 250 Mbps DDR stream close to 480p60. */
  (void)clock_configure(clk_hstx, 0u,
                        CLOCKS_CLK_HSTX_CTRL_AUXSRC_VALUE_CLKSRC_PLL_SYS,
                        clock_get_hz(clk_sys), DVI_HSTX_CLOCK_HZ);

  configure_hstx();
  prepare_scanline(0u, 0u);
  prepare_scanline(0u, 1u);

  dma_ping = dma_claim_unused_channel(true);
  dma_pong = dma_claim_unused_channel(true);
  dma_framebuffer_copy = dma_claim_unused_channel(true);
  configure_dma_channel(dma_ping, dma_pong);
  configure_dma_channel(dma_pong, dma_ping);
  configure_framebuffer_copy_dma();

  __atomic_store_n(&display_initialized, true, __ATOMIC_RELEASE);
}

void display_start_scanout(void) {
  if (!__atomic_load_n(&display_initialized, __ATOMIC_ACQUIRE) ||
      __atomic_exchange_n(&scanout_started, true, __ATOMIC_ACQ_REL))
    return;

  prepare_scanline(0u, 0u);
  prepared_scanline_buffer = 0u;
  completed_channel_is_pong = false;
  v_scanline = 2u;
  vactive_cmdlist_posted = false;

  dma_irqn_acknowledge_channel(DVI_DMA_IRQ_INDEX, dma_ping);
  dma_irqn_acknowledge_channel(DVI_DMA_IRQ_INDEX, dma_pong);
  dma_irqn_set_channel_enabled(DVI_DMA_IRQ_INDEX, dma_ping, true);
  dma_irqn_set_channel_enabled(DVI_DMA_IRQ_INDEX, dma_pong, true);
  irq_set_exclusive_handler(DMA_IRQ_1, dvi_dma_irq_handler);
  irq_set_priority(DMA_IRQ_1, PICO_HIGHEST_IRQ_PRIORITY);
  irq_set_enabled(DMA_IRQ_1, true);

  bus_ctrl_hw->priority |=
      BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS;

  hstx_ctrl_hw->csr = HSTX_CTRL_CSR_EXPAND_EN_BITS |
                      5u << HSTX_CTRL_CSR_CLKDIV_LSB |
                      5u << HSTX_CTRL_CSR_N_SHIFTS_LSB |
                      2u << HSTX_CTRL_CSR_SHIFT_LSB | HSTX_CTRL_CSR_EN_BITS;
  dma_channel_start(dma_ping);
}

bool display_present_framebuffer(const uint16_t *framebuffer,
                                 volatile uint32_t *debug_stage,
                                 volatile uint32_t *debug_line) {
  if (framebuffer == NULL)
    return false;

  set_debug_stage(debug_stage, 110u);
  if (debug_line != NULL)
    *debug_line = 0u;

  if (((uintptr_t)framebuffer & (sizeof(uint32_t) - 1u)) != 0u)
    return false;

  /* Keep the only render buffer unchanged until DMA has copied it. Once this
   * function returns, core0 may immediately clear and reuse SRAM while core1
   * continues scanout from PSRAM. With one PSRAM buffer, a copy may still tear
   * if it overlaps the lines currently being scanned. */
  set_debug_stage(debug_stage, 140u);
  dma_channel_set_read_addr(dma_framebuffer_copy, framebuffer, false);
  dma_channel_set_write_addr(dma_framebuffer_copy, psram_dma_framebuffer,
                             false);
  dma_channel_set_trans_count(dma_framebuffer_copy, DVI_FRAMEBUFFER_WORDS,
                              true);
  dma_channel_wait_for_finish_blocking(dma_framebuffer_copy);

  xip_cache_invalidate_range(DVI_PSRAM_XIP_OFFSET, DVI_FRAMEBUFFER_BYTES);
  __atomic_store_n(&active_framebuffer, psram_scanout_framebuffer,
                   __ATOMIC_RELEASE);

  if (debug_line != NULL)
    *debug_line = DISPLAY_HEIGHT;
  set_debug_stage(debug_stage, 160u);
  return true;
}
