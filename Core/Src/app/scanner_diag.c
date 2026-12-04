#include "main.h"
#include "ili9341.h"
#include "scanner_diag.h"
#include "locate.h"
#include "ad7380.h"
#include "lmx2571.h"
#include "rf_tx.h"
#include "pe43711.h"
#include "scanner_hw.h"
#include "bench_link.h"
#include "bench_dsp.h"
#include <stdio.h>
#include <string.h>

enum { OFF, PILOT, ID, AM, HARVEST, CHANNEL, STOP, SELECT_RATE, SELECT_DEPTH, HOME, OPEN_DEV };
static const uint32_t channels[] = {915000000, 927250000, 902750000};
static const unsigned rates[] = {1000, 10000, 20000, 50000};
static unsigned rate_index = 1;
/* Quarter dB. Keep the high level fixed during a depth sweep. */
static const uint8_t depths[] = {0, 12, 24, 48, PE43711_MAX_QDB-RF_TX_MIN_ATTEN_QDB};
static unsigned depth_index = sizeof depths / sizeof depths[0] - 1;
static const unsigned choices[] = {PILOT, ID, AM, SELECT_DEPTH, HARVEST, CHANNEL, SELECT_RATE, STOP};
static const char *const labels[] = {"PILOT SNR", "READ ID", "AM", "DEPTH", "VDD / CW", "CHANNEL", "RATE", "STOP RF"};
static const char *const modes[] = {
    [OFF]="RF OFF", [PILOT]="PILOT SNR", [ID]="ID UPLINK", [AM]="AM DOWNLINK",
    [HARVEST]="VDD / CW"
};
/* Optional SWD evidence while the probe is still on this board. */
volatile struct {
    uint32_t magic, request, mode, hz, lock, fwd, captures, late, frames, id;
    int32_t snr_x10, tone_hz;
    uint32_t runs, errors, heartbeat, am_bursts, rejected;
    uint32_t rate_hz, in_menu, high_raw, low_raw, pairs, depth_qdb;
} scanner_diag = {.magic=0x53444731};
static int16_t iq[PAIRS*2];
static int mode, channel;

static Pilot pilot;
static IdReader reader;
static uint32_t started, painted, last_burst;
static const char *message="READY";
static char previous[4][48];
// reads TIM5 which counts at 10khz so this is our clock in 0.1ms ticks
// it keeps counting even while the adc capture has interrupts off and only wraps after like 119 hours
static uint32_t clock10(void) { return TIM5->CNT; }
// turns the pa and pll off goes back to RF OFF mode and shows why on screen
static void stop(const char *why)
{
    RfTx_Off();
    Lmx2571_PowerDown();
    mode=OFF;
    scanner_diag.mode=OFF;
    scanner_diag.lock=0;
    message=why;
}
// draws one status line at the top but only if the text changed so the screen doesnt flicker
static void line(unsigned row,const char *s)
{
    if (!strcmp(previous[row],s)) return;
    snprintf(previous[row],sizeof previous[row],"%s",s);
    int y=6+(int)row*21;
    ILI9341_FillRect(4,y,row ? 312 : 250,18,ILI9341_BLACK);
    ILI9341_DrawString(6,y,s,row ? ILI9341_WHITE : ILI9341_CYAN,row==0 ? 2 : 1);
}
// fills in the 4 status lines mode then pilot snr or am readings then last id then freq pll lock and time left
static void paint(void)
{
    char s[48];
    snprintf(s,sizeof s,"%s",modes[mode]);
    line(0,s);
    if (mode==PILOT || mode==ID) {
        snprintf(s,sizeof s,"PILOT %.1f dB @ %.0f Hz  %s",(double)pilot.snr,(double)pilot.freq,
                 pilot.snr>=15 ? "SEEN" : "WEAK");
    } else snprintf(s,sizeof s,"%s",message);
    line(1,s);
    if ((mode==AM) && scanner_diag.pairs)
        snprintf(s,sizeof s,"BURSTS %lu   FWD HI %lu  LO %lu", (unsigned long)scanner_diag.am_bursts,
                 (unsigned long)scanner_diag.high_raw, (unsigned long)scanner_diag.low_raw);
    else if (mode==AM) snprintf(s,sizeof s,"BURSTS %lu   TAG PB4 / U2.1",(unsigned long)scanner_diag.am_bursts);
    else if (mode==HARVEST) snprintf(s,sizeof s,"MEASURE TAG C18 OR READ TAG VDD VIA SWD");
    else if (reader.frames) snprintf(s,sizeof s,"LAST ID %u  CRC OK  FRAMES %lu",reader.id,(unsigned long)reader.frames);
    else if (mode==ID) snprintf(s,sizeof s,"WAIT CRC  BITS %u/32   REJECT %lu",reader.synced?reader.bits:0,(unsigned long)reader.rejected);
    else snprintf(s,sizeof s,"LAST ID --");
    line(2,s);
    uint32_t elapsed=(clock10()-started)/10000;
    snprintf(s,sizeof s,"%lu.%02lu MHz  PLL %s  FWD %lu RAW  %lus LEFT",
             (unsigned long)(channels[channel]/1000000), (unsigned long)((channels[channel]/10000)%100), scanner_diag.lock?"LOCK":"OFF",
             (unsigned long)scanner_diag.fwd,(unsigned long)(mode && elapsed<60?60-elapsed:0));
    line(3,s);
}
// draws the 8 dev menu buttons the depth rate and am labels show whatever is currently picked
static void buttons(void)
{
    for (unsigned i = 0; i < 8; ++i) {
        int x = (i % 2) * 160 + 3, y = 89 + (i / 2) * 38;
        char label[18];
        if (choices[i] == SELECT_DEPTH)
            snprintf(label, sizeof label, "DEPTH %u.%02u", depths[depth_index]/4u, depths[depth_index]%4u*25u);
        else if (choices[i] == AM || choices[i] == SELECT_RATE)
            snprintf(label, sizeof label, "%s %u kHz", labels[i], rates[rate_index] / 1000);
        else snprintf(label, sizeof label, "%s", labels[i]);
        ILI9341_FillRect(x, y, 154, 34, choices[i] == STOP ? ILI9341_RED : ILI9341_NAVY);
        ILI9341_DrawString(x+8, y+9, label, ILI9341_WHITE, 2);
    }
}

