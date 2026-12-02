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
#   TIDR demos (each prints a table and PASS/FAIL; optional dB = TX attenuation, default 20):
#   .\tools\rftest.ps1 tidr-2.1 [dB]       generate: lock + transmit at 902.75 / 915 / 927.25 MHz, refuse 935 MHz
#   .\tools\rftest.ps1 tidr-2.2 [dB]       receive: tag 20-30 cm away, tag tone received at all three frequencies
#   .\tools\rftest.ps1 tidr-2.3 [dB]       tag: tag present -> detected, tag removed -> gone, put back -> detected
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

    // Hann-windowed version for the TIDR demos: low sidelobes, so a strong tone doesn't
    // leak into the noise bins and cap the SNR. Amplitude in counts.
    static void ProjW(short[] x, int n, double rate, double f, out double re, out double im) {
        double m = 0; for (int k = 0; k < n; k++) m += x[k]; m /= n;
        re = 0; im = 0;
        for (int k = 0; k < n; k++) {
            double w = 0.5 - 0.5 * Math.Cos(2 * Math.PI * k / (n - 1));
            double a = -2 * Math.PI * f * k / rate, v = (x[k] - m) * w;
            re += v * Math.Cos(a); im += v * Math.Sin(a);
        }
        re *= 4.0 / n; im *= 4.0 / n;
    }
    // Returns { tone Hz, tone amplitude (I and Q combined), noise amplitude, SNR dB }
    public static double[] Snr(short[] i, short[] q, int n, double rate) {
        double bestF = 0, bestP = -1;
        for (double f = 1800; f <= 2600; f += 2) {
            double ar, ai, br, bi; ProjW(i, n, rate, f, out ar, out ai); ProjW(q, n, rate, f, out br, out bi);
            double p = ar*ar + ai*ai + br*br + bi*bi; if (p > bestP) { bestP = p; bestF = f; }
        }
        double ns = 0; int nn = 0;
        foreach (double df in new double[] { -900, -700, -500, 500, 700, 900 }) {
            double a, b, c, d; ProjW(i, n, rate, bestF + df, out a, out b); ProjW(q, n, rate, bestF + df, out c, out d);
            ns += a*a + b*b + c*c + d*d; nn++;
        }
        double tone = Math.Sqrt(bestP), noise = Math.Max(Math.Sqrt(ns / nn), 1e-9);
        return new double[] { bestF, tone, noise, 20 * Math.Log10(tone / noise) };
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
            if (-not $script:Quiet) {
                Write-Host ("-> " + (Result-Text (Signed $script:W[5])))
                Print-Status $hb
            }
            return
        }
    }
    Write-Error "Firmware didn't pick up the command (main loop not running?)"
    exit 1
}

# ---- TIDR demos ---------------------------------------------------------------------
$script:Quiet = $false
$DemoMHz  = @("902.75", "915", "927.25")   # bottom, middle and top of the 902-928 MHz band
$DetectDb = 15                              # tag tone counts as received above this SNR

# Send a command without printing; returns the firmware's result code.
function Send-Q([uint32]$cmd, [uint32]$arg) {
    $script:Quiet = $true
    try { Send $cmd $arg } finally { $script:Quiet = $false }
    return (Signed $script:W[5])
}

# Tune to MHz with the amplifier off (never retune while transmitting). Returns the result code.
function Tune([string]$mhz) {
    Read-Box
    if ($script:W[7] -band 1) { $null = Send-Q 4 0; return (Send-Q 6 (MHz-To-kHz $mhz)) }
    return (Send-Q 1 (MHz-To-kHz $mhz))
}

