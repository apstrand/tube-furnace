#!/usr/bin/env python3
"""PID tuning helpers for the tube furnace, over its REST API.

  relay  Relay (Astrom-Hagglund) test: switches the heater between POWER and
         off around TARGET in Manual mode, logs the oscillation and computes
         PI/PID gains from its amplitude and period.
  step   Closed-loop check: runs Auto to TARGET with the current gains and
         reports overshoot and settling.

Every sample is logged to a CSV. The heater is switched off on exit, on any
error, and if TC1 passes --abort-c. The firmware's own trip (max_c, set here
too) still applies if this script dies.

Usage: tune.py [--host H] [--user U] [--password P] relay|step [options]
"""
import argparse, base64, csv, json, math, sys, time, urllib.parse, urllib.request


class Furnace:
    def __init__(self, host, user, password):
        self.base = f"http://{host}"
        self.auth = "Basic " + base64.b64encode(f"{user}:{password}".encode()).decode()

    def _req(self, path, data=None):
        body = urllib.parse.urlencode(data).encode() if data is not None else None
        req = urllib.request.Request(self.base + path, data=body, headers={"Authorization": self.auth})
        try:
            with urllib.request.urlopen(req, timeout=5) as r:
                return json.load(r)
        except urllib.error.HTTPError as e:
            return json.load(e)

    def status(self):
        # A missed reply or two is normal on WiFi; give up after ~15 s.
        for attempt in range(5):
            try:
                return self._req("/api/status")
            except Exception as e:
                if attempt == 4:
                    raise
                print(f"\nstatus failed ({e}), retrying", file=sys.stderr)
                time.sleep(2)

    def control(self, **kw):
        r = self._req("/api/control", kw)
        if not r.get("ok"):
            raise RuntimeError(f"control {kw}: {r.get('error')}")
        return r

    def mode(self, mode, power=None):
        d = {"mode": mode}
        if power is not None:
            d["power"] = power
        r = self._req("/api/mode", d)
        if not r.get("ok"):
            raise RuntimeError(f"mode {mode}: {r.get('error')}")


def safe_off(f):
    for _ in range(5):
        try:
            f.mode("off")
            return
        except Exception as e:
            print("off failed, retrying:", e, file=sys.stderr)
            time.sleep(1)


def relay(f, a, log):
    """Relay with hysteresis; returns list of (t, temp) samples."""
    f.control(max_c=a.max_c, max_power=a.max_power)
    f.control(manual_power=0)
    f.mode("manual", power=0)
    on, t0, crossings, samples = False, time.time(), [], []
    while True:
        s = f.status()
        t, temp = time.time() - t0, s["tc1"]
        if temp is None:
            raise RuntimeError("TC1 open")
        if temp > a.abort_c:
            raise RuntimeError(f"TC1 {temp} above abort limit {a.abort_c}")
        if s["mode"] != "manual":
            raise RuntimeError(f"furnace left manual mode (trip: {s['trip']})")
        if not on and temp < a.target - a.hyst:
            on = True
            f.control(manual_power=a.power)
            crossings.append(t)
        elif on and temp > a.target + a.hyst:
            on = False
            f.control(manual_power=0)
        samples.append((t, temp))
        log.writerow([f"{t:.1f}", temp, s["tc1_raw"], s["power"], int(on), s["mode"]])
        fh_flush()
        cycles = len(crossings) - 1
        print(f"\r{t:7.0f}s  TC1 {temp:6.2f}  heater {'ON ' if on else 'off'}  cycles {max(cycles, 0)}", end="", flush=True)
        if cycles >= a.cycles or t > a.max_minutes * 60:
            print()
            return samples, crossings
        time.sleep(1)


def analyse_relay(samples, crossings, a):
    # Use the cycles after the first (the first starts from wherever we were).
    if len(crossings) < 3:
        print("not enough cycles to analyse")
        return
    periods = [b - x for x, b in zip(crossings[1:], crossings[2:])]
    pu = sum(periods) / len(periods)
    seg = [v for t, v in samples if t >= crossings[1]]
    amp = (max(seg) - min(seg)) / 2
    d = a.power / 100 / 2              # relay amplitude in output units (0..1), symmetric part
    ku = 4 * d / (math.pi * amp)
    print(f"periods {['%.0f' % p for p in periods]} s -> Pu {pu:.0f} s; swing {min(seg):.2f}..{max(seg):.2f} -> a {amp:.2f} C")
    print(f"ultimate gain Ku {ku:.4f} /C")
    rules = {
        "Ziegler-Nichols PI": (ku / 2.2, pu / 1.2, 0),
        "Tyreus-Luyben PI (less overshoot)": (ku / 3.2, 2.2 * pu, 0),
        "Tyreus-Luyben PID": (ku / 2.2, 2.2 * pu, pu / 6.3),
    }
    for name, (kc, ti, td) in rules.items():
        print(f"{name:36s} kp={kc:.5f} ki={kc / ti:.7f} kd={kc * td:.4f}")


