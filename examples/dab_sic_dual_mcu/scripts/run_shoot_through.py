import os
import subprocess
import time
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

NGSPICE = "/tmp/viomatrixc_install/bin/ngspice"
OUT_DIR = "/tmp/dab_challenge"
PLOT_PATH = os.path.join(OUT_DIR, "plots", "dab_shoot_through_check.png")
os.makedirs(os.path.dirname(PLOT_PATH), exist_ok=True)

MODELS = """
.model M_IPT015N10N5 vdmos(
+   Vto=3.0 Kp=180 Rd=0.8e-3 Rs=0.5e-3 Rg=0.5
+   Cgs=9.8e-9 Cgdmax=2.8e-9 Cgdmin=50e-12 A=0.5
+   Cjo=4.2e-9 M=0.5 VJ=0.8
+   Is=1e-10 N=1.05 Rb=1.5e-3 TT=65e-9 BV=100 IBV=1e-3
+   ksubthres=0.1)

.subckt IPT015N10N5 d g s
Rgate g gi 4.7
M1 d gi s M_IPT015N10N5
.ends

.model M_IPP60R040C7 vdmos(
+   Vto=3.5 Kp=32 Rd=28e-3 Rs=6e-3 Rg=1.5
+   Cgs=4.3e-9 Cgdmax=1.5e-9 Cgdmin=12e-12 A=0.8
+   Cjo=1.8e-9 M=0.5 VJ=0.8
+   Is=5e-11 N=1.1 Rb=15e-3 TT=120e-9 BV=650 IBV=1e-3
+   ksubthres=0.1)

.subckt IPP60R040C7 d g s
Rgate g gi 10.0
M1 d gi s M_IPP60R040C7
.ends
"""

def load_wrdata(path, expected_cols):
    data = np.loadtxt(path)
    # ngspice wrdata repeats time column before every vector
    t = data[:, 0]
    vals = [data[:, 2*i + 1] for i in range(expected_cols)]
    return t, vals

def run_ngspice(cir_path):
    t0 = time.time()
    res = subprocess.run([NGSPICE, "-b", cir_path], capture_output=True, text=True, timeout=180)
    dt = time.time() - t0
    if res.returncode != 0:
        print(f"ERROR running {cir_path} (rc={res.returncode}):")
        print(res.stderr[-2000:])
        print(res.stdout[-2000:])
        raise RuntimeError(f"ngspice failed on {cir_path}")
    return dt, res.stdout

