// this is the DEV MENU (upper right DEV button on the home screen)
// its where the scanner actually talks to a tag pilot snr read id am downlink and plain carrier
// the tag detection math is in bench_dsp.h and the id decoder is in bench_link.h this file runs them
// and handles the screen buttons and the radio on/off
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

// every mode and button action gets a number
// OFF PILOT ID AM HARVEST are actual radio modes (1 to 4 turn rf on)
// CHANNEL STOP SELECT_RATE SELECT_DEPTH are just buttons that change a setting
// HOME and OPEN_DEV are only used when the laptop asks to switch screens over swd
enum { OFF, PILOT, ID, AM, HARVEST, CHANNEL, STOP, SELECT_RATE, SELECT_DEPTH, HOME, OPEN_DEV };
// the 3 freqs the CHANNEL button cycles through middle top and bottom of the 902 to 928 band
static const uint32_t channels[] = {915000000, 927250000, 902750000};
// am downlink rates the RATE button cycles through (in hz) default is 10khz
static const unsigned rates[] = {1000, 10000, 20000, 50000};
static unsigned rate_index = 1;
// am depth in quarter dB = how much quieter the low part of the am is vs the high part
// 0 3 6 12 dB and the last one is as deep as we can go (127 - 60 = 67 = 16.75 dB) which is the default
// the high level always stays at the safety minimum so only the low level moves during a depth sweep
static const uint8_t depths[] = {0, 12, 24, 48, PE43711_MAX_QDB-RF_TX_MIN_ATTEN_QDB};
static unsigned depth_index = sizeof depths / sizeof depths[0] - 1;
// the 8 buttons in screen order left to right top to bottom
static const unsigned choices[] = {PILOT, ID, AM, SELECT_DEPTH, HARVEST, CHANNEL, SELECT_RATE, STOP};
// the text on each of those buttons (same order)
static const char *const labels[] = {"PILOT SNR", "READ ID", "AM", "DEPTH", "VDD / CW", "CHANNEL", "RATE", "STOP RF"};
// the big title at the top for each radio mode
static const char *const modes[] = {
    [OFF]="RF OFF", [PILOT]="PILOT SNR", [ID]="ID UPLINK", [AM]="AM DOWNLINK",
    [HARVEST]="VDD / CW"
};
// status block the laptop can read (and poke) over swd while the debugger is plugged in
// magic is SDG1 in ascii so the tools can find it request is where the laptop writes a command
// everything else is a copy of whats going on mode freq lock captures last id snr counters etc
volatile struct {
    uint32_t magic, request, mode, hz, lock, fwd, captures, late, frames, id;
    int32_t snr_x10, tone_hz;
    uint32_t runs, errors, heartbeat, am_bursts, rejected;
    uint32_t rate_hz, in_menu, high_raw, low_raw, pairs, depth_qdb;
} scanner_diag = {.magic=0x53444731};
// raw adc data for one capture I0 Q0 I1 Q1 ... (4096 pairs so 8192 numbers)
// 8192 x 2 bytes = 16kB static so it doesnt go on the stack
static int16_t iq[PAIRS*2];
// mode = what the radio is doing rn channel = index into channels[]
static int mode, channel;

