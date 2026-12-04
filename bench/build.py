"""Build both bench images from sibling STM32 and Tag checkouts."""
import os
from pathlib import Path
import subprocess as sp
import shutil
import tempfile
import sys

here = Path(__file__).resolve().parent
scanner_source = here.parent
tag_source = Path(os.environ.get("CTRLF_TAG_REPO", scanner_source.parent/"Tag"))
tools = Path.home()/".platformio/packages/toolchain-gccarmnoneeabi/bin"
bundles = Path(os.environ["LOCALAPPDATA"])/"stm32cube/bundles"
env = dict(os.environ, PATH=str(tools)+os.pathsep+os.environ["PATH"])
build = Path(tempfile.mkdtemp(prefix="ctrlrfdiag-"))
out = here/"streaming-images"
out.mkdir(exist_ok=True)
def run(*args, cwd=build):
    sp.run([str(x) for x in args], cwd=cwd, env=env, check=True)
def binutils(name):
    return tools/("arm-none-eabi-"+name+".exe")
def finish(elf, name):
    shutil.copy2(elf,out/(name+".elf"))
    run(binutils("objcopy"),"-O","binary",elf,out/(name+".bin"))
    run(binutils("size"),elf)
if "tag" in sys.argv or len(sys.argv)==1:
    tag = tag_source
    dev = tag/"Drivers/CMSIS/Device_ST_U0"
    link = (dev/"Source/Templates/gcc/linker/STM32U031xx_FLASH.ld").read_text(encoding="utf-8")
    ld = build/"tag.ld"
    ld.write_text(link.replace("(READONLY)",""))
    elf = build/"tag.elf"
    for name, tag_id in (("tag-diag",101), ("Kathleen-2026",2026), ("Allan-6769",6769),
                         ("Ava-420",420), ("Max-1111",1111)):
        run(binutils("gcc"),"-mcpu=cortex-m0plus","-mthumb","-Os","-g","-Wall","-Wextra",
            f"-DTAG_ID={tag_id}", "-DSTM32U031xx","-I"+str(tag/"Drivers/CMSIS/Include"),"-I"+str(dev/"Include"),
            "-ffunction-sections","-fdata-sections",tag/"Src/tag_diag.c",
            dev/"Source/Templates/system_stm32u0xx.c",dev/"Source/Templates/gcc/startup_stm32u031xx.s",
            "-T"+str(ld),"-Wl,--gc-sections","--specs=nano.specs","--specs=nosys.specs","-o",elf)
        finish(elf,name)
if "scanner" in sys.argv or len(sys.argv)==1:
    # Stage the working scanner sources so toolchain compatibility edits stay local.
    source = scanner_source
    scanner = build/"STM32"
    scanner.mkdir()
    for folder in ("cmake", "Core", "Drivers", "ThirdParty"):
        shutil.copytree(source/folder, scanner/folder)
    for name in ("CMakeLists.txt", "STM32F746xx_FLASH.ld", "startup_stm32f746xx.s"):
        shutil.copy2(source/name, scanner/name)
    ld = scanner/"STM32F746xx_FLASH.ld"
    ld.write_text(ld.read_text(encoding="utf-8").replace("(READONLY)",""))
    cmake = next(bundles.glob("cmake/*/bin/cmake.exe"))
    ninja = next(bundles.glob("ninja/*/bin/ninja.exe"))
    run(cmake,"-S",scanner,"-B",build/"b","-G","Ninja","-DCMAKE_MAKE_PROGRAM="+str(ninja),
        "-DCMAKE_TOOLCHAIN_FILE="+str(scanner/"cmake/gcc-arm-none-eabi.cmake"),"-DCMAKE_BUILD_TYPE=Release","-DCTRL_RF_FLOAT_PRINTF=OFF")
    run(cmake,"--build",build/"b","--parallel","8")
    finish(build/"b/SeniorDesign.elf","scanner-diag")