# 1. DAB Shoot-Through Capture (2 ns max step over 2 switching cycles at 150-260 us)
dab_cir = os.path.join(OUT_DIR, "dab_shoot_p1.cir")
dab_dat = os.path.join(OUT_DIR, "dab_shoot_p1.dat")
dab_content = f"""* DAB Shoot-Through Fine-Step Check (Real VDMOS, 2 ns max step)
.options method=gear maxord=2 reltol=1e-3 abstol=1e-5 vntol=1e-3 gmin=1e-9 rshunt=1e8 cshunt=5e-12
{MODELS}

Vdc vin_src 0 DC 60
L2 vin_src vin_l 5e-6 ic=0
R2 vin_l vp 0.01
C2 vp 0 6000e-6 ic=60

Vg0 l0 0 PULSE(0 1 0.000000000000e+00 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg1 l1 0 PULSE(0 1 2.500000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg2 l2 0 PULSE(0 1 2.500000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg3 l3 0 PULSE(0 1 0.000000000000e+00 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)

Bg0 g0 va V = 12 * v(l0)
Bg1 g1 0  V = 12 * v(l1)
Bg2 g2 vb V = 12 * v(l2)
Bg3 g3 0  V = 12 * v(l3)

* Zero-volt drain current sense sources (positive = flowing into drain)
V_id0 vp d0 0
V_id1 va d1 0
V_id2 vp d2 0
V_id3 vb d3 0

X_fetd  d0 g0 va IPT015N10N5
X_fetd1 d1 g1 0  IPT015N10N5
X_fetd2 d2 g2 vb IPT015N10N5
X_fetd3 d3 g3 0  IPT015N10N5

L1 va n_l1 1.2e-6 ic=0
V_am2 n_l1 n_m2p 0
Lp n_m2p n_r3 250e-6 ic=0
R3 n_r3 vb 0.01

Ls n_c3s vd 11.1111e-3 ic=0
C3 vc n_c3r 2.2e-6 ic=0
R_c3 n_c3r n_c3s 1e-3
K_m2 Lp Ls 0.998760

Vg4 l4 0 PULSE(0 1 1.530000000000e-06 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg5 l5 0 PULSE(0 1 2.653000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg6 l6 0 PULSE(0 1 2.653000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg7 l7 0 PULSE(0 1 1.530000000000e-06 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)

Bg4 g4 vc   V = 15 * v(l4)
Bg5 g5 gnd2 V = 15 * v(l5)
Bg6 g6 vd   V = 15 * v(l6)
Bg7 g7 gnd2 V = 15 * v(l7)

V_id4 vout d4 0
V_id5 vc   d5 0
V_id6 vout d6 0
V_id7 vd   d7 0

X_fetd4 d4 g4 vc   IPP60R040C7
X_fetd5 d5 g5 gnd2 IPP60R040C7
X_fetd6 d6 g6 vd   IPP60R040C7
X_fetd7 d7 g7 gnd2 IPP60R040C7

Rgnd gnd2 0 1e6
C1 vout gnd2 4700e-6 ic=400
Rload vout gnd2 40

.control
tran 2n 260u 150u 2n uic
wrdata {dab_dat} i(V_id0) i(V_id1) i(V_id2) i(V_id3) i(V_id4) i(V_id5) i(V_id6) i(V_id7) v(X_fetd.gi,va) v(X_fetd1.gi) v(X_fetd2.gi,vb) v(X_fetd3.gi) v(X_fetd4.gi,vc) v(X_fetd5.gi,gnd2) v(X_fetd6.gi,vd) v(X_fetd7.gi,gnd2) v(vp) v(vout,gnd2) i(V_am2)
quit
.endc
.end
"""
with open(dab_cir, "w") as f:
    f.write(dab_content)

# 2. AC SPWM Inverter Shoot-Through Capture (2 ns max step right at AC sine peak t=25.0 ms)
# Initial conditions at AC peak (t = 25.0 ms): V_ac = 319 V, I_L3 = 319 / 13.2 = 24.17 A
inv_cir = os.path.join(OUT_DIR, "dab_shoot_inv.cir")
inv_dat = os.path.join(OUT_DIR, "dab_shoot_inv.dat")
inv_content = f"""* AC SPWM Inverter Shoot-Through Fine-Step Check (Real IPP60R040C7, 2 ns max step at 50 Hz peak)
.options method=gear maxord=2 reltol=1e-3 abstol=1e-5 vntol=1e-3 gmin=1e-9 rshunt=1e8 cshunt=5e-12
{MODELS}

Vdc_link vbus 0 DC 400
C1 vbus 0 4700e-6 ic=400

* 20 kHz symmetric triangle [-1, +1]; start phase at t0=25.0 ms (peak of 50 Hz sine)
Vtri tri 0 PULSE(-1 1 0 25u 25u 1n 50u)
B_ref  refp 0 V = 0.813 * sin(2 * 3.141592653589793 * 50 * (time + 0.025))
B_refn refn 0 V = -v(refp)

* Isolated 0/+15 V gate drivers with ~200 ns dead-time band (+-0.016 hysteresis on tri)
Bg8  g8  va V = (v(refp) > v(tri) + 0.016) ? 15 : 0
Bg9  g9  0  V = (v(refp) < v(tri) - 0.016) ? 15 : 0
Bg10 g10 vb V = (v(refn) > v(tri) + 0.016) ? 15 : 0
Bg11 g11 0  V = (v(refn) < v(tri) - 0.016) ? 15 : 0

V_id8  vbus d8  0
V_id9  va   d9  0
V_id10 vbus d10 0
V_id11 vb   d11 0

X_fetd8  d8  g8  va IPP60R040C7
X_fetd9  d9  g9  0  IPP60R040C7
X_fetd10 d10 g10 vb IPP60R040C7
X_fetd11 d11 g11 0  IPP60R040C7

* Start at worst-case AC peak current (V_ac = 319 V, I_L3 = 24.17 A)
L3 va v_ac 0.8e-3 ic=24.17
C4 v_ac vb 10e-6 ic=319
R4 v_ac vb 26.4
R7 v_ac vb 26.4

.control
tran 2n 150u 50u 2n uic
wrdata {inv_dat} i(V_id8) i(V_id9) i(V_id10) i(V_id11) v(X_fetd8.gi,va) v(X_fetd9.gi) v(X_fetd10.gi,vb) v(X_fetd11.gi) v(vbus) v(v_ac,vb)
quit
.endc
.end
"""
with open(inv_cir, "w") as f:
    f.write(inv_content)

