"""Back up, install, restore, or monitor a connected CTRL+RF bench board."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

here = Path(__file__).resolve().parent
image_dir = here/"images"
default_cli = Path(os.environ["LOCALAPPDATA"])/"stm32cube/bundles/programmer/2.23.0/bin/STM32_Programmer_CLI.exe"
default_nm = Path.home()/".platformio/packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-nm.exe"
cli = Path(os.environ.get("CTRLF_PROGRAMMER", default_cli))
nm = Path(os.environ.get("CTRLF_ARM_NM", default_nm))
targets = {"scanner":(0x449,1048576,0x1ff0f420,0x53444731), "tag":(0x459,65536,0x1fff3e50,0x54444731)}
def swd(*ops, mode="HOTPLUG"):
    p=subprocess.run([str(cli),"-c","port=SWD","mode="+mode,"freq=1000",*map(str,ops)],capture_output=True,timeout=120)
    s=re.sub(r"\x1b\[[0-9;]*m","",p.stdout.decode(errors="replace")+p.stderr.decode(errors="replace"))
    if p.returncode or re.search(r"(?:Error:|No STM32 target|No debug probe)",s,re.I):
        raise RuntimeError(s[-1800:])
    return s
def words(s):
    return [int(word,16) for line in s.splitlines() if re.match(r"\s*0x\w+\s*:",line)
            for word in line.split(":")[1].split() if re.fullmatch(r"[a-fA-F0-9]{8}",word)]
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def symbol(board):
    text=subprocess.check_output([str(nm),str(image_dir/(board+"-diag.elf"))],text=True)
    return int(re.search(r"^(\w+) D "+board+r"_diag$",text,re.M)[1],16)
def snapshot(board):
    count=50 if board=="tag" else (36 if image_dir.name=="streaming-images" else 23)
    s=swd("-r32",hex(symbol(board)),4*count)
    w=words(s)
    if len(w)!=count or w[0]!=targets[board][3]: raise ValueError("Diagnostic mailbox unavailable")
    names=("magic mode requested_id ticks edges pb4 vdd_mv min_mv max_mv adc_raw adc_errors tx_frames active_id version windows"
           if board=="tag" else "magic request mode hz lock fwd captures late frames id snr_x10 tone_hz runs errors heartbeat am_bursts rejected rate_hz in_menu fwd_high_raw fwd_low_raw fwd_pairs depth_qdb").split()
    if board=="scanner" and count==36:
        names.extend(("missed_halves","max_service_cycles","dma_faults","fast_frames"))
        if w[27]==0x44455632:
            names.extend(("layout_magic","pilot_confirmed","target_detected","id_bits","level_dbfs",
                          "heading_cdeg","bearing_cdeg","i_peak_peak","q_peak_peak"))
    row=dict(zip(names,w))
    if board=="tag":
        if row["version"]>=3:
            row.update(rx_frames=w[47], rx_matches=w[48], last_rx_id=w[49])
        n=w[14]
        row["rises_per_100ms"]=[w[15+i%32] for i in range(max(0,n-32),n)]
    else:
        for field in ("snr_x10","level_dbfs","heading_cdeg","bearing_cdeg"):
            if field in row and row[field]>=2**31: row[field]-=2**32
    voltage=re.search(r"Voltage\s*:\s*([\d.]+)",s)
    row["probe_v"]=float(voltage[1]) if voltage else None
    return row
def identify(board):
    device,size,uid_addr,_=targets[board]
    info=swd("-r32",hex(uid_addr),12)
    uid=words(info)
    m=re.search(r"Device ID\s*:\s*0x(\w+)",info)
    if not m or int(m[1],16)!=device or len(uid)!=3: raise ValueError("Wrong board or device")
    capacity=re.search(r"(?:NVM|Flash) size\s*:\s*(\d+)\s*([KM])",info,re.I)
    if not capacity or int(capacity[1])*({"K":1024,"M":1048576}[capacity[2].upper()])!=size:
        raise ValueError("Unexpected flash capacity")
    return [f"{word:08X}" for word in uid]
def deploy(board,restore=False):
    _,size,_,_=targets[board]
    uid=identify(board)
    orig=here/"originals"/(board+"-flash.bin")
    meta=orig.with_suffix(".json")
    img=image_dir/(board+"-diag.bin")
    with tempfile.TemporaryDirectory() as tmp:
        def read(name,count):
            path=Path(tmp)/name
            swd("-u","0x08000000",count,path)
            if path.stat().st_size!=count: raise ValueError("Incomplete flash read")
            return path
        live=read("live.bin",size)
        if meta.exists():
            m=json.loads(meta.read_text())
            if m["uid"]!=uid or m["sha256"]!=digest(orig): raise ValueError("Backup or board mismatch")
        else:
            if restore: raise ValueError("No verified backup metadata")
            check=read("verify.bin",size)
            if digest(live)!=digest(check): raise ValueError("Backup reads differ")
            if orig.exists() and digest(orig)!=digest(live): raise ValueError("Previous original differs")
            if not orig.exists(): orig.write_bytes(live.read_bytes())
            meta.write_text(json.dumps(dict(uid=uid,bytes=size,sha256=digest(orig)),indent=2))
        if not restore and digest(live)!=digest(orig) and live.read_bytes()[:img.stat().st_size]!=img.read_bytes():
            raise ValueError("Live firmware differs from both saved original and this test image")
        dest=orig if restore else img
        info=swd("-d",dest,"0x08000000","-v","-rst",mode="NORMAL")
        if "verified successfully" not in info.lower(): raise ValueError("Program verification incomplete")
        if digest(read("after.bin",dest.stat().st_size))!=digest(dest): raise ValueError("Readback differs")
        print(json.dumps(dict(action="restore" if restore else "install",board=board,uid=uid,sha256=digest(dest),original=digest(orig))))
def main():
    global image_dir
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("board",choices=targets)
    p.add_argument("action",choices=["install","restore","monitor","quiet","pilot","id"])
    p.add_argument("--id",type=int)
    p.add_argument("--seconds",type=float,default=0)
    p.add_argument("--label",default="bench")
    p.add_argument("--streaming",action="store_true",help="Use the experimental Manchester firmware and its SWD symbols")
    a=p.parse_args()
    if a.streaming:
        image_dir=here/"streaming-images"
    stamp=datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    log=here/"evidence"/(stamp+"-"+a.board+"-"+re.sub(r"[^a-zA-Z0-9_-]","_",a.label)+".jsonl")
    if a.action in ("install","restore"):
        deploy(a.board,a.action=="restore")
        return
    identify(a.board)
    if a.action!="monitor":
        if a.board!="tag": p.error("Mode controls use the tag debugger")
        snapshot("tag")
        if a.id is not None:
            if not 0<=a.id<=65535: p.error("ID must be 0..65535")
            swd("-w32",hex(symbol("tag")+8),hex(a.id))
        swd("-w32",hex(symbol("tag")+4),{"quiet":0,"pilot":1,"id":2}[a.action])
    end=time.monotonic()+a.seconds
    with log.open("x") as f:
        while True:
            row=snapshot(a.board)
            row["time"]=datetime.datetime.now().astimezone().isoformat()
            print(json.dumps(row),flush=True)
            f.write(json.dumps(row)+"\n")
            f.flush()
            if time.monotonic()>=end: break
            time.sleep(.35)
if __name__=="__main__": main()

