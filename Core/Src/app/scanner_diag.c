#include "main.h"
#include "scanner.h"
#include "dev_measurements.h"
#include "ili9341.h"
#include "scanner_diag.h"
#include "locate.h"
#include "loc_track.h"
#include "bno055.h"
#include "ad7380.h"
#include "lmx2571.h"
#include "rf_tx.h"
#include "pe43711.h"
#include "scanner_hw.h"
#include "bench_link.h"
#include "stream_decode.h"
#include "bench_dsp.h"
#include "adc_stream.h"
#include <stdio.h>
#include <string.h>

enum { OFF, PILOT, ID, AM, HARVEST, CHANNEL, STOP, SELECT_RATE, SELECT_DEPTH, HOME, OPEN_DEV, IQ, IMU, TX_POWER, SELECT_SOURCE };
static const uint32_t channels[] = {915000000, 927250000, 902750000};
static const unsigned rates[] = {1000, 10000, 20000, 50000};
static unsigned rate_index = 1;
static bool external_source;
/* Quarter dB. Keep the high level fixed during a depth sweep. */
static const uint8_t depths[] = {0, 12, 24, 48, PE43711_MAX_QDB-RF_TX_MIN_ATTEN_QDB};
static unsigned depth_index = sizeof depths / sizeof depths[0] - 1;
typedef struct { unsigned command; const char *label; } DevButton;
static const DevButton menu[] = {
    {HARVEST, "CW"}, {AM, "AM"}, {TX_POWER, "TX POWER"},
    {IQ, "I/Q"}, {IMU, "IMU ARROW"}, {ID, "READ ID"},
    {PILOT, "PILOT SNR"}, {CHANNEL, "CHANNEL"}, {STOP, "STOP RF"},
    {SELECT_RATE, "RATE"}, {SELECT_DEPTH, "DEPTH"}, {SELECT_SOURCE, "RX SOURCE"}
};
static const char *const modes[] = {
    [OFF]="RF OFF", [PILOT]="PILOT SNR", [ID]="ID UPLINK", [AM]="AM DOWNLINK",
    [HARVEST]="CW OUTPUT", [IQ]="RECEIVED I/Q", [IMU]="IMU HEADING HOLD", [TX_POWER]="TX POWER"
};
static bool needs_adc(unsigned choice)
{
    return choice==PILOT || choice==ID || choice==IQ;
}

/* Optional SWD evidence while the probe is still on this board. */
volatile struct {
    uint32_t magic, request, mode, hz, lock, fwd, captures, late, frames, id;
    int32_t snr_x10, tone_hz;
    uint32_t runs, errors, heartbeat, am_bursts, rejected;
    uint32_t rate_hz, in_menu, high_raw, low_raw, pairs, depth_qdb;
    uint32_t missed_halves, max_service_cycles, dma_faults, fast_frames;
    uint32_t layout_magic, pilot_confirmed, target_detected, id_bits;
    int32_t level_dbfs, heading_cdeg, bearing_cdeg;
    uint32_t i_peak_peak, q_peak_peak;
} scanner_diag = {.magic=0x53444731, .layout_magic=0x44455632};
/* The linker places receive workspaces beside the DMA ring in SRAM1.
 * Both are filled before use, including after a receive restart. */
#define RX_WORKSPACE __attribute__((section(".rf_work"), aligned(4)))
static ToneFilter filter RX_WORKSPACE;
static ManchesterReader manchester;
static uint32_t consumed, sample_us, observed_frames, published, observed_block;
static bool discontinuity;
static uint32_t last_fast_signal;
static bool have_fast_signal, last_frame_fast;
/* Snapshot only the decimated data. DMA may reuse its input half while
 * the foreground performs the tone projections on this private block. */