print("Running DAB shoot-through capture (2 ns max step, 150-260 us)...")
dab_wall, _ = run_ngspice(dab_cir)
print(f"DAB done in {dab_wall:.2f} s")

print("Running Inverter shoot-through capture (2 ns max step, 25.05-25.15 ms)...")
inv_wall, _ = run_ngspice(inv_cir)
print(f"Inverter done in {inv_wall:.2f} s")

# Load data
t_dab, dvals = load_wrdata(dab_dat, 19)
(id0, id1, id2, id3, id4, id5, id6, id7,
 vg0, vg1, vg2, vg3, vg4, vg5, vg6, vg7,
 v_vp, v_vout, i_am2) = dvals

t_inv, ivals = load_wrdata(inv_dat, 10)
(id8, id9, id10, id11,
 vg8, vg9, vg10, vg11,
 v_vbus, v_vac) = ivals

print(f"Loaded DAB: {len(t_dab)} samples, t=[{t_dab[0]*1e6:.2f}, {t_dab[-1]*1e6:.2f}] us")
print(f"Loaded INV: {len(t_inv)} samples, t=[{t_inv[0]*1e6:.2f}, {t_inv[-1]*1e6:.2f}] us")

def analyze_leg(name, t, ih, il, vgh, vgl, vbus, vth, threshold_a=0.5):
    ishoot = np.minimum(np.maximum(0.0, ih), np.maximum(0.0, il))
    dt = np.diff(t, prepend=t[0])
    # Peak shoot-through
    idx_pk = int(np.argmax(ishoot))
    ishoot_pk = float(ishoot[idx_pk])
    t_pk = float(t[idx_pk])

    # True channel overlap: both internal Vgs > Vth
    chan_mask = (vgh > vth) & (vgl > vth)
    chan_ishoot_pk = float(np.max(ishoot[chan_mask])) if np.any(chan_mask) else 0.0
    chan_dur_ns = float(np.sum(dt[chan_mask]) * 1e9) if np.any(chan_mask) else 0.0

    # Contiguous events where ishoot > threshold_a
    above = ishoot > threshold_a
    events = []
    in_ev = False
    start = 0
    for i, flag in enumerate(above):
        if flag and not in_ev:
            in_ev = True
            start = i
        elif not flag and in_ev:
            in_ev = False
            events.append((start, i))
    if in_ev:
        events.append((start, len(above)))

    max_dur_ns = 0.0
    max_e_uj = 0.0
    n_events = len(events)
    worst_ev = None
    for s, e in events:
        dur_ns = (t[e-1] - t[s]) * 1e9 if e - s > 1 else dt[s] * 1e9
        if e - s > 1:
            e_j = float(np.trapz(vbus[s:e] * ishoot[s:e], t[s:e]))
        else:
            e_j = float(vbus[s] * ishoot[s] * dt[s])
        e_uj = e_j * 1e6
        if e_uj >= max_e_uj:
            max_e_uj = e_uj
            max_dur_ns = dur_ns
            worst_ev = (s, e)

    # Gate bounce on OFF switch when opposite switch is turning on (v_opp > vth)
    # High OFF while low ON (or turning on): vgl > vth and vgh_cmd == 0 (approx: vgh < vth or check near vgh < 0.8*12)
    off_h_mask = (vgl > vth) & (vgh < 0.6 * np.max(vgh))
    off_l_mask = (vgh > vth) & (vgl < 0.6 * np.max(vgl))
    bounce_h = float(np.max(vgh[off_h_mask])) if np.any(off_h_mask) else 0.0
    bounce_l = float(np.max(vgl[off_l_mask])) if np.any(off_l_mask) else 0.0
    vgs_off_pk = max(bounce_h, bounce_l)

    # Classification
    if chan_ishoot_pk > 1.0 or chan_dur_ns > 5.0:
        status = "FAIL"
    elif ishoot_pk > 5.0 or vgs_off_pk > vth:
        status = "WARN"
    else:
        status = "PASS"

    return {
        "name": name,
        "status": status,
        "ih_pk": float(np.max(ih)),
        "il_pk": float(np.max(il)),
        "ishoot_pk": ishoot_pk,
        "t_pk_us": t_pk * 1e6,
        "n_events": n_events,
        "max_dur_ns": max_dur_ns,
        "max_e_uj": max_e_uj,
        "vgs_off_pk": vgs_off_pk,
        "vth": vth,
        "chan_ishoot_pk": chan_ishoot_pk,
        "chan_dur_ns": chan_dur_ns,
        "bounce_h": bounce_h,
        "bounce_l": bounce_l,
        "ishoot": ishoot,
    }