// latest tone measurement from bench_dsp.h
static Pilot pilot;
// the id decoders memory from bench_link.h
static IdReader reader;
// started = when the current mode began painted = last screen refresh last_burst = last am burst (all in clock10 ticks)
static uint32_t started, painted, last_burst;
// the status message on line 2 when not in pilot/id mode
static const char *message="READY";
// what each of the 4 status lines said last time so we only redraw lines that changed
static char previous[4][48];
// reads TIM5 which counts at 10khz so this is our clock in 0.1ms ticks
// it keeps counting even while the adc capture has interrupts off and only wraps after like 119 hours
static uint32_t clock10(void) { return TIM5->CNT; }
// turns the pa and pll off goes back to RF OFF mode and shows why on screen
static void stop(const char *why)
{
    // amp off first then the pll (carrier) off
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
    // same text as last time skip it
    if (!strcmp(previous[row],s)) return;
    snprintf(previous[row],sizeof previous[row],"%s",s);
    // each line is 21 pixels below the last one
    int y=6+(int)row*21;
    // black out the old text (row 0 is shorter so it doesnt cover the HOME button)
    ILI9341_FillRect(4,y,row ? 312 : 250,18,ILI9341_BLACK);
    // row 0 is the big cyan title the rest are small white text
    ILI9341_DrawString(6,y,s,row ? ILI9341_WHITE : ILI9341_CYAN,row==0 ? 2 : 1);
}
// fills in the 4 status lines mode then pilot snr or am readings then last id then freq pll lock and time left
static void paint(void)
{
    char s[48];
    // line 0 the mode name
    snprintf(s,sizeof s,"%s",modes[mode]);
    line(0,s);
    // line 1 in pilot/id mode show the tone snr and freq SEEN means 15dB or better otherwise its the status message
    // 15dB is just for the screen the actual tone decision in bench_dsp.h only needs 5dB
    if (mode==PILOT || mode==ID) {
        snprintf(s,sizeof s,"PILOT %.1f dB @ %.0f Hz  %s",(double)pilot.snr,(double)pilot.freq,
                 pilot.snr>=15 ? "SEEN" : "WEAK");
    } else snprintf(s,sizeof s,"%s",message);
    line(1,s);
    // line 2 depends on the mode
    // am with detector readings = burst count plus power detector high and low (shows the am depth is real)
    if ((mode==AM) && scanner_diag.pairs)
        snprintf(s,sizeof s,"BURSTS %lu   FWD HI %lu  LO %lu", (unsigned long)scanner_diag.am_bursts,
                 (unsigned long)scanner_diag.high_raw, (unsigned long)scanner_diag.low_raw);
    // am without readings (faster rates) = burst count plus a reminder of which tag pin to probe
    else if (mode==AM) snprintf(s,sizeof s,"BURSTS %lu   TAG PB4 / U2.1",(unsigned long)scanner_diag.am_bursts);
    // plain carrier mode = reminder to measure the tags voltage
    else if (mode==HARVEST) snprintf(s,sizeof s,"MEASURE TAG C18 OR READ TAG VDD VIA SWD");
    // got an id = show it THIS is the line that says LAST ID 29162 CRC OK
    else if (reader.frames) snprintf(s,sizeof s,"LAST ID %u  CRC OK  FRAMES %lu",reader.id,(unsigned long)reader.frames);
    // id mode still waiting = how many bits so far out of 32 and how many rejects
    else if (mode==ID) snprintf(s,sizeof s,"WAIT CRC  BITS %u/32   REJECT %lu",reader.synced?reader.bits:0,(unsigned long)reader.rejected);
    else snprintf(s,sizeof s,"LAST ID --");
    line(2,s);
    // line 3 freq pll lock power detector reading and seconds left of the 60s run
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
        // 2 columns 160px apart 4 rows 38px apart starting at y 89
        int x = (i % 2) * 160 + 3, y = 89 + (i / 2) * 38;
        char label[18];
        // depth button shows the dB like DEPTH 16.75
        if (choices[i] == SELECT_DEPTH)
            snprintf(label, sizeof label, "DEPTH %u.%02u", depths[depth_index]/4u, depths[depth_index]%4u*25u);
        // am and rate buttons show the khz like AM 10 kHz
        else if (choices[i] == AM || choices[i] == SELECT_RATE)
            snprintf(label, sizeof label, "%s %u kHz", labels[i], rates[rate_index] / 1000);
        else snprintf(label, sizeof label, "%s", labels[i]);
        // stop rf is red everything else is navy
        ILI9341_FillRect(x, y, 154, 34, choices[i] == STOP ? ILI9341_RED : ILI9341_NAVY);
        ILI9341_DrawString(x+8, y+9, label, ILI9341_WHITE, 2);
    }
}