static int32_t block[4*HOP][2] RX_WORKSPACE;
static int mode, channel;
static bool iq_ready, imu_ready;
static int displayed_page = -1;
static float imu_reference;
static uint32_t imu_update_ms;
static int16_t imu_angle;
static uint16_t power_reference;
static unsigned power_step;
enum { DISTANCE_CAL_ATTEN_QDB = 80, PILOT_ATTEN_QDB = 60 }; /* 20 dB and 15 dB */
static const uint8_t power_attenuation[] = {PE43711_MAX_QDB, 120, 100, 80, 60}; /* quarter-dB */
static DevIQTrace trace;

static Pilot pilot;
static PilotLock pilot_lock;
static unsigned long_count;
_Static_assert(4*HOP==N/2,"Two DMA halves fill one pilot window");
static IdReader reader;

static unsigned id_frame_bits(void)
{
    unsigned legacy=reader.synced ? reader.bits : 0;
    unsigned fast=manchester.synced ? manchester.chips/2 : 0;
    return legacy>fast ? legacy : fast;
}

static uint32_t started, painted, last_burst;
static const char *message="READY";
static char previous[4][48];
/* TIM5 is independent of the interrupt-masked ADC capture. At 10 kHz this
 * counter wraps after ~119 hours. Subtraction is unsigned throughout. */
static uint32_t clock10(void) { return TIM5->CNT; }
static void stop(const char *why)
{
    AdStream_Stop();
    RfTx_Off();
    Lmx2571_PowerDown();
    mode=OFF;
    scanner_diag.mode=OFF;
    scanner_diag.target_detected=0;
    scanner_diag.pilot_confirmed=0;
    scanner_diag.lock=0;
    message=why;
}
static void reset_timing(void)
{
    long_count=0;
    have_fast_signal=false;
    filter.hops=0;
    manchester=(ManchesterReader){.previous=-1};
    reader.level=-1;
    reader.synced=false;
    pilot=(Pilot){.symbol=-1};
    pilot_lock=(PilotLock){0};
    discontinuity=true;
}

static bool start_stream(void)
{
    spectrum_init();
    tone_init(&filter);
    reset_timing();
    consumed=sample_us=observed_frames=published=observed_block=0;
    scanner_diag.missed_halves=scanner_diag.max_service_cycles=0;
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR=0xC5ACCE55u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    return AdStream_Start();
}

/* Called in foreground, including between LCD writes. Never paints or
 * starts another transaction on the display bus. */
void Scanner_ServiceReceiver(void)
{
    if (!AdStream_Active()) return;
    if (AdStream_Fault()) {
        ++scanner_diag.dma_faults;
        stop("ADC STREAM FAULT");
        return;
    }
    uint32_t seq=AdStream_Sequence();
    uint32_t delta=seq-consumed;
    if (!delta) return;
    uint32_t start_cycles=DWT->CYCCNT;
    consumed=seq;
    sample_us+=(delta-1u)*6144u;
    if (delta>1) {
        scanner_diag.missed_halves+=delta-1;
        reset_timing();
    }
    stream_decimate(AdStream_Half(seq), block, 4*HOP);
    if (!AdStream_Stable(seq)) {
        ++scanner_diag.missed_halves;
        sample_us+=6144;
        reset_timing();
        return;
    }
    if (mode==IQ) {
        DevIQ_Snapshot(&trace, block);
        scanner_diag.i_peak_peak=trace.span[0];
        scanner_diag.q_peak_peak=trace.span[1];
        iq_ready=true;
        ++scanner_diag.captures;
        return;
    }
    /* Preserve the 12.288 ms coherent window for weak pilots and legacy
     * IDs. Only Manchester needs a decision at each 1.536 ms hop. */
    for (unsigned k=0;k<4;k++) {
        sample_us+=1536;
        if (mode!=ID || (seq==1 && !k)) continue;
        StreamTone chip=classify(&filter,&block[k*HOP]);
        if (chip.symbol>=0) { last_fast_signal=sample_us; have_fast_signal=true; }
        uint16_t id;
        if (manchester_sample(&manchester,chip.symbol,sample_us,&id)) {
            last_frame_fast=true;
            reader.id=id;
            ++reader.frames;
            ++scanner_diag.fast_frames;
        }
    }
    /* AD7380 returns the previous conversion in the first pair. Substitute
     * its neighbor in the first decimated sum before coherent integration. */
    if (seq==1) { block[0][0]=block[1][0]; block[0][1]=block[1][1]; }
    pilot_load(long_count,block,4*HOP);
    long_count+=4*HOP;
    if (long_count==N) {
        long_count=0;
        pilot=pilot_finish();
        if (mode==ID) {
            uint32_t frames=reader.frames;
            id_sample(&reader,pilot.symbol,sample_us/1000);
            if (reader.frames!=frames) last_frame_fast=false;
        } else if (mode==PILOT) pilot_lock_update(&pilot_lock,pilot);
        ++published;
        scanner_diag.snr_x10=(int32_t)lroundf(pilot.snr*10);
        scanner_diag.tone_hz=(int32_t)pilot.freq;
    }
    scanner_diag.id_bits=id_frame_bits();
    scanner_diag.pilot_confirmed=pilot_lock.confirmed;
    scanner_diag.frames=reader.frames;
    scanner_diag.id=reader.id;
    scanner_diag.rejected=reader.rejected;
    ++scanner_diag.captures;
    uint32_t elapsed=DWT->CYCCNT-start_cycles;
    if (elapsed>scanner_diag.max_service_cycles) scanner_diag.max_service_cycles=elapsed;
}