legs = [
    analyze_leg("DAB Pri Leg A (FETD/D1)", t_dab, id0, id1, vg0, vg1, v_vp, 3.0),
    analyze_leg("DAB Pri Leg B (FETD2/D3)", t_dab, id2, id3, vg2, vg3, v_vp, 3.0),
    analyze_leg("DAB Sec Leg A (FETD4/D5)", t_dab, id4, id5, vg4, vg5, v_vout, 3.5),
    analyze_leg("DAB Sec Leg B (FETD6/D7)", t_dab, id6, id7, vg6, vg7, v_vout, 3.5),
    analyze_leg("INV Leg A (FETD8/D9)", t_inv, id8, id9, vg8, vg9, v_vbus, 3.5),
    analyze_leg("INV Leg B (FETD10/D11)", t_inv, id10, id11, vg10, vg11, v_vbus, 3.5),
]

ibus_pri = id0 + id2
ibus_sec = id4 + id6
ibus_inv = id8 + id10

print("\n=== SHOOT-THROUGH SUMMARY ===")
for r in legs:
    print(f"{r['name']:26s} | {r['status']:4s} | I_h_pk={r['ih_pk']:7.2f} A | I_l_pk={r['il_pk']:7.2f} A | "
          f"I_shoot_pk={r['ishoot_pk']:6.2f} A @ {r['t_pk_us']:.3f} us | dur={r['max_dur_ns']:6.1f} ns | "
          f"E_ev={r['max_e_uj']:7.2f} uJ | Vgs_off_pk={r['vgs_off_pk']:.2f} V (Vth={r['vth']:.1f} V) | "
          f"chan_pk={r['chan_ishoot_pk']:.2f} A ({r['chan_dur_ns']:.1f} ns) | events={r['n_events']}")

print(f"\nPeak DC Bus Currents:")
print(f"  DAB Primary  I_bus_peak = {np.max(np.abs(ibus_pri)):.2f} A (min={np.min(ibus_pri):.2f} A, max={np.max(ibus_pri):.2f} A)")
print(f"  DAB Secondary I_bus_peak = {np.max(np.abs(ibus_sec)):.2f} A (min={np.min(ibus_sec):.2f} A, max={np.max(ibus_sec):.2f} A)")
print(f"  SPWM Inverter I_bus_peak = {np.max(np.abs(ibus_inv)):.2f} A (min={np.min(ibus_inv):.2f} A, max={np.max(ibus_inv):.2f} A)")
print(f"Runtimes: DAB={dab_wall:.2f} s, INV={inv_wall:.2f} s")

# Plot 3 columns x 2 rows: Worst-case leg transition in DAB Pri, DAB Sec, AC SPWM Inv
# Top row: I_high, I_low, I_shoot; Bottom row: Vgs_high, Vgs_low, Vth dashed line
def pick_worst(group):
    return max(group, key=lambda r: (r["chan_ishoot_pk"], r["ishoot_pk"]))

