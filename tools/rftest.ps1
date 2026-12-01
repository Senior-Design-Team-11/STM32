# RF bring-up from a Windows PC over SWD. Same commands as tools/rftest.sh (Mac/Linux).
# See Core/Inc/app/rf_test.h. Connects in HOTPLUG mode: the board keeps running.
#
#   .\tools\rftest.ps1 status              show PLL / amplifier / attenuator / FWD_DET
#   .\tools\rftest.ps1 pll-on [MHz]        power up the synthesizer and lock (default 915)
#   .\tools\rftest.ps1 freq MHz            retune (PLL must be on), e.g. 902.75
#   .\tools\rftest.ps1 tx-on [dB]          amplifier on, attenuator at dB (default 31.75 = lowest power)
#   .\tools\rftest.ps1 atten dB            change attenuation, 0.25 dB steps
#   .\tools\rftest.ps1 tx-off              amplifier off (PLL stays locked)
#   .\tools\rftest.ps1 capture [N] [file]  record N x 10 ms of raw I/Q (default 4, max 6) -> file (default capture.bin)
#   .\tools\rftest.ps1 sweep [file] [hops]  ranging sweep: hop across the band, one short block per channel
#                                          (default sweep.bin, 20 hops spread over 902.75..927.25 MHz)
#   .\tools\rftest.ps1 locate [MHz]        live direction finding (PLL + amplifier on): sweep the
#                                          scanner slowly left/right past the tag, watch the arrow.
#                                          With MHz (e.g. 915): that frequency only, for receiver
#                                          debugging; status then shows strength + phase live
#   .\tools\rftest.ps1 iq [N]              record one block at the current frequency and print it here:
#                                          first N raw I/Q samples (default 10) + the tag tone on I vs Q
#   .\tools\rftest.ps1 locate-dump [file]  stop it and save the log (default locate.bin)
#   .\tools\rftest.ps1 off                 everything off (amplifier, then PLL)
#
# If PowerShell refuses to run scripts:  powershell -ExecutionPolicy Bypass -File .\tools\rftest.ps1 status
#
# The addresses below come from the .elf this script was written for. If the scanner
# firmware is rebuilt, update them on the Mac with:
#   arm-none-eabi-nm -S build/Debug/SeniorDesign.elf | grep -E "g_rftest|g_ctrlf_capture"
# (status checks the mailbox magic, so a stale address fails loudly, not silently).

param(
    [Parameter(Position = 0)] [string]$Cmd = "status",
    [Parameter(Position = 1)] [string]$Arg1,
    [Parameter(Position = 2)] [string]$Arg2,
    [Parameter(Position = 3)] [string]$Arg3
)
$ErrorActionPreference = "Stop"

$BoxAddr = 0x2002AB80        # g_rftest (96 bytes)
$CapAddr = 0x200005A0        # g_ctrlf_capture
$CapSize = 0x20000           # 128 KB

# ---- find STM32_Programmer_CLI.exe ------------------------------------------------
$Cli = $env:STM32_PROGRAMMER_CLI
if (-not $Cli) {
    $c = Get-Command STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue
    if ($c) { $Cli = $c.Source }
}
if (-not $Cli) {
    foreach ($root in @("C:\ST", "C:\Program Files\STMicroelectronics", "C:\Program Files")) {
        if (Test-Path $root) {
            $f = Get-ChildItem $root -Recurse -Filter STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($f) { $Cli = $f.FullName; break }
        }
    }
}
if (-not $Cli) { Write-Error "STM32_Programmer_CLI.exe not found (install STM32CubeProgrammer or STM32CubeIDE)"; exit 1 }


