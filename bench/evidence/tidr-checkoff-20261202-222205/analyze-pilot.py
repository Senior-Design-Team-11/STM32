from pathlib import Path
import binascii
import struct
import numpy as np
import csv
basis = {}

root = Path(__file__).resolve().parent
rows = []
freqs = np.arange(1800, 2602, 2)
for path in sorted(root.glob("*.bin")):
    data = path.read_bytes()
    if data[:8] != b"CTRLFCAP":
        continue
    magic, version, pos, rate, count, used, flags = struct.unpack_from("<8sHHIIII", data)
    assert version == 1 and flags & 1
    for idx in range(count):
        magic, seq, tick, rf, n, flags, atten, fwd, heading, crc = struct.unpack_from("<IIIIHHHHhH",data,pos)
        assert magic == 0x4B4C4243 and seq == idx
        payload = data[pos+28:pos+28+4*n]
        assert binascii.crc_hqx(data[pos:pos+26]+payload,65535) == crc
        x = np.frombuffer(payload,dtype="<i2").reshape(-1,2).astype(float)
        x -= x.mean(axis=0)
        z = (x*np.hanning(n)[:,None]).T * (4/n)
        if (n,rate) not in basis:
            basis[n,rate] = np.exp(-2j*np.pi*np.outer(np.arange(n)/rate,freqs))
        amplitudes = z @ basis[n,rate]
        powers = (abs(amplitudes)**2).sum(axis=0)
        peak = int(np.argmax(powers))
        f = freqs[peak]
        def power_at(fs):
            return (abs(z @ np.exp(-2j*np.pi*np.outer(np.arange(n)/rate,fs)))**2).sum(axis=0)
        noise = np.mean(power_at(f+np.array([-900,-700,-500,500,700,900])))
        rows.append([path.stem,idx,rf,atten/4,f,round(10*np.log10(powers[peak]/noise),2),
                     round(np.sqrt(power_at([2088])[0]),3),round(np.sqrt(noise),3),
                     round(x[:,0].std(),2),round(x[:,1].std(),2),fwd])
        pos += 28+4*n
    assert pos == used
with (root/"pilot-results.csv").open("w",newline="") as out:
    writer = csv.writer(out)
    writer.writerow(["condition","block","rf_Hz","atten_dB","peak_Hz","peak_SNR_dB","amplitude_at_2088Hz_counts","noise_amplitude_counts","I_RMS_counts","Q_RMS_counts","FWD_raw"])
    writer.writerows(rows)
for name in sorted({r[0] for r in rows}):
    v = np.array([r[4:] for r in rows if r[0]==name])
    print(name,"peak Hz",v[:,0],"SNR dB",v[:,1],"2088 Hz amplitude counts",v[:,2],"RMS I,Q",v[:,4:6].mean(axis=0))

