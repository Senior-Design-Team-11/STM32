#ifndef RF_TEST_H
#define RF_TEST_H

/*
 * RF bring-up from the laptop, over SWD (the scanner PCB has no UART/USB data path).
 *
 * The firmware keeps one struct in RAM, g_rftest. tools/rftest.sh writes a command
 * into it with STM32_Programmer_CLI (hot-plug: no reset, no halt) and reads the
 * status back. Nothing RF happens unless a command is sent.
 *
 * Handshake: the laptop writes arg, then cmd (non-zero). The main loop runs the
 * command, fills in result/status, increments cmd_count and sets cmd back to 0.
 */

#include <stdint.h>

#define RFTEST_MAGIC    0x52465453u   /* "RFTS" */
#define RFTEST_VERSION  3u

typedef enum {
    RFTEST_CMD_NONE      = 0,
    RFTEST_CMD_PLL_ON    = 1,   /* arg = frequency in kHz (0 = 915000) */
    RFTEST_CMD_PLL_OFF   = 2,   /* also turns the amplifier off */
    RFTEST_CMD_TX_ON     = 3,   /* arg = attenuation in 0.25 dB (clamped to the safety minimum) */
    RFTEST_CMD_TX_OFF    = 4,
    RFTEST_CMD_ATTEN     = 5,   /* arg = attenuation in 0.25 dB */
    RFTEST_CMD_FREQ      = 6,   /* arg = frequency in kHz */
    RFTEST_CMD_CAPTURE   = 7,   /* arg = number of 10 ms blocks, 1..6 (0 = 4). Result in g_ctrlf_capture */
    RFTEST_CMD_SWEEP     = 8,   /* ranging sweep, PLL on. arg = hops | first ch << 8 | last ch << 16
                                   (0 = 20 hops spread over channels 0..49). Result in g_ctrlf_capture */
    RFTEST_CMD_LOCATE_START = 9, /* live direction finding (PLL + amplifier on). Log in g_ctrlf_capture.
                                    arg = 0: 4 channels over the band; arg = kHz: that frequency only */
    RFTEST_CMD_LOCATE_STOP  = 10,
    RFTEST_CMD_ALL_OFF   = 99,
} RfTest_Cmd;

/* result codes */
#define RFTEST_ERR_DEV_ACTIVE   (-11)   /* return to Home for external RF commands */
#define RFTEST_OK               0
#define RFTEST_ERR_UNKNOWN_CMD  (-1)
#define RFTEST_ERR_BAD_ARG      (-2)
#define RFTEST_ERR_PLL_TIMEOUT  (-3)    /* programmed, but PLL_LOCK never went high */
#define RFTEST_ERR_PLL_OFF      (-4)    /* command needs the PLL on first */
#define RFTEST_ERR_NOT_LOCKED   (-5)    /* refused to transmit: PLL not locked */
#define RFTEST_ERR_BUS          (-6)    /* SPI3 write failed */
#define RFTEST_ERR_NOT_READY    (-7)    /* feature not written yet */
#define RFTEST_ERR_ADC          (-8)    /* AD7380 didn't answer (see adc_readback) */
#define RFTEST_ERR_CAPTURE_FULL (-9)    /* capture buffer full */
#define RFTEST_ERR_TX_OFF       (-10)   /* command needs the amplifier on */

/* state bits */
#define RFTEST_ST_PLL_POWERED   (1u << 0)
#define RFTEST_ST_PLL_LOCKED    (1u << 1)   /* live PLL_LOCK pin */
#define RFTEST_ST_PA_ON         (1u << 2)
#define RFTEST_ST_TX_TIMED_OUT  (1u << 3)   /* amplifier was turned off by the safety timer / lock loss */

/* 96 bytes, 32-byte aligned, so cache maintenance covers it exactly. Field offsets
 * are fixed: tools/rftest.sh reads them by offset. Don't reorder. */
typedef struct {
    uint32_t magic;          /*  0 */
    uint32_t version;        /*  4 */
    uint32_t cmd;            /*  8  written by the laptop */
    uint32_t arg;            /* 12  written by the laptop */
    uint32_t cmd_count;      /* 16  commands completed */
    int32_t  result;         /* 20  result of the last command */
    uint32_t last_cmd;       /* 24 */
    uint32_t state;          /* 28  RFTEST_ST_* */
    uint32_t rf_khz;         /* 32  locked frequency, 0 if not locked */
    uint32_t atten_qdb;      /* 36  attenuator setting */
    uint32_t fwd_det_raw;    /* 40  FWD_DET ADC reading (0..4095), updated ~10x/s */
    uint32_t tx_ms_left;     /* 44  until the amplifier safety timeout */
    uint32_t heartbeat;      /* 48  main-loop passes; changes if the firmware is running */
    uint32_t min_atten_qdb;  /* 52  RF_TX_MIN_ATTEN_QDB compiled in */
    uint32_t capture_records;/* 56  records in the last capture */
    uint32_t adc_late;       /* 60  samples that overran their 2 us slot in the last capture */
    uint32_t adc_readback;   /* 64  AD7380 CONFIGURATION2 readback (expect 0x?100) */
    uint32_t capture_bytes;  /* 68  bytes used in g_ctrlf_capture */
    uint32_t adc_ns_per_sample; /* 72  measured time per sample in the last capture (budget 2000) */
    uint32_t locate_state;   /* 76  bits 0..7: locate_state_t (0 off, 1 searching, 2 tracking, 3 bearing);
                                    bits 16..31: phase on the strongest channel, degrees (int16) */
    uint32_t locate_count;   /* 80  readings logged */
    int32_t  locate_heading_cdeg; /* 84  last IMU heading, 0.01 deg */
    int32_t  locate_bearing_cdeg; /* 88  bearing to the tag, 0.01 deg, -1 = none yet */
    uint32_t locate_strength_uv;  /* 92  last combined tag strength, microvolts */
} RfTest_Mailbox;

extern RfTest_Mailbox g_rftest;

void RfTest_Init(void);

/* Call every main-loop pass. Cheap when there's nothing to do. */
void RfTest_Poll(void);

#endif