# ---- I/Q summary, computed on the PC (C# for speed) --------------------------------
$IqCode = @"
using System;
public static class IqStats {
    // Fundamental of the tag tone on one channel at f (complex amplitude, counts)
    static void Proj(short[] x, int n, double rate, double f, out double re, out double im) {
        double m = 0; for (int k = 0; k < n; k++) m += x[k]; m /= n;
        re = 0; im = 0;
        for (int k = 0; k < n; k++) {
            double a = -2 * Math.PI * f * k / rate, v = x[k] - m;
            re += v * Math.Cos(a); im += v * Math.Sin(a);
        }
        re *= 2.0 / n; im *= 2.0 / n;
    }
    public static double[] Analyze(short[] i, short[] q, int n, double rate) {
        // find the tone between 1.9 and 2.4 kHz using both channels
        double bestF = 0, bestP = -1;
        for (double f = 1900; f <= 2400; f += 2) {
            double ar, ai, br, bi; Proj(i, n, rate, f, out ar, out ai); Proj(q, n, rate, f, out br, out bi);
            double p = ar*ar + ai*ai + br*br + bi*bi; if (p > bestP) { bestP = p; bestF = f; }
        }
        double ir, ii, qr, qi; Proj(i, n, rate, bestF, out ir, out ii); Proj(q, n, rate, bestF, out qr, out qi);
        // noise: same projection a few hundred Hz away
        double ns = 0; int nn = 0;
        foreach (double df in new double[] { -600, -450, -300, 300, 450, 600 }) {
            double a, b, c, d; Proj(i, n, rate, bestF + df, out a, out b); Proj(q, n, rate, bestF + df, out c, out d);
            ns += a*a + b*b + c*c + d*d; nn += 2;
        }
        double ai2 = Math.Sqrt(ir*ir + ii*ii), aq = Math.Sqrt(qr*qr + qi*qi);
        // tag step direction in the I/Q plane: sign of I relative to Q from their relative phase
        double sgn = (ir*qr + ii*qi) >= 0 ? 1 : -1;
        double ang = Math.Atan2(aq, sgn * ai2) * 180 / Math.PI;
        double mi = 0, mq = 0, si = 0, sq = 0;
        for (int k = 0; k < n; k++) { mi += i[k]; mq += q[k]; } mi /= n; mq /= n;
        for (int k = 0; k < n; k++) { si += (i[k]-mi)*(i[k]-mi); sq += (q[k]-mq)*(q[k]-mq); }
        return new double[] { bestF, ai2, aq, Math.Sqrt(ns / nn), ang, mi, Math.Sqrt(si/n), mq, Math.Sqrt(sq/n) };
    }
}
"@

function Hex([uint32]$v) { "0x{0:X8}" -f $v }

# One SWD session. Retries when the connection itself fails (before anything runs).
function Swd([string[]]$ops) {
    $out = ""
    $ErrorActionPreference = "Continue"   # PS 5.1 turns native stderr into errors under "Stop"
    for ($try = 1; $try -le 5; $try++) {
        $out = (& $Cli -c port=SWD mode=HOTPLUG freq=4000 @ops 2>&1 | Out-String) -replace "\x1b\[[0-9;]*m", ""
        if ($out -notmatch "No STM32 target found|Unable to get core ID|DEV_USB_COMM_ERR|DEV_CONNECT_ERR|DEV_TARGET_CMD_ERR|No debug probe") {
            return $out
        }
        Start-Sleep -Milliseconds 500
    }
    ($out -split "`n" | Select-String -Pattern "error|voltage" | Select-Object -Last 3) | ForEach-Object { Write-Host $_ }
    Write-Error "Could not connect over SWD after 5 tries (Tag-Connect seated on J6? ST-LINK stuck -> replug it)"
    exit 1
}

# Parse the first 24 words of a -r32 dump into $script:W.
function Parse-Box([string]$out) {
    $words = @()
    foreach ($line in ($out -split "`n")) {
        if ($line -match "^\s*0x[0-9A-Fa-f]+\s*:\s*(.*)$") {
            foreach ($v in ($Matches[1].Trim() -split "\s+")) {
                if ($v -match "^[0-9A-Fa-f]{8}$") { $words += [Convert]::ToUInt32($v, 16) }
            }
        }
        if ($words.Count -ge 24) { break }
    }
    if ($words.Count -lt 24) { Write-Host $out; Write-Error "Unexpected read output"; exit 1 }
    $script:W = $words
}

function Read-Box { Parse-Box (Swd @("-r32", (Hex $BoxAddr), "96")) }

function Signed([uint32]$v) { [BitConverter]::ToInt32([BitConverter]::GetBytes($v), 0) }

function Result-Text([int]$r) {
    switch ($r) {
        0  { "OK" }
        '-1' { "unknown command" }
        '-2' { "bad argument" }
        '-3' { "PLL programmed but did NOT lock (no PLL_LOCK). Check the 40 MHz reference, 3V3_PLL, D24" }
        '-4' { "PLL is off: run pll-on first" }
        '-5' { "refused: PLL not locked, amplifier stays off" }
        '-6' { "SPI3 write failed" }
        '-7' { "not implemented yet" }
        '-8' { "AD7380 ADC didn't answer (CONFIGURATION2 readback 0x{0:X4}, expected 0x?100). RF board powered? J3 ribbon in?" -f $script:W[16] }
        '-9' { "capture buffer full" }
        '-10' { "amplifier is off: run tx-on first" }
        default { "error $r" }
    }
}

function Qdb-Text([uint32]$q) { "{0}.{1:D2} dB" -f [int][math]::Floor($q / 4), [int](($q % 4) * 25) }