static void line(unsigned row,const char *s)
{
    if (!strcmp(previous[row],s)) return;
    snprintf(previous[row],sizeof previous[row],"%s",s);
    int y=6+(int)row*21;
    ILI9341_FillRect(4,y,row ? 312 : 250,18,ILI9341_BLACK);
    ILI9341_DrawString(6,y,s,row ? ILI9341_WHITE : ILI9341_CYAN,row==0 ? 2 : 1);
}
static void paint(void)
{
    char s[48];
    snprintf(s,sizeof s,"%s",modes[mode]);
    line(0,s);
    if (mode==IMU) {
        snprintf(s,sizeof s,imu_ready ? "TURN THE SCANNER - BEARING HELD" : "IMU READ FAILED");
    } else if (mode==TX_POWER) {
        DevPower_Format(s,sizeof s,scanner_diag.fwd,power_reference);
    } else if (mode==IQ && iq_ready) {
        snprintf(s,sizeof s,"I mean %d   peak-peak %u ADC counts", trace.mean[0],trace.span[0]);
    } else if (mode==PILOT || mode==ID) {
        int tenths=(int)lroundf(pilot.snr*10);
        bool seen=mode==PILOT ? pilot_lock.confirmed : pilot.snr>=15;
        snprintf(s,sizeof s,"PILOT %s%d.%d dB @ %u Hz  %s",tenths<0 ? "-" : "",
                 abs(tenths)/10,abs(tenths)%10,(unsigned)pilot.freq,
                 seen ? "SEEN" : "WEAK");
    } else snprintf(s,sizeof s,"%s",message);
    line(1,s);
    if (mode==TX_POWER)
        snprintf(s,sizeof s,"ATTEN %u.%02u dB   REF 31.75 dB",power_attenuation[power_step]/4,
                 (power_attenuation[power_step]%4)*25);
    else if (mode==IQ && iq_ready)
        snprintf(s,sizeof s,"Q mean %d   peak-peak %u ADC counts", trace.mean[1],trace.span[1]);
    else if (mode==IMU && imu_ready)
        snprintf(s,sizeof s,"Reference %u deg   Arrow %d deg",(unsigned)lroundf(imu_reference)%360,imu_angle);
    else if (mode==IMU || mode==IQ) s[0]=0;
    else if (mode==AM && scanner_diag.pairs)
        DevPower_Format(s,sizeof s,scanner_diag.high_raw,scanner_diag.low_raw);
    else if (mode==AM) snprintf(s,sizeof s,"BURSTS %lu   TAG PB4 / U2.1",(unsigned long)scanner_diag.am_bursts);
    else if (mode==HARVEST) snprintf(s,sizeof s,"MEASURE TAG C18 OR READ VDD VIA SWD");
    else if (reader.frames) {
        const char *name=Scanner_TagName(reader.id);
        snprintf(s,sizeof s,"ID %u  %s  CRC OK  #%lu",reader.id,name ? name : "UNKNOWN",(unsigned long)reader.frames);
    }
    else if (mode==ID) snprintf(s,sizeof s,"WAIT CRC  BITS %u/32   REJECT %lu",id_frame_bits(),(unsigned long)reader.rejected);
    else snprintf(s,sizeof s,"LAST ID --");
    line(2,s);
    uint32_t elapsed=(clock10()-started)/10000;
    if (mode==IMU) snprintf(s,sizeof s,"RF OFF");
    else snprintf(s,sizeof s,"%lu.%02lu MHz  PLL %s  PA %s  %lus LEFT",
                  (unsigned long)(channels[channel]/1000000), (unsigned long)((channels[channel]/10000)%100),
                  scanner_diag.lock?"LOCK":"OFF",RfTx_IsOn()?"ON":"OFF",(unsigned long)(mode && elapsed<60?60-elapsed:0));
    line(3,s);
}