w_pri = pick_worst(legs[0:2])
w_sec = pick_worst(legs[2:4])
w_inv = pick_worst(legs[4:6])

plot_specs = [
    (w_pri, t_dab, id0 if "FETD/" in w_pri["name"] else id2, id1 if "FETD/" in w_pri["name"] else id3,
     vg0 if "FETD/" in w_pri["name"] else vg2, vg1 if "FETD/" in w_pri["name"] else vg3, 0.45),
    (w_sec, t_dab, id4 if "FETD4/" in w_sec["name"] else id6, id5 if "FETD4/" in w_sec["name"] else id7,
     vg4 if "FETD4/" in w_sec["name"] else vg6, vg5 if "FETD4/" in w_sec["name"] else vg7, 0.45),
    (w_inv, t_inv, id8 if "FETD8/" in w_inv["name"] else id10, id9 if "FETD8/" in w_inv["name"] else id11,
     vg8 if "FETD8/" in w_inv["name"] else vg10, vg9 if "FETD8/" in w_inv["name"] else vg11, 0.45),
]

fig, axes = plt.subplots(2, 3, figsize=(16, 8.2), sharex="col")
fig.suptitle("Instantaneous Shoot-Through & Miller Gate-Bounce Check (VioMATRIXC, 2 ns Max Step)", fontsize=14, fontweight="bold", y=0.98)

for col, (r, t_arr, ih, il, vgh, vgl, half_win_us) in enumerate(plot_specs):
    t_center = r["t_pk_us"]
    # Ensure window stays inside data bounds
    t_lo = max(t_arr[0]*1e6, t_center - half_win_us)
    t_hi = min(t_arr[-1]*1e6, t_center + half_win_us)
    mask = (t_arr*1e6 >= t_lo) & (t_arr*1e6 <= t_hi)
    tu = t_arr[mask] * 1e6 - t_center  # ns/us relative to peak

    ax_i = axes[0, col]
    ax_v = axes[1, col]

    ax_i.plot(tu * 1e3, ih[mask], label="I_high (drain)", color="#1f77b4", lw=1.6)
    ax_i.plot(tu * 1e3, il[mask], label="I_low (drain)", color="#ff7f0e", lw=1.6)
    ax_i.fill_between(tu * 1e3, 0, r["ishoot"][mask], color="#d62728", alpha=0.35, label="I_shoot = min(I_h+, I_l+)")
    ax_i.plot(tu * 1e3, r["ishoot"][mask], color="#d62728", lw=1.2)
    ax_i.set_title(f"{r['name']} [{r['status']}]\nI_shoot_pk={r['ishoot_pk']:.2f} A, dur={r['max_dur_ns']:.0f} ns, E={r['max_e_uj']:.1f} µJ", fontsize=10.5, fontweight="bold")
    ax_i.set_ylabel("Current (A)" if col == 0 else "")
    ax_i.grid(True, alpha=0.3, linestyle="--")
    ax_i.legend(loc="upper right", fontsize=8)

    ax_v.plot(tu * 1e3, vgh[mask], label="Vgs_high (int. gate)", color="#1f77b4", lw=1.6)
    ax_v.plot(tu * 1e3, vgl[mask], label="Vgs_low (int. gate)", color="#ff7f0e", lw=1.6)
    ax_v.axhline(r["vth"], color="#d62728", linestyle="--", lw=1.2, label=f"Vth = {r['vth']:.1f} V")
    ax_v.set_xlabel(f"Time relative to peak (ns)  [t0 = {t_center:.3f} µs]")
    ax_v.set_ylabel("Internal Vgs (V)" if col == 0 else "")
    ax_v.grid(True, alpha=0.3, linestyle="--")
    ax_v.legend(loc="lower right", fontsize=8)

plt.tight_layout(rect=[0, 0, 1, 0.94])
plt.savefig(PLOT_PATH, dpi=180)
print(f"Saved plot: {PLOT_PATH}")