// opens the dev menu stops locate starts the TIM5 clock makes sure rf is off and draws everything
void Bench_Enter(void)
{
    // locate and the dev menu both want the radio so make sure locate is off
    Locate_Stop();
    // set TIM5 to count at 10khz (108mhz / 10800) and let it run all the way to the max before wrapping
    __HAL_RCC_TIM5_CLK_ENABLE();
    TIM5->PSC=SCANNER_HW_TIM_CLK_HZ/10000-1;
    TIM5->ARR=0xffffffff;
    TIM5->EGR=TIM_EGR_UG;
    TIM5->CR1=TIM_CR1_CEN;
    // start with rf off
    stop("READY");
    // build the hann window for the tone detector
    spectrum_init();
    // forget the old status text so every line gets drawn fresh
    memset(previous, 0, sizeof previous);
    // draw the screen black background HOME button in the top right then the 8 buttons
    ILI9341_FillScreen(ILI9341_BLACK);
    ILI9341_FillRect(258, 2, 59, 30, ILI9341_NAVY);
    ILI9341_DrawString(263, 10, "HOME", ILI9341_WHITE, 2);
    buttons();
    // tell the laptop were in the menu and what the settings are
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
    // open dev only counts on the home screen go home only counts inside the dev menu
    if ((on_home && cmd==OPEN_DEV) || (in_dev && cmd==HOME)) {
        scanner_diag.request=0;
        return true;
    }
    // outside the dev menu any other request is ignored and cleared (inside it Bench_Update handles them)
    if (!in_dev && cmd) scanner_diag.request=0;
    return false;
}
// runs whatever dev button got pressed channel rate and depth just cycle to the next option
// pilot id am and cw power up the pll (and adc if needed) and turn the carrier on at 20db attenuation
static void action(unsigned choice)
{
    // every button turns rf off first so you always start clean
    stop("RF OFF");
    // CHANNEL go to the next of the 3 freqs
    if (choice==CHANNEL) { channel=(channel+1)%3; message="CHANNEL SELECTED"; return; }
    // RATE go to the next am rate and redraw the buttons so the label updates
    if (choice==SELECT_RATE) {
        rate_index=(rate_index+1) % (sizeof rates / sizeof rates[0]);
        scanner_diag.rate_hz=rates[rate_index];
        message="RATE SELECTED";
        buttons();
        return;
    }
    // DEPTH go to the next am depth and redraw the buttons
    if (choice==SELECT_DEPTH) {
        depth_index=(depth_index+1) % (sizeof depths / sizeof depths[0]);
        scanner_diag.depth_qdb=depths[depth_index];
        message="AM DEPTH SELECTED (dB)";
        buttons();
        return;
    }
    // only PILOT ID AM and HARVEST (1 to 4) turn the radio on STOP RF just stops (already done above)
    if (choice<1 || choice>HARVEST) return;
    // radio on in order
    //   1 pll on at the chosen freq and wait for lock (thats the carrier)
    //   2 for pilot and id also start the adc since those modes listen
    //   3 amp on with 80 quarter dB = 20 dB of attenuation
    // if any step fails turn it all back off
    if (Lmx2571_PowerUp(channels[channel])!=HAL_OK ||
        ((choice==PILOT || choice==ID) && Ad7380_Init()!=HAL_OK) ||
        RfTx_On(80)!=RF_TX_OK) {
        stop("PLL / ADC / TX START FAILED"); ++scanner_diag.errors; return;
    }
    // radio is on now start the mode and reset everything
    mode=choice;
    started=clock10();
    // pretend the last am burst was 1s ago so the first one goes right away
    last_burst=started-10000u;
    // fresh id decoder level -1 means we dont know which tone is on yet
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
    // turn off the TIM6 interrupt while we watch its flag by hand (put back at the end)
    uint32_t dier=TIM6->DIER;
    TIM6->DIER &= ~TIM_DIER_UIE;
    // only measure the power detector at 10khz or slower faster than that theres no time for an adc read each half cycle
    const bool sample_detector=rates[rate_index]<=10000;
    if (sample_detector) {
        // turn the stm32s own adc on and let it settle for the paired readings
        // rf_test only gets to use the detector again after this burst is done
        ADC1->CR2 |= ADC_CR2_ADON;
        HAL_Delay(1);
        ADC1->SR=0;
    }
    uint32_t start=clock10();
    unsigned hz=rates[rate_index];
    // high = loud (attenuation at the safety min) low = quieter by the chosen depth
    const uint8_t low_level_atten=RF_TX_MIN_ATTEN_QDB + depths[depth_index];
    uint32_t high_sum=0, low_sum=0, count=0;
    // TIM6 ticks twice per am cycle (once per half) so 2 x the rate
    bool ok=ScannerHW_ChipTimerStart(2u*hz)==HAL_OK;
    // hz/2 half cycles at 2*hz per second = 0.25s = the 250ms burst
    for (unsigned edge=0; ok && edge<hz/2; ++edge) {
        // wait for the next tick (give up if the whole burst takes over 300ms)
        while (!(TIM6->SR & TIM_SR_UIF) && clock10()-start<3000) {}
        TIM6->SR=~TIM_SR_UIF;
        // bail out if we ran too long or the safety check turned the amp off
        if (clock10()-start>=3000 || RfTx_Poll()) { ok=false; break; }
        // even half cycles are high odd ones are low
        bool high=(edge & 1u)==0;
        ok=RfTx_SetAtten(high ? RF_TX_MIN_ATTEN_QDB : low_level_atten)==RF_TX_OK;
        // measure the same spot (middle) of each half cycle and skip the first 32 edges while things settle
        // takes 32 high/low pairs (edges 32 to 95) at 10khz the middle leaves 25us for the adc read
        if (ok && sample_detector && edge>=32 && edge<96) {
            // wait until halfway through this half cycle
            while (TIM6->CNT < (TIM6->ARR+1u)/2u && !(TIM6->SR & TIM_SR_UIF) &&
                   clock10()-start<3000) {}
            // start an adc read of the power detector and wait for it to finish
            ADC1->CR2 |= ADC_CR2_SWSTART;
            while (!(ADC1->SR & ADC_SR_EOC) && !(TIM6->SR & TIM_SR_UIF) &&
                   clock10()-start<3000) {}
            bool valid=(ADC1->SR & ADC_SR_EOC)!=0;
            uint16_t raw=(uint16_t)ADC1->DR;
            // add the reading to the high or low total
            if (!valid || clock10()-start>=3000) ok=false;
            else if (high) high_sum+=raw;
            else { low_sum+=raw; ++count; }
        }
        // if the next tick already happened we fell behind so the timing is wrong
        if (TIM6->SR & TIM_SR_UIF) ok=false;
    }
    // clean up stop the timer adc off and put the interrupt setting back
    ScannerHW_ChipTimerStop();
    if (sample_detector) ADC1->CR2 &= ~ADC_CR2_ADON;
    TIM6->SR=0;
    TIM6->DIER=dier;
    // save the average high and low detector readings so the screen and laptop can see the am depth
    if (ok && count) {
        scanner_diag.high_raw=high_sum/count;
        scanner_diag.low_raw=low_sum/count;
        scanner_diag.pairs=count;
    }
    // go back to the normal 20dB between bursts
    return ok && RfTx_SetAtten(80)==RF_TX_OK;
}
// handles a tap in the dev menu returns true if HOME was tapped otherwise figures out which of the 8 buttons it was
bool Bench_Press(int16_t x, int16_t y)
{
    // HOME button in the top right
    if (x>=258 && x<317 && y>=2 && y<32) return true;
    // outside the button area
    if (x<3 || x>=317 || y<89 || y>=237) return false;
    // which column (0 or 1) and which row (0 to 3)
    unsigned col=(unsigned)x/160, row=(unsigned)(y-89)/38;
    // tapped in the little gap between buttons so ignore it
    if ((unsigned)x%160<3 || (unsigned)x%160>=157 || (y-89)%38>=34) return false;
    action(choices[row*2+col]);
    // force a screen refresh on the next update
    painted=clock10()-5000;
    return false;
}