// opens the dev menu stops locate starts the TIM5 clock makes sure rf is off and draws everything
void Bench_Enter(void)
{
    Locate_Stop();
    __HAL_RCC_TIM5_CLK_ENABLE();
    TIM5->PSC=SCANNER_HW_TIM_CLK_HZ/10000-1;
    TIM5->ARR=0xffffffff;
    TIM5->EGR=TIM_EGR_UG;
    TIM5->CR1=TIM_CR1_CEN;
    stop("READY");
    spectrum_init();
    memset(previous, 0, sizeof previous);
    ILI9341_FillScreen(ILI9341_BLACK);
    ILI9341_FillRect(258, 2, 59, 30, ILI9341_NAVY);
    ILI9341_DrawString(263, 10, "HOME", ILI9341_WHITE, 2);
    buttons();
    scanner_diag.in_menu=1;
    scanner_diag.depth_qdb=depths[depth_index];
    scanner_diag.rate_hz=rates[rate_index];
    paint();
}

// quick way to turn rf off from outside (rf_test calls this when the laptop says all off)
void Bench_Stop(void) { stop("RF OFF"); }

// leaving the dev menu rf off clear any laptop requests and stop the TIM5 clock
void Bench_Leave(void)
{
    Bench_Stop();
    scanner_diag.request=0;
    scanner_diag.in_menu=0;
    TIM5->CR1=0;
}

// checks if the laptop asked over swd to open the dev menu or go home returns true if we should switch screens
// throws away requests that dont make sense on the current screen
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
// runs whatever dev button got pressed channel rate and depth just cycle to the next option
// pilot id am and cw power up the pll (and adc if needed) and turn the carrier on at 20db attenuation
static void action(unsigned choice)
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
    if (choice<1 || choice>HARVEST) return;
    if (Lmx2571_PowerUp(channels[channel])!=HAL_OK ||
        ((choice==PILOT || choice==ID) && Ad7380_Init()!=HAL_OK) ||
        RfTx_On(80)!=RF_TX_OK) {
        stop("PLL / ADC / TX START FAILED"); ++scanner_diag.errors; return;
    }
    mode=choice;
    started=clock10();
    last_burst=started-10000u;
    reader=(IdReader){.level=-1};
    pilot=(Pilot){0};
    scanner_diag.am_bursts=0;
    scanner_diag.pairs=0;
    scanner_diag.frames=0;
    scanner_diag.id=0;
    message=choice==AM?"250 MS AM EVERY SECOND":"CARRIER ON  20 dB ATTENUATION";
    ++scanner_diag.runs;
}
// sends one 250ms am burst by flipping the attenuator high/low at the picked rate (this is the downlink to the tag)
// checks lock and the rf timeout every half cycle and at 10khz or slower also samples the power detector to measure am depth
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
// handles a tap in the dev menu returns true if HOME was tapped otherwise figures out which of the 8 buttons it was
bool Bench_Press(int16_t x, int16_t y)
{
    if (x>=258 && x<317 && y>=2 && y<32) return true;
    if (x<3 || x>=317 || y<89 || y>=237) return false;
    unsigned col=(unsigned)x/160, row=(unsigned)(y-89)/38;
    if ((unsigned)x%160<3 || (unsigned)x%160>=157 || (y-89)%38>=34) return false;
    action(choices[row*2+col]);
    painted=clock10()-5000;
    return false;
}

// runs every loop while in the dev menu handles laptop requests the 60s timeout and one am burst per second
// in pilot/id mode it captures iq measures the tone and feeds the id decoder then repaints about twice a second
void Bench_Update(void)
{
    unsigned cmd=scanner_diag.request;
    if (cmd && cmd!=HOME) {
        scanner_diag.request=0;
        action(cmd);
        painted=clock10()-5000;
    }
    uint32_t now=clock10();
    if (mode && (RfTx_Poll() || now-started>=600000u)) stop("LOCK LOST OR TIMER ENDED");
    if ((mode==AM) && now-last_burst>=10000) {
        last_burst=now;
        if (burst()) ++scanner_diag.am_bursts;
        else { stop("AM TIMING / LOCK FAULT"); ++scanner_diag.errors; }
    }
    if (mode==PILOT || mode==ID) {
        uint32_t late=Ad7380_Capture(iq,PAIRS,RATE);
        scanner_diag.late+=late;
        ++scanner_diag.captures;
        pilot=measure(iq);
        if (mode==ID) id_sample(&reader,late?-1:pilot.symbol,(clock10()-started)/10);
        scanner_diag.snr_x10=(int32_t)lroundf(pilot.snr*10);
        scanner_diag.tone_hz=(int32_t)pilot.freq;
    }
    scanner_diag.mode=mode;
    scanner_diag.lock=Lmx2571_IsPowered() && ScannerHW_PllLocked();
    scanner_diag.hz=channels[channel];
    scanner_diag.frames=reader.frames;
    scanner_diag.rejected=reader.rejected;
    scanner_diag.id=reader.id;
    if (clock10()-painted>=4500) {
        painted=clock10();
        scanner_diag.fwd=RfTx_ReadFwdDetRaw();
        paint();
    }
    ++scanner_diag.heartbeat;
}

