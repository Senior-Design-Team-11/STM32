#include "main.h"
#include "ili9341.h"
#include "ft6206.h"
#include "ad7380.h"
#include "lmx2571.h"
#include "rf_tx.h"
#include "scanner_hw.h"
#include "bench_link.h"
#include "bench_dsp.h"
#include <stdio.h>
#include <string.h>

enum { OFF, PILOT, ID, AM, HARVEST, CHANNEL, STOP };
static const uint32_t channels[]={915000000,927250000,902750000};
static const char *const modes[]={"RF OFF","PILOT SNR","ID UPLINK","1 KHZ DOWNLINK","VDD / CW"};
static const char *const labels[]={"PILOT SNR","READ ID","AM 1 KHZ","VDD / CW","CHANNEL","STOP RF"};
/* Optional SWD evidence while the probe is still on this board. */
volatile struct {
    uint32_t magic, request, mode, hz, lock, fwd, captures, late, frames, id;
    int32_t snr_x10, tone_hz;
    uint32_t runs, errors, heartbeat, am_bursts, rejected;
} scanner_diag = {.magic=0x53444731};
static int16_t iq[PAIRS*2];
static int mode, channel;
static bool touched;
static Pilot pilot;
static IdReader reader;
static uint32_t started, painted, last_burst;
static const char *message="READY";
static char previous[4][48];
/* TIM5 is independent of the interrupt-masked ADC capture. At 10 kHz this
 * counter wraps after ~119 hours. Subtraction is unsigned throughout. */
static uint32_t clock10(void) { return TIM5->CNT; }
static void stop(const char *why)
{
    RfTx_Off();
    Lmx2571_PowerDown();
    mode=OFF;
    message=why;
}
static void line(unsigned row,const char *s)
{
    if (!strcmp(previous[row],s)) return;
    snprintf(previous[row],sizeof previous[row],"%s",s);
    int y=6+(int)row*21;
    ILI9341_FillRect(4,y,312,18,ILI9341_BLACK);
    ILI9341_DrawString(6,y,s,row ? ILI9341_WHITE : ILI9341_CYAN,row==0 ? 2 : 1);
}
static void paint(void)
{
    char s[48];
    snprintf(s,sizeof s,"%s  %lu.%02lu MHz",modes[mode],(unsigned long)(channels[channel]/1000000),
             (unsigned long)((channels[channel]/10000)%100));
    line(0,s);
    if (mode==PILOT || mode==ID) {
        snprintf(s,sizeof s,"PILOT %.1f dB @ %.0f Hz  %s",(double)pilot.snr,(double)pilot.freq,
                 pilot.snr>=15 ? "SEEN" : "WEAK");
    } else snprintf(s,sizeof s,"%s",message);
    line(1,s);
    if (reader.frames) snprintf(s,sizeof s,"LAST ID %u  CRC OK  FRAMES %lu",reader.id,(unsigned long)reader.frames);
    else if (mode==AM) snprintf(s,sizeof s,"BURSTS %lu   TAG PB4 / U2.1",(unsigned long)scanner_diag.am_bursts);
    else if (mode==HARVEST) snprintf(s,sizeof s,"MEASURE TAG C18 OR READ TAG VDD VIA SWD");
    else if (mode==ID) snprintf(s,sizeof s,"WAIT CRC  BITS %u/32   REJECT %lu",reader.synced?reader.bits:0,(unsigned long)reader.rejected);
    else snprintf(s,sizeof s,"LAST ID --");
    line(2,s);
    uint32_t elapsed=(clock10()-started)/10000;
    snprintf(s,sizeof s,"PLL %s  FWD %lu RAW  %lus LEFT",scanner_diag.lock?"LOCK":"OFF",
             (unsigned long)scanner_diag.fwd,(unsigned long)(mode && elapsed<60?60-elapsed:0));
    line(3,s);
}
void Bench_Init(void)
{
    __HAL_RCC_TIM5_CLK_ENABLE();
    TIM5->PSC=SCANNER_HW_TIM_CLK_HZ/10000-1;
    TIM5->ARR=0xffffffff;
    TIM5->EGR=TIM_EGR_UG;
    TIM5->CR1=TIM_CR1_CEN;
    stop("READY");
    spectrum_init();
    ILI9341_FillScreen(ILI9341_BLACK);
    if (FT6206_Init()!=HAL_OK) { message="TOUCH FAILED"; ++scanner_diag.errors; paint(); return; }
    for (unsigned i=0;i<6;++i) {
        int x=(i%2)*160+3, y=91+(i/2)*49;
        ILI9341_FillRect(x,y,154,44,i==5?ILI9341_RED:ILI9341_NAVY);
        ILI9341_DrawString(x+9,y+15,labels[i],ILI9341_WHITE,2);
    }
    paint();
}
static void action(unsigned choice)
{
    stop("RF OFF");
    if (choice==CHANNEL) { channel=(channel+1)%3; message="CHANNEL SELECTED"; return; }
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
    scanner_diag.frames=0;
    scanner_diag.id=0;
    message=choice==AM?"250 MS AM EVERY SECOND":"CARRIER ON  20 dB ATTENUATION";
    ++scanner_diag.runs;
}
/* AM occupies 250 ms per second. Bound blocking time and check lock and
 * RF timeout on every half-cycle. Hardware remains at 20 dB between bursts. */
static bool burst(void)
{
    uint32_t dier=TIM6->DIER;
    TIM6->DIER &= ~TIM_DIER_UIE;
    uint32_t start=clock10();
    bool ok=ScannerHW_ChipTimerStart(2000)==HAL_OK;
    for (unsigned n=0;ok && n<500;++n) {
        while (!(TIM6->SR & TIM_SR_UIF) && clock10()-start<3000) {}
        TIM6->SR=~TIM_SR_UIF;
        ok=clock10()-start<3000 && !RfTx_Poll() &&
           RfTx_SetAtten(n&1 ? 127 : 60)==RF_TX_OK && !(TIM6->SR & TIM_SR_UIF);
    }
    ScannerHW_ChipTimerStop();
    TIM6->SR=0;
    TIM6->DIER=dier;
    return ok && RfTx_SetAtten(80)==RF_TX_OK;
}
void Bench_Update(void)
{
    int16_t x,y;
    int press=FT6206_GetScreenTouch(&x,&y);
    unsigned cmd=scanner_diag.request;
    scanner_diag.request=0;
    if (press && !touched && x>=0 && x<320 && y>=91 && y<238)
        cmd=1u+(unsigned)(y-91)/49*2+(unsigned)x/160;
    touched=press;
    if (cmd) { action(cmd); painted=clock10()-5000; }
    uint32_t now=clock10();
    if (mode && (RfTx_Poll() || now-started>=600000u)) stop("LOCK LOST OR TIMER ENDED");
    if (mode==AM && now-last_burst>=10000) {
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