static void buttons(void)
{
    for (unsigned i=0; i<sizeof menu/sizeof menu[0]; ++i) {
        unsigned command=menu[i].command;
        char label[18];
        if (command==SELECT_DEPTH)
            snprintf(label,sizeof label,"DEPTH %u.%02u",depths[depth_index]/4u,depths[depth_index]%4u*25u);
        else if (command==SELECT_RATE)
            snprintf(label,sizeof label,"RATE %u kHz",rates[rate_index]/1000u);
        else if (command==SELECT_SOURCE)
            snprintf(label,sizeof label,"RX: %s",external_source ? "EXT" : "CW");
        else snprintf(label,sizeof label,"%s",menu[i].label);
        UI_Button button={2+(int)(i%3)*106,89+(int)(i/3)*37,102,33,label,
                          command==STOP ? ILI9341_RED : ILI9341_NAVY};
        UI_DrawButton(&button);
    }
}

static void update_layout(void)
{
    int page=(mode==IMU || mode==IQ || mode==TX_POWER) ? mode : OFF;
    if (page==displayed_page) return;
    displayed_page=page;
    ILI9341_FillRect(0,85,320,155,ILI9341_BLACK);
    if (page==OFF) { buttons(); return; }
    UI_Button back={4,197,145,39,"BACK / STOP",ILI9341_RED};
    UI_DrawButton(&back);
    if (page==TX_POWER) {
        UI_Button step={159,197,157,39,"STEP ATTEN",ILI9341_NAVY};
        UI_DrawButton(&step);
    }
}

static void init_capture_clock(void)
{
    __HAL_RCC_TIM5_CLK_ENABLE();
    TIM5->PSC=SCANNER_HW_TIM_CLK_HZ/10000-1;
    TIM5->ARR=0xffffffff;
    TIM5->EGR=TIM_EGR_UG;
    TIM5->CR1=TIM_CR1_CEN;
}

void Bench_Enter(void)
{
    Locate_Stop();
    init_capture_clock();
    stop("READY");
    memset(previous, 0, sizeof previous);
    ILI9341_FillScreen(ILI9341_BLACK);
    ILI9341_FillRect(258, 2, 59, 30, ILI9341_NAVY);
    ILI9341_DrawString(263, 10, "HOME", ILI9341_WHITE, 2);
    displayed_page=-1;
    update_layout();
    scanner_diag.in_menu=1;
    scanner_diag.depth_qdb=depths[depth_index];
    scanner_diag.rate_hz=rates[rate_index];
    paint();
}

void Bench_Stop(void) { stop("RF OFF"); }

void Bench_Leave(void)
{
    Bench_Stop();
    scanner_diag.request=0;
    scanner_diag.in_menu=0;
    TIM5->CR1=0;
}