def step(f, a, log):
    f.control(max_c=a.max_c, max_power=a.max_power)
    f.control(target=a.target, rate=a.rate)
    f.mode("auto")
    t0, peak, samples = time.time(), -1e9, []
    while True:
        s = f.status()
        t, temp = time.time() - t0, s["tc1"]
        if temp is None:
            raise RuntimeError("TC1 open")
        if temp > a.abort_c:
            raise RuntimeError(f"TC1 {temp} above abort limit {a.abort_c}")
        if s["mode"] != "auto":
            raise RuntimeError(f"furnace left auto mode (trip: {s['trip']})")
        peak = max(peak, temp)
        samples.append((t, temp, s["sp"], s["power"]))
        log.writerow([f"{t:.1f}", temp, s["tc1_raw"], s["power"], s["sp"], s["p"], s["i"], s["d"], s.get("ff")])
        fh_flush()
        print(f"{t:7.0f}s  TC1 {temp:6.2f}  sp {s['sp']:6.2f}  power {s['power']:6.3f}%  peak {peak:6.2f}", flush=True)
        if t > a.minutes * 60:
            print()
            break
        time.sleep(1)
    reached = [t for t, v, sp, p in samples if v >= a.target - 0.5]
    tail = [v for t, v, sp, p in samples if t > samples[-1][0] - 300]
    print(f"overshoot {peak - a.target:+.2f} C; first within 0.5 C at "
          f"{reached[0]:.0f} s" if reached else "never reached target")
    print(f"last 5 min: {min(tail):.2f}..{max(tail):.2f} C (mean {sum(tail) / len(tail):.2f})")


def open_loop(f, a, log):
    """Constant manual power for --minutes (or until --stop-c), then off for --after minutes."""
    f.control(max_c=a.max_c, max_power=a.max_power)
    f.control(manual_power=a.power)
    f.mode("manual", power=a.power)
    t0, heating, t_off = time.time(), True, None
    while True:
        s = f.status()
        t, temp = time.time() - t0, s["tc1"]
        if temp is None:
            raise RuntimeError("TC1 open")
        if temp > a.abort_c:
            raise RuntimeError(f"TC1 {temp} above abort limit {a.abort_c}")
        if heating and s["mode"] != "manual":
            raise RuntimeError(f"furnace left manual mode (trip: {s['trip']})")
        if heating and (t > a.minutes * 60 or temp >= a.stop_c):
            safe_off(f)
            heating, t_off = False, t
        log.writerow([f"{t:.1f}", temp, s["tc1_raw"], s["power"] if heating else 0, int(heating)])
        fh_flush()
        print(f"{t:7.0f}s  TC1 {temp:6.2f}  heater {'on ' if heating else 'off'}", flush=True)
        if not heating and t - t_off > a.after * 60:
            return
        time.sleep(1)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host", default="tube-furnace.local")
    p.add_argument("--user", default="admin")
    p.add_argument("--password", default="furnace")
    p.add_argument("--target", type=float, default=70)
    p.add_argument("--max-c", type=float, default=100, help="firmware trip temperature to set")
    p.add_argument("--abort-c", type=float, default=90, help="this script switches off above this")
    p.add_argument("--max-power", type=float, default=5, help="heater power cap to set, percent")
    p.add_argument("--log", default="tune.csv")
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("relay")
    r.add_argument("--power", type=float, default=1, help="heater power when on, percent")
    r.add_argument("--hyst", type=float, default=0.5, help="hysteresis, C")
    r.add_argument("--cycles", type=int, default=4)
    r.add_argument("--max-minutes", type=float, default=120)
    s = sub.add_parser("step")
    s.add_argument("--rate", type=float, default=5, help="C/min")
    s.add_argument("--minutes", type=float, default=40)
    o = sub.add_parser("open", help="open-loop: constant power, then off, logging the response")
    o.add_argument("--power", type=float, default=0.2, help="heater power, percent")
    o.add_argument("--minutes", type=float, default=10, help="heating time")
    o.add_argument("--stop-c", type=float, default=60, help="switch off early at this TC1")
    o.add_argument("--after", type=float, default=15, help="minutes to log after switching off")
    a = p.parse_args()

    f = Furnace(a.host, a.user, a.password)
    with open(a.log, "w", newline="") as fh:
        global fh_flush
        fh_flush = fh.flush
        log = csv.writer(fh)
        try:
            if a.cmd == "relay":
                log.writerow(["t_s", "tc1", "tc1_raw", "power", "relay_on", "mode"])
                samples, crossings = relay(f, a, log)
                safe_off(f)
                analyse_relay(samples, crossings, a)
            elif a.cmd == "open":
                log.writerow(["t_s", "tc1", "tc1_raw", "power", "heating"])
                open_loop(f, a, log)
            else:
                log.writerow(["t_s", "tc1", "tc1_raw", "power", "sp", "p", "i", "d", "ff"])
                step(f, a, log)
        except KeyboardInterrupt:
            print("\ninterrupted")
        except Exception as e:
            print("\nstopping:", e)
        finally:
            safe_off(f)
            print("heater off")


if __name__ == "__main__":
    main()