// runs every loop while in the dev menu handles laptop requests the 60s timeout and one am burst per second
// in pilot/id mode it captures iq measures the tone and feeds the id decoder then repaints about twice a second
void Bench_Update(void)
{
    // did the laptop ask for something (same as pressing a button) go home is handled in Bench_TakeNavigation
    unsigned cmd=scanner_diag.request;
    if (cmd && cmd!=HOME) {
        scanner_diag.request=0;
        action(cmd);
        painted=clock10()-5000;
    }
    uint32_t now=clock10();
    // stop if the amp safety check tripped (lock lost or 2 min) or this mode has run 60s (600000 ticks)
    if (mode && (RfTx_Poll() || now-started>=600000u)) stop("LOCK LOST OR TIMER ENDED");
    // am mode one 250ms burst every second (10000 ticks)
    if ((mode==AM) && now-last_burst>=10000) {
        last_burst=now;
        if (burst()) ++scanner_diag.am_bursts;
        else { stop("AM TIMING / LOCK FAULT"); ++scanner_diag.errors; }
    }
    // THE TAG ID LOOP (pilot and id modes)
    if (mode==PILOT || mode==ID) {
        // 1 capture 4096 I/Q pairs (about 12ms) late = how many samples missed their slot
        //   this blocks until the whole capture is done
        uint32_t late=Ad7380_Capture(iq,PAIRS,RATE);
        scanner_diag.late+=late;
        ++scanner_diag.captures;
        // 2 tag detection which tone is there (bench_dsp.h)
        pilot=measure(iq);
        // 3 in id mode feed the tone into the decoder with the time in ms since the mode started (bench_link.h)
        //   a late capture gets sent as -1 so bad timing can never turn into a wrong bit
        //   clock10 counts 0.1ms ticks so /10 turns it into ms
        if (mode==ID) id_sample(&reader,late?-1:pilot.symbol,(clock10()-started)/10);
        // copy the snr and freq out for the laptop (snr x10 so it fits in an int)
        scanner_diag.snr_x10=(int32_t)lroundf(pilot.snr*10);
        scanner_diag.tone_hz=(int32_t)pilot.freq;
    }
    // copy the current state into the swd block so the laptop can see it
    scanner_diag.mode=mode;
    scanner_diag.lock=Lmx2571_IsPowered() && ScannerHW_PllLocked();
    scanner_diag.hz=channels[channel];
    scanner_diag.frames=reader.frames;
    scanner_diag.rejected=reader.rejected;
    scanner_diag.id=reader.id;
    // redraw the status about twice a second (4500 ticks = 0.45s) and read the power detector while were at it
    if (clock10()-painted>=4500) {
        painted=clock10();
        scanner_diag.fwd=RfTx_ReadFwdDetRaw();
        paint();
    }
    // goes up every pass so the laptop can tell the loop is still running
    ++scanner_diag.heartbeat;
}
