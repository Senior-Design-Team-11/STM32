"""Run the scanner-side AM sweep with both antennas connected and the probe on the scanner."""
import datetime
import json
import time

import bench


def main():
    uid = bench.identify("scanner")
    image = bench.here / "images/scanner-diag.bin"
    installed = json.loads((bench.here / "evidence/scanner-integrated-install.json").read_text())
    assert uid == installed["uid"] and bench.digest(image) == installed["image_sha256"]
    box = bench.symbol("scanner")
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    path = bench.here / "evidence" / ("scanner-am-depth-" + stamp + ".jsonl")

    def command(number):
        try:
            bench.swd("-w32", hex(box + 4), hex(number))
        except RuntimeError as error:
            # The CPU can acknowledge a request before the probe compares its write.
            # Callers verify the resulting state through the separate status fields.
            if "Failed to download data!" not in str(error):
                raise

    def observe(label):
        row = bench.snapshot("scanner")
        row.update(label=label, time=datetime.datetime.now().astimezone().isoformat(),
                   image_sha256=installed["image_sha256"])
        with path.open("a") as log:
            log.write(json.dumps(row) + "\n")
        print(label, {k: row[k] for k in ("mode", "rate_hz", "depth_qdb", "errors",
              "am_bursts", "fwd_high_raw", "fwd_low_raw", "fwd_pairs")}, flush=True)
        return row

    def test(rate, depth):
        before = observe("ready")
        assert before["in_menu"] and before["rate_hz"] == rate and before["depth_qdb"] == depth
        command(3)
        time.sleep(2.4)
        row = observe("AM")
        assert row["runs"] == before["runs"] + 1 and row["mode"] == 3 and row["lock"]
        assert row["errors"] == before["errors"] and row["am_bursts"] >= 2
        if rate <= 10000:
            assert row["fwd_pairs"] == 32
        command(6)
        time.sleep(.45)
        assert observe("stop")["mode"] == 0

    try:
        assert observe("start")["in_menu"] == 0
        command(10)
        time.sleep(1.6)
        for depth in (67, 0, 12, 24, 48):
            test(10000, depth)
            command(8)
            time.sleep(.75)
        for rate in (20000, 50000, 1000):
            command(7)
            time.sleep(.75)
            test(rate, 67)
        command(7)
        time.sleep(.75)
        command(3)
        time.sleep(.9)
        assert observe("before Home")["mode"] == 3
    finally:
        command(9)
        time.sleep(1.6)
        row = observe("home")
        mailbox = bench.words(bench.swd("-r32", "0x2002ab80", 96))
        assert row["in_menu"] == row["mode"] == row["lock"] == 0
        assert mailbox[0] == 0x52465453 and mailbox[7] == 0
        print(path, flush=True)


if __name__ == "__main__":
    main()