bool Bench_TakeNavigation(bool on_home, bool in_dev)
{
    unsigned cmd=scanner_diag.request;
    if ((on_home && cmd==OPEN_DEV) || (in_dev && cmd==HOME)) {
        scanner_diag.request=0;
        return true;
    }
    if (!in_dev && cmd) scanner_diag.request=0;
    return false;
}
static RfTx_Result start_carrier(unsigned choice, bool search)
{
    if (choice==PILOT && search) return RfTx_OnLocate();
    if (choice==ID && !search && channels[channel]==915000000u) return RfTx_OnDevReadId();
    if (choice==PILOT) return RfTx_On(PILOT_ATTEN_QDB);
    if (choice==TX_POWER) return RfTx_On(power_attenuation[0]);
    return RfTx_On(80);
}

static void action(unsigned choice, bool defer_capture)
{
    stop("RF OFF");
    if (choice==CHANNEL) { channel=(channel+1)%3; message="CHANNEL SELECTED"; return; }
    if (choice==SELECT_RATE) {
        rate_index=(rate_index+1) % (sizeof rates / sizeof rates[0]);
        scanner_diag.rate_hz=rates[rate_index];
        message="RATE SELECTED";
        buttons();
        return;
    }
    if (choice==SELECT_DEPTH) {
        depth_index=(depth_index+1) % (sizeof depths / sizeof depths[0]);
        scanner_diag.depth_qdb=depths[depth_index];
        message="AM DEPTH SELECTED (dB)";
        buttons();
        return;
    }
    if (choice==SELECT_SOURCE) {
        external_source=!external_source;
        message=external_source ? "ID/PILOT: EXTERNAL ILLUMINATION" : "ID/PILOT: SCANNER CW";
        buttons();
        return;
    }
    if (choice==IMU) {
        BNO055_Euler euler;
        imu_ready=BNO055_GetEuler(&euler)==HAL_OK && isfinite(euler.heading);
        if (!imu_ready) { message="IMU HEADING UNAVAILABLE"; return; }
        imu_reference=euler.heading;
        imu_angle=0;
        imu_update_ms=HAL_GetTick()-100;
        mode=IMU;
        started=clock10();
        return;
    }
    if (!needs_adc(choice) && choice!=HARVEST && choice!=AM && choice!=TX_POWER) return;
    bool receiver_only = choice==IQ ||
                         (!defer_capture && external_source && (choice==ID || choice==PILOT));
    if (Lmx2571_PowerUp(channels[channel])!=HAL_OK ||
        (needs_adc(choice) && Ad7380_Init()!=HAL_OK) ||
        (!receiver_only && start_carrier(choice,defer_capture)!=RF_TX_OK)) {
        stop("PLL / ADC / TX START FAILED"); ++scanner_diag.errors; return;
    }
    mode=choice;
    scanner_diag.mode=choice;
    scanner_diag.hz=channels[channel];
    scanner_diag.lock=ScannerHW_PllLocked();
    scanner_diag.bearing_cdeg=scanner_diag.heading_cdeg=-1;
    scanner_diag.level_dbfs=-160;
    iq_ready=false;
    if (choice==TX_POWER) {
        power_step=0;
        HAL_Delay(2);
        power_reference=RfTx_ReadFwdDetRaw();
    }
    started=clock10();
    last_burst=started-10000u;
    reader=(IdReader){.level=-1};
    pilot=(Pilot){0};
    scanner_diag.am_bursts=0;
    scanner_diag.pairs=0;
    scanner_diag.frames=0;
    scanner_diag.id=0;
    if (receiver_only) message="RX ONLY - PA OFF";
    else if (choice==AM) message="250 MS AM EVERY SECOND";
    else message="CARRIER ON";
    if (!defer_capture && needs_adc(choice) && !start_stream()) {
        stop("ADC STREAM START FAILED"); ++scanner_diag.errors; return;
    }
    ++scanner_diag.runs;
}
/* AM occupies 250 ms per second. Bound blocking time and check lock and
 * RF timeout on every half-cycle. Hardware remains at 20 dB between bursts. */
