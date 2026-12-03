"""Verify the running tag v2 counter using internal TIM2 pulses, then reset to PB4."""
import json
from pathlib import Path
import sys
import time
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bench

output = Path(__file__).with_name("tag-v2-counter-verification.json")
rcc_apbenr1 = 0x40021058
tim2, tim3 = 0x40000000, 0x40000400
def rd(addr):
    w = bench.words(bench.swd("-r32",hex(addr),4))
    assert len(w)==1
    return w[0]
def wr(*pairs):
    args=[]
    for addr,value in pairs:
        args.extend(("-w32",hex(addr),hex(value)))
    bench.swd(*args)
def external_input_config():
    return dict(pb4_mode=rd(0x50000400)>>8 & 3, pb4_af=rd(0x50000420)>>16 & 15,
                tim3_smcr=rd(tim3+8), tim3_ccmr1=rd(tim3+0x18),
                tim3_ccer=rd(tim3+0x20), tim3_cr1=rd(tim3))
def check_config():
    cfg=external_input_config()
    assert cfg==dict(pb4_mode=2,pb4_af=2,tim3_smcr=0x57,tim3_ccmr1=1,tim3_ccer=1,tim3_cr1=1),cfg
    return cfg

meta=json.loads((bench.here/"originals/tag-flash.json").read_text())
assert meta["uid"]==bench.identify("tag")
assert bench.snapshot("tag")["version"]==2
state={"source":"TIM2 update -> TIM3 ITR1; internal digital counter test, no RF stimulus","before":check_config(),"runs":[]}
try:
    wr((bench.symbol("tag")+4,0))
    wr((rcc_apbenr1,rd(rcc_apbenr1)|1))
    # No timer is routed to an output pin. TIM2 initially stopped, MMS=update.
    wr((tim2,0),(tim2+4,0x20),(tim2+0x28,0),(tim3+8,0x17))
    for hz in (10000,20000,50000):
        wr((tim2,0),(tim2+0x2c,4000000//hz-1),(tim2+0x24,0),(tim2,1))
        a=bench.snapshot("tag")
        time.sleep(2)
        b=bench.snapshot("tag")
        n=b["windows"]-a["windows"]
        assert n>=10
        vals=b["rises_per_100ms"][-min(n-1,16):]
        expected=1280*312*hz/4000000
        delta=(b["edges"]-a["edges"]) % (1<<32)
        tick_delta=b["ticks"]-a["ticks"]
        reported_hz=delta*4000000/(tick_delta*312)
        data=dict(nominal_Hz=hz,expected_per_window=expected,complete_window_counts=vals,
                  total_rises_between_reads=delta,tag_ticks_between_reads=tick_delta,
                  estimated_Hz_relative_to_tag_clock=round(reported_hz,1))
        state["runs"].append(data)
        print(data,flush=True)
        assert all(abs(v-expected)<expected*0.01 for v in vals),data
        assert abs(reported_hz/hz-1)<0.01
        if hz==50000: assert delta>65536
finally:
    bench.swd("-rst")
    time.sleep(.5)
    wr((bench.symbol("tag")+4,0))
    state["after"]=check_config()
    time.sleep(.5)
    state["after_reset_tag"]=bench.snapshot("tag")
    output.write_text(json.dumps(state,indent=2)+"\n")