function Print-Status($prevHb) {
    Read-Box
    $W = $script:W
    if ($W[0] -ne 0x52465453) {
        Write-Error ("Mailbox not found at {0} (read 0x{1:X8}). Wrong firmware, or it was rebuilt: update `$BoxAddr in this script." -f (Hex $BoxAddr), $W[0])
        exit 1
    }
    $st = $W[7]
    $pll = if ($st -band 1) { "powered" } else { "off" }
    if ($st -band 2) { $pll += (", LOCKED at {0:N3} MHz" -f ($W[8] / 1000.0)) }
    elseif ($st -band 1) { $pll += ", NOT locked" }
    Write-Host ("PLL        : " + $pll)
    if ($st -band 4) { Write-Host ("Amplifier  : ON (auto-off in {0} s)" -f [math]::Floor($W[11] / 1000)) }
    else { Write-Host "Amplifier  : off" }
    if ($st -band 8) { Write-Host "             (was turned off by the safety timer or loss of lock)" }
    Write-Host ("Attenuator : {0}  (minimum while transmitting: {1})" -f (Qdb-Text $W[9]), (Qdb-Text $W[13]))
    Write-Host ("FWD_DET    : {0} / 4095 raw ({1:N3} V)" -f $W[10], ($W[10] * 3.3 / 4095))
    if ($W[14] -gt 0) {
        $warn = if ($W[15] -gt 0) { "  <- sample timing NOT clean" } else { "" }
        Write-Host ("Capture    : {0} records, {1} bytes, {2} late samples{3}" -f $W[14], $W[17], $W[15], $warn)
        if ($W[18] -gt 0) { Write-Host ("ADC timing : {0} ns per sample (budget 3000 ns at 333 kS/s)" -f $W[18]) }
    }
    if (($W[19] -band 0xFF) -ne 0) {
        $ls = @("off", "searching for the tag's tone", "tracking (sweep left/right past the tag)", "BEARING FOUND")[[int]($W[19] -band 0xFF)]
        $ph = [int](($W[19] -shr 16) -band 0xFFFF); if ($ph -ge 32768) { $ph -= 65536 }
        $b = Signed $W[22]
        $bt = if ($b -ge 0) { "{0:N1} deg" -f ($b / 100.0) } else { "-" }
        Write-Host ("Locate     : {0}; {1} readings; heading {2:N1} deg; bearing {3}; strength {4:N2} mV; phase {5} deg" -f `
            $ls, $W[20], ((Signed $W[21]) / 100.0), $bt, ($W[23] / 1000.0), $ph)
    }
    Write-Host ("Last cmd   : {0} -> {1}  ({2} commands so far)" -f $W[6], (Result-Text (Signed $W[5])), $W[4])
    if ($null -ne $prevHb -and $W[12] -eq $prevHb) {
        Write-Host "WARNING: heartbeat isn't changing, so the main loop isn't running."
    }
}

function Send([uint32]$cmd, [uint32]$arg) {
    # One session: read the mailbox, write arg, then cmd (the firmware acts on cmd != 0).
    Parse-Box (Swd @("-r32", (Hex $BoxAddr), "96", "-w32", (Hex ($BoxAddr + 12)), (Hex $arg), "-w32", (Hex ($BoxAddr + 8)), (Hex $cmd)))
    $count = $script:W[4]; $hb = $script:W[12]
    for ($i = 0; $i -lt 20; $i++) {
        Start-Sleep -Milliseconds 200
        Read-Box
        if ($script:W[2] -eq 0 -and $script:W[4] -ne $count) {
            Write-Host ("-> " + (Result-Text (Signed $script:W[5])))
            Print-Status $hb
            return
        }
    }
    Write-Error "Firmware didn't pick up the command (main loop not running?)"
    exit 1
}

function MHz-To-kHz([string]$s) { [uint32][math]::Round([double]$s * 1000) }
function Db-To-Qdb([string]$s) {
    $q = [int][math]::Floor([double]$s * 4 + 0.5)
    if ($q -lt 0 -or $q -gt 127) { Write-Error "attenuation must be 0 .. 31.75 dB"; exit 1 }
    [uint32]$q
}

switch ($Cmd) {
    "status"  { Read-Box; Print-Status $script:W[12] }
    "pll-on"  { Send 1 (MHz-To-kHz $(if ($Arg1) { $Arg1 } else { "915" })) }
    "freq"    { if (-not $Arg1) { Write-Error "usage: rftest.ps1 freq MHz"; exit 1 }; Send 6 (MHz-To-kHz $Arg1) }
    "tx-on"   { Send 3 (Db-To-Qdb $(if ($Arg1) { $Arg1 } else { "31.75" })) }
    "atten"   { if (-not $Arg1) { Write-Error "usage: rftest.ps1 atten dB"; exit 1 }; Send 5 (Db-To-Qdb $Arg1) }
    "tx-off"  { Send 4 0 }
    "pll-off" { Send 2 0 }
    "off"     { Send 99 0 }
    "iq" {
        $show = if ($Arg1) { [int]$Arg1 } else { 10 }
        Send 7 1
        if ($script:W[5] -ne 0) { exit 1 }
        $tmp = [IO.Path]::Combine([IO.Path]::GetTempPath(), "rftest_iq.bin")
        $null = Swd @("-u", (Hex $CapAddr), "20064", $tmp)      # header + one 5000-pair record
        $b = [IO.File]::ReadAllBytes($tmp)
        $rate = [BitConverter]::ToUInt32($b, 12)
        $rf = [BitConverter]::ToUInt32($b, 32 + 12)
        $n = [BitConverter]::ToUInt16($b, 32 + 16)
        $i = New-Object 'System.Int16[]' $n; $q = New-Object 'System.Int16[]' $n
        for ($k = 0; $k -lt $n; $k++) { $o = 60 + 4 * $k; $i[$k] = [BitConverter]::ToInt16($b, $o); $q[$k] = [BitConverter]::ToInt16($b, $o + 2) }
        Write-Host ""
        Write-Host ("Raw I/Q at {0:N3} MHz: {1} samples at {2} S/s (ADC codes, +-32768 = +-2.5 V)" -f ($rf / 1e6), $n, $rate)
        Write-Host "Each sample is one 32-clock SPI frame on SDOA: RX word 1 = ADC A (Q), RX word 2 = ADC B (I)."
        Write-Host "The firmware stores the words unchanged (16-bit two's complement), so the hex IS the raw RX data."
        Write-Host "     k   RX1 (A)  RX2 (B)  |       I       Q"
        for ($k = 0; $k -lt [math]::Min($show, $n); $k++) {
            Write-Host ("{0,6}   0x{1:X4}   0x{2:X4}   | {3,7} {4,7}" -f $k, ([uint16]($q[$k] -band 0xFFFF)), ([uint16]($i[$k] -band 0xFFFF)), $i[$k], $q[$k])
        }
        if (-not ([System.Management.Automation.PSTypeName]'IqStats').Type) { Add-Type -TypeDefinition $IqCode }
        $r = [IqStats]::Analyze($i, $q, $n, [double]$rate)
        Write-Host ""
        Write-Host ("            mean     noise(std)   tag tone at {0:N0} Hz" -f $r[0])
        Write-Host ("  I     {0,8:N1}     {1,8:N2}     {2,8:N2} counts" -f $r[5], $r[6], $r[1])
        Write-Host ("  Q     {0,8:N1}     {1,8:N2}     {2,8:N2} counts" -f $r[7], $r[8], $r[2])
        Write-Host ("  tone-bin noise level: {0:N2} counts (a channel 'sees' the tag if its tone is well above this)" -f $r[3])
        Write-Host ("  tag direction in the I/Q plane: {0:N0} deg (90 or -90 = only Q sees it)" -f $r[4])
    }
    "locate"  { Send 9 $(if ($Arg1) { MHz-To-kHz $Arg1 } else { 0 }) }
    "locate-dump" {
        Send 10 0
        $file = if ($Arg1) { $Arg1 } else { "locate.bin" }
        $path = [IO.Path]::GetFullPath((Join-Path (Get-Location) $file))
        $out = Swd @("-u", (Hex $CapAddr), "$CapSize", $path)
        if (-not (Test-Path $path)) { Write-Host $out; Write-Error "dump failed"; exit 1 }
        Write-Host ("Saved " + $path + ". Push it and I'll plot strength vs heading.")
    }
    { $_ -in "capture", "sweep" } {
        if ($Cmd -eq "capture") {
            $n = if ($Arg1) { [uint32]$Arg1 } else { 4 }
            $file = if ($Arg2) { $Arg2 } else { "capture.bin" }
            Send 7 $n
        } else {
            $file = if ($Arg1) { $Arg1 } else { "sweep.bin" }
            $hops = if ($Arg2) { [uint32]$Arg2 } else { 0 }
            Send 8 $hops
        }
        Read-Box
        if ($script:W[5] -eq 0) {
            $path = [IO.Path]::GetFullPath((Join-Path (Get-Location) $file))
            Write-Host ("Dumping capture buffer -> " + $path)
            $out = Swd @("-u", (Hex $CapAddr), "$CapSize", $path)
            if (-not (Test-Path $path)) { Write-Host $out; Write-Error "dump failed"; exit 1 }
            Write-Host ("Saved {0} ({1} bytes). Copy it to the Mac and run:" -f $path, (Get-Item $path).Length)
            Write-Host "  build/host-tests/ctrlf_replay $file   and   python3 tools/plot_capture.py $file"
        }
    }
    default { Get-Content $PSCommandPath | Select-Object -Skip 1 -First 16 | ForEach-Object { $_ -replace "^# ?", "" }; exit 1 }
}