static bool burst(void)
{
    uint32_t dier=TIM6->DIER;
    TIM6->DIER &= ~TIM_DIER_UIE;
    const bool sample_detector=rates[rate_index]<=10000;
    if (sample_detector) {
        /* Keep ADC1 settled for the paired measurements. RF test polling
         * shares the detector only after this foreground burst returns. */
        ADC1->CR2 |= ADC_CR2_ADON;
        HAL_Delay(1);
        ADC1->SR=0;
    }
    uint32_t start=clock10();
    unsigned hz=rates[rate_index];
    const uint8_t low_level_atten=RF_TX_MIN_ATTEN_QDB + depths[depth_index];
    uint32_t high_sum=0, low_sum=0, count=0;
    bool ok=ScannerHW_ChipTimerStart(2u*hz)==HAL_OK;
    for (unsigned edge=0; ok && edge<hz/2; ++edge) {
        while (!(TIM6->SR & TIM_SR_UIF) && clock10()-start<3000) {}
        TIM6->SR=~TIM_SR_UIF;
        if (clock10()-start>=3000 || RfTx_Poll()) { ok=false; break; }
        bool high=(edge & 1u)==0;
        ok=RfTx_SetAtten(high ? RF_TX_MIN_ATTEN_QDB : low_level_atten)==RF_TX_OK;
        /* Compare the same point on each half-cycle after startup transients.
         * At 10 kHz the midpoint leaves 25 us for the blocking ADC conversion. */
        if (ok && sample_detector && edge>=32 && edge<96) {
            while (TIM6->CNT < (TIM6->ARR+1u)/2u && !(TIM6->SR & TIM_SR_UIF) &&
                   clock10()-start<3000) {}
            ADC1->CR2 |= ADC_CR2_SWSTART;
            while (!(ADC1->SR & ADC_SR_EOC) && !(TIM6->SR & TIM_SR_UIF) &&
                   clock10()-start<3000) {}
            bool valid=(ADC1->SR & ADC_SR_EOC)!=0;
            uint16_t raw=(uint16_t)ADC1->DR;
            if (!valid || clock10()-start>=3000) ok=false;
            else if (high) high_sum+=raw;
            else { low_sum+=raw; ++count; }
        }
        if (TIM6->SR & TIM_SR_UIF) ok=false;
    }
    ScannerHW_ChipTimerStop();
    if (sample_detector) ADC1->CR2 &= ~ADC_CR2_ADON;
    TIM6->SR=0;
    TIM6->DIER=dier;
    if (ok && count) {
        scanner_diag.high_raw=high_sum/count;
        scanner_diag.low_raw=low_sum/count;
        scanner_diag.pairs=count;
    }
    return ok && RfTx_SetAtten(80)==RF_TX_OK;
}
bool Bench_Press(int16_t x, int16_t y)
{
    if (x>=258 && x<317 && y>=2 && y<32) return true;
    if (displayed_page!=OFF) {
        if (y>=197 && y<236 && x>=4 && x<149) stop("READY");
        else if (mode==TX_POWER && y>=197 && y<236 && x>=159 && x<316) {
            power_step=(power_step+1)%(sizeof power_attenuation/sizeof power_attenuation[0]);
            if (RfTx_SetAtten(power_attenuation[power_step])!=RF_TX_OK) stop("ATTENUATOR ERROR");
        }
    } else {
        if (x<2 || y<89 || x>=318 || y>=237) return false;
        unsigned col=(unsigned)(x-2)/106, row=(unsigned)(y-89)/37;
        unsigned index=row*3+col;
        if (col>=3 || index>=sizeof menu/sizeof menu[0] || (x-2)%106>=102 || (y-89)%37>=33) return false;
        action(menu[index].command,false);
    }
    painted=clock10()-5000;
    return false;
}