# One 10 ms capture at the current frequency -> tag tone frequency and SNR.
function Measure-Tone {
    $r = Send-Q 7 1
    if ($r -ne 0) { Write-Host ("  capture failed: " + (Result-Text $r)); return $null }
    $late = $script:W[15]
    $tmp = [IO.Path]::Combine([IO.Path]::GetTempPath(), "rftest_tidr.bin")
    $null = Swd @("-u", (Hex $CapAddr), "20064", $tmp)
    $b = [IO.File]::ReadAllBytes($tmp)
    $rate  = [BitConverter]::ToUInt32($b, 12)
    $rf    = [BitConverter]::ToUInt32($b, 32 + 12)
    $n     = [BitConverter]::ToUInt16($b, 32 + 16)
    $flags = [BitConverter]::ToUInt16($b, 32 + 18)
    $n = [math]::Min([int]$n, [int](($b.Length - 60) / 4))
    $i = New-Object 'System.Int16[]' $n; $q = New-Object 'System.Int16[]' $n
    for ($k = 0; $k -lt $n; $k++) { $o = 60 + 4 * $k; $i[$k] = [BitConverter]::ToInt16($b, $o); $q[$k] = [BitConverter]::ToInt16($b, $o + 2) }
    if (-not ([System.Management.Automation.PSTypeName]'IqStats').Type) { Add-Type -TypeDefinition $IqCode }
    $s = [IqStats]::Snr($i, $q, $n, [double]$rate)
    [pscustomobject]@{
        MHz = $rf / 1e6; Locked = -not ($flags -band 8); ToneHz = $s[0]
        Tone = $s[1]; Noise = $s[2]; SnrDb = $s[3]; Late = $late
        Seen = ($s[3] -ge $DetectDb)
    }
}