void Bench_Update(void)
{
    unsigned cmd=scanner_diag.request;
    if (cmd && cmd!=HOME) {
        scanner_diag.request=0;
        action(cmd,false);
        painted=clock10()-5000;
    }
    uint32_t now=clock10();
    if (mode && mode!=IMU && (!ScannerHW_PllLocked() || RfTx_Poll() || now-started>=600000u)) stop("LOCK LOST OR TIMER ENDED");
    if ((mode==AM) && now-last_burst>=10000) {
        last_burst=now;
        if (burst()) ++scanner_diag.am_bursts;
        else { stop("AM TIMING / LOCK FAULT"); ++scanner_diag.errors; }
    }
    Scanner_ServiceReceiver();
    scanner_diag.mode=mode;
    scanner_diag.lock=Lmx2571_IsPowered() && ScannerHW_PllLocked();
    scanner_diag.hz=channels[channel];
    scanner_diag.frames=reader.frames;
    scanner_diag.rejected=reader.rejected;
    scanner_diag.id=reader.id;
    update_layout();
    if (mode==IMU && HAL_GetTick()-imu_update_ms>=100) {
        BNO055_Euler euler;
        imu_update_ms=HAL_GetTick();
        imu_ready=BNO055_GetEuler(&euler)==HAL_OK && isfinite(euler.heading);
        if (imu_ready) {
            imu_angle=(int16_t)(((int)lroundf(imu_reference-euler.heading)+360)%360);
            Scanner_DrawArrow(imu_angle,160,140);
        } else ILI9341_FillRect(115,95,90,90,ILI9341_BLACK);
    }
    if (clock10()-painted>=4500) {
        painted=clock10();
        scanner_diag.fwd=RfTx_ReadFwdDetRaw();
        paint();
        if (mode==IQ && iq_ready) DevIQ_Draw(&trace);
    }
    ++scanner_diag.heartbeat;
}


/* Normal scanner search shares the validated receiver, attenuator and ADC buffers. */
static uint16_t target_id;
static loc_track_t target_track;
static TargetStatus status;
static bool ever_seen, id_matched;
static uint32_t last_signal, last_match, power_since, power_count;
static float power_sum;
static unsigned confirmed_windows;

/* TIM6 paces both AM edges and the unmodulated gaps. Rising-edge counts
 * carry 8/16 ms symbols; the tag accepts only a full ID and CRC. */
static bool send_address(uint16_t id)
{
    uint32_t word=((uint32_t)id<<16) | id_crc(id);
    uint32_t saved=TIM6->DIER;
    TIM6->DIER &= ~TIM_DIER_UIE;
    bool ok=ScannerHW_ChipTimerStart(20000)==HAL_OK;
    uint32_t start=clock10();
    for (unsigned symbol=0; ok && symbol<33; ++symbol) {
        unsigned mark=symbol==0 ? 640 : (word & 0x80000000u) ? 320 : 160;
        if (symbol) word<<=1;
        for (unsigned edge=0; ok && edge<mark+160; ++edge) {
            while (!(TIM6->SR & TIM_SR_UIF) && clock10()-start<10000u) {}
            TIM6->SR=~TIM_SR_UIF;
            ok=clock10()-start<10000u && !RfTx_Poll();
            if (ok && edge<=mark)
                ok=RfTx_SetAtten(edge<mark && (edge&1u) ? PE43711_MAX_QDB : RF_TX_MIN_ATTEN_QDB)==RF_TX_OK;
            if (TIM6->SR & TIM_SR_UIF) ok=false;
        }
    }
    ScannerHW_ChipTimerStop();
    TIM6->SR=0;
    TIM6->DIER=saved;
    return ok && RfTx_SetAtten(80)==RF_TX_OK;
}

bool Target_Start(uint16_t id, bool locate)
{
    Locate_Stop();
    init_capture_clock();
    channel=0;
    action(locate ? PILOT : ID,true);
    target_id=id;
    status=(TargetStatus){.bearing=-1};
    ever_seen=id_matched=false;
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_init(&target_track,&cfg);
    power_sum=0;
    power_count=0;
    confirmed_windows=0;
    power_since=clock10();
    status.running=mode!=OFF;
    if (status.running && !locate && !send_address(id)) Target_Stop();
    if (status.running && !start_stream()) { ++scanner_diag.errors; Target_Stop(); }
    return status.running;
}

void Target_Stop(void)
{
    Bench_Leave();
    status.running=false;
    status.bearing=-1;
}

float Target_Bearing(void) { return status.running ? status.bearing : -1; }

TargetStatus Target_Poll(void)
{
    if (!status.running) return status;
    if (!mode || RfTx_Poll() || clock10()-started>=600000u) {
        Target_Stop();
        return status;
    }
    Scanner_ServiceReceiver();
    if (!mode) { Target_Stop(); return status; }
    if (observed_block==published) return status;
    observed_block=published;
    if (discontinuity) {
        discontinuity=false;
        id_matched=false;
        status.estimated_cm=0;
        power_sum=0;
        power_count=confirmed_windows=0;
        power_since=clock10();
    }
    Pilot p=pilot;
    uint32_t now=clock10();
    uint32_t ms=(now-started)/10u;
    if (mode==ID) {
        uint32_t frames=observed_frames;
        observed_frames=reader.frames;
        if (reader.frames!=frames) {
            id_matched=reader.id==target_id;
            if (id_matched) last_match=now;
        }
        if (id_matched && reader.frames==frames && now-last_signal>=15000u) id_matched=false;
        if (p.symbol>=0 || (have_fast_signal && sample_us-last_fast_signal<20000u)) last_signal=now;
        uint32_t match_timeout=last_frame_fast ? 24000u : 230000u;
        status.detected=id_matched && now-last_match<match_timeout && now-last_signal<15000u;
        status.id_bits=id_frame_bits();
        if (!reader.synced && !manchester.synced && status.detected) status.id_bits=32;
    } else {
        bool present=pilot_lock.confirmed;
        if (present) ++confirmed_windows;
        power_sum+=p.pilot_power; ++power_count;
        if (now-power_since>=15000u) {
            /* Hann coherent gain and eight-sample sum convert to ADC full scale. */
            float norm=2.0f*(N-1)*32768.0f;
            float level_dbfs=10*log10f(fmaxf(power_sum/power_count/(norm*norm),1e-16f));
            status.level_ready=true;
            status.level_dbfs=(int)lroundf(level_dbfs);
            bool qualified=confirmed_windows*2>=power_count;
            /* Refer the pilot power to the TX setting used in the Dec 4 sweep. */
            float calibration_level_dbfs=level_dbfs-(DISTANCE_CAL_ATTEN_QDB-RF_TX_LOCATE_ATTEN_QDB)/4.0f;
            status.estimated_cm=qualified
                ? (int)fmaxf(1,roundf(15.0f*powf(10.0f,(-76.7f-calibration_level_dbfs)/40.0f))) : 0;
            if (!status.reference_ready && qualified) {
                status.reference_dbfs=status.level_dbfs;
                status.reference_ready=true;
            }
            scanner_diag.level_dbfs=status.level_dbfs;
            power_sum=0; power_count=0; confirmed_windows=0; power_since=now;
        }
        if (present) {
            last_signal=now;
            BNO055_Euler heading;
            if (BNO055_GetEuler(&heading)==HAL_OK && isfinite(heading.heading)) {
                scanner_diag.heading_cdeg=(int32_t)lroundf(100*heading.heading);
                loc_add_strength(&target_track,ms,heading.heading,sqrtf(p.pilot_power),powf(10,p.snr/10));
            }
        }
        status.detected=present || (ever_seen && now-last_signal<15000u);
        if (!status.detected) status.estimated_cm=0;
        loc_estimate_t est;
        loc_estimate(&target_track,ms,&est);
        status.bearing=status.detected && est.bearing_valid ? est.bearing_deg : -1;
    }
    scanner_diag.target_detected=status.detected;
    scanner_diag.bearing_cdeg=status.bearing<0 ? -1 : (int32_t)lroundf(100*status.bearing);
    ever_seen |= status.detected;
    status.lost=ever_seen && !status.detected;
    return status;
}