function Tone-Row([string]$label, $m) {
    if (-not $m) { Write-Host ("  {0,-22} capture failed" -f $label); return }
    $warn = if ($m.Late -gt 0) { "  (ADC timing not clean: $($m.Late) late samples)" } elseif (-not $m.Locked) { "  (PLL unlocked!)" } else { "" }
    Write-Host ("  {0,-22} {1,8:N2} MHz  tone {2,6:N0} Hz  SNR {3,5:N1} dB  -> {4}{5}" -f `
        $label, $m.MHz, $m.ToneHz, $m.SnrDb, $(if ($m.Seen) { "TAG RECEIVED" } else { "no tag signal" }), $warn)
}

function Verdict([bool]$ok, [string]$tidr) {
    Write-Host ""
    if ($ok) { Write-Host "  TIDR $tidr : PASS" -ForegroundColor Green }
    else     { Write-Host "  TIDR $tidr : FAIL" -ForegroundColor Red }
    Write-Host ""
}

function Demo-Header([string]$tidr, [string]$text, [uint32]$qdb) {
    Write-Host ""
    Write-Host "=== TIDR $tidr : $text ===" -ForegroundColor Cyan
    Write-Host ("    TX attenuation {0} (safety minimum {1})" -f (Qdb-Text $qdb), (Qdb-Text $script:W[13]))
    Write-Host ""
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
    "tidr-2.1" {
        # Generate: the synthesizer locks and the amplifier transmits at the bottom, middle and
        # top of the band, and an out-of-band request is refused. Holds each frequency a few
        # seconds so a spectrum analyzer can show it too.
        $qdb = Db-To-Qdb $(if ($Arg1) { $Arg1 } else { "20" })
        Read-Box; Demo-Header "2.1" "RF transceiver generates a 902-928 MHz signal" $qdb
        $ok = $true
        try {
            foreach ($f in $DemoMHz) {
                $r = Tune $f
                Read-Box
                $locked = ($r -eq 0) -and [bool]($script:W[7] -band 2)
                $khz = $script:W[8]; $fwdOff = $script:W[10]
                if ($locked) { $null = Send-Q 3 $qdb }
                Start-Sleep -Seconds 3
                Read-Box
                $txOn = [bool]($script:W[7] -band 4); $fwdOn = $script:W[10]
                $null = Send-Q 4 0
                $rowOk = $locked -and $txOn -and ([math]::Abs([int]$khz - [int](MHz-To-kHz $f)) -le 1)
                if (-not $rowOk) { $ok = $false }
                Write-Host ("  {0,7} MHz requested   PLL {1,-24} amplifier {2,-4}  FWD_DET {3,4} -> {4,4} raw   {5}" -f `
                    $f, $(if ($locked) { "locked at {0:N3} MHz" -f ($khz / 1000.0) } else { "NOT locked" }), `
                    $(if ($txOn) { "ON" } else { "off" }), $fwdOff, $fwdOn, $(if ($rowOk) { "OK" } else { "FAIL" }))
            }
            $r = Tune "935"
            Read-Box
            $refused = ($r -ne 0) -and ($script:W[8] -ne 935000)
            if (-not $refused) { $ok = $false }
            Write-Host ("      935 MHz requested   {0}" -f $(if ($refused) { "refused (outside 902-928 MHz)   OK" } else { "NOT refused   FAIL" }))
        } finally { $null = Send-Q 99 0 }
        Write-Host ""
        Write-Host "  FWD_DET rising when the amplifier turns on = power is going out at that frequency."
        Write-Host "  For the strongest proof, have a spectrum analyzer on the antenna port while this runs."
        Verdict $ok "2.1"
    }
    "tidr-2.2" {
        # Receive: with the tag 20-30 cm away, the tag's tone comes back through the receiver
        # at the bottom, middle and top of the band.
        $qdb = Db-To-Qdb $(if ($Arg1) { $Arg1 } else { "20" })
        Read-Box; Demo-Header "2.2" "RF transceiver receives a 902-928 MHz signal" $qdb
        Write-Host "  Place the tag 20-30 cm in front of the antenna."
        $null = Read-Host "  Press Enter to start"
        $ok = $true
        try {
            foreach ($f in $DemoMHz) {
                $r = Tune $f
                if ($r -ne 0) { Write-Host ("  {0} MHz: {1}" -f $f, (Result-Text $r)); $ok = $false; continue }
                $r = Send-Q 3 $qdb
                if ($r -ne 0) { Write-Host ("  {0} MHz: {1}" -f $f, (Result-Text $r)); $ok = $false; continue }
                Start-Sleep -Milliseconds 1000          # let the tag charge up
                $m = Measure-Tone
                $null = Send-Q 4 0
                Tone-Row "$f MHz" $m
                if (-not $m -or -not $m.Seen -or $m.Late -gt 0) { $ok = $false }
            }
        } finally { $null = Send-Q 99 0 }
        Write-Host ""
        Write-Host ("  The tag answers with a ~2.13 kHz tone; RECEIVED = more than {0} dB above the noise." -f $DetectDb)
        Verdict $ok "2.2"
    }
    "tidr-2.3" {
        # Tag: the scanner powers a compatible tag at 915 MHz and detects its response. The
        # response disappears when the tag is taken away and comes back when it returns, so
        # what's detected really is the tag (not interference or leakage).
        $qdb = Db-To-Qdb $(if ($Arg1) { $Arg1 } else { "20" })
        Read-Box; Demo-Header "2.3" "communicates with a compatible passive tag (915 MHz)" $qdb
        $steps = @(
            @{ Prompt = "Place the tag 20-30 cm in front of the antenna.";                 Label = "1. tag present";  Want = $true  },
            @{ Prompt = "Take the tag away (out of the room, or more than 3 m) or cover it in foil."; Label = "2. tag removed";  Want = $false },
            @{ Prompt = "Put the tag back 20-30 cm in front of the antenna.";              Label = "3. tag back";     Want = $true  }
        )
        $ok = $true
        try {
            $r = Tune "915"
            if ($r -ne 0) { Write-Host ("  " + (Result-Text $r)); $ok = $false }
            else {
                foreach ($s in $steps) {
                    Write-Host ("  " + $s.Prompt)
                    $null = Read-Host "  Press Enter when ready"
                    $r = Send-Q 3 $qdb
                    if ($r -ne 0) { Write-Host ("  " + (Result-Text $r)); $ok = $false; break }
                    Start-Sleep -Milliseconds 1000
                    $m = Measure-Tone
                    $null = Send-Q 4 0                   # amplifier off while you move the tag
                    Tone-Row $s.Label $m
                    if (-not $m -or $m.Seen -ne $s.Want) { $ok = $false }
                    Write-Host ""
                }
            }
        } finally { $null = Send-Q 99 0 }
        Write-Host "  PASS = the tag's tone is there with the tag, gone without it, and back when it returns."
        Write-Host "  (This is presence detection of the tag's backscatter; tag ID decoding isn't written yet.)"
        Verdict $ok "2.3"
    }
    default { Get-Content $PSCommandPath | Select-Object -Skip 1 -First 23 | ForEach-Object { $_ -replace "^# ?", "" }; exit 1 }
}
