import os
import subprocess
import time
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

NGSPICE = "/tmp/viomatrixc_install/bin/ngspice"
OUT_DIR = "/tmp/dab_challenge"
PLOT_SHOOT = os.path.join(OUT_DIR, "plots", "dab_shoot_through_fixed.png")
PLOT_AC = os.path.join(OUT_DIR, "plots", "dab_ac_sinewave_fixed.png")
PLECS_SCOPE10 = os.path.join(OUT_DIR, "dab_zip", "scope10.csv")
os.makedirs(os.path.dirname(PLOT_SHOOT), exist_ok=True)

MODELS_FIXED = """
.model D_gate_fast D(Is=1e-9 Rs=0.2 N=1.2 Cjo=10e-12 TT=1e-9)
.model SW_MC sw(Vt=1.0 Vh=0.5 Ron=0.4 Roff=1e6)

* Primary (60 V bus): Infineon IPT015N10N5 (100 V, 1.5 mOhm OptiMOS 5) - Datasheet-extracted VDMOS
.model M_IPT015N10N5 vdmos(
+   Vto=3.0 Kp=180 Rd=0.8e-3 Rs=0.5e-3 Rg=0.5
+   Cgs=9.8e-9 Cgdmax=2.8e-9 Cgdmin=50e-12 A=0.5
+   Cjo=4.2e-9 M=0.5 VJ=0.8
+   Is=1e-10 N=1.05 Rb=1.5e-3 TT=65e-9 BV=100 IBV=1e-3
+   ksubthres=0.1)

.subckt IPT015N10N5_ASYM d g s
Rg_on  g gi 4.7
Rg_off gi goff 1.5
D_off  goff g D_gate_fast
M1 d gi s M_IPT015N10N5
.ends

* Secondary & Inverter (400 V bus): Wolfspeed C3M0065090D (900 V, 65 mOhm SiC MOSFET) - Datasheet-extracted VDMOS
* Active Miller clamp (S_mc) shorts gi -> g (-4 V rail) whenever gate drive is OFF (V(s,g) > 1 V)
.model M_C3M0065090D vdmos(
+   Vto=2.8 Kp=14.5 Rd=45e-3 Rs=12e-3 Rg=2.5
+   Cgs=660e-12 Cgdmax=120e-12 Cgdmin=3.0e-12 A=0.5
+   Cjo=220e-12 M=0.5 VJ=1.2
+   Is=1e-12 N=1.9 Rb=35e-3 TT=15e-9 BV=900 IBV=1e-3
+   ksubthres=0.1)

.subckt C3M0065090D_ASYM d g s
Rg_on  g gi 10.0
Rg_off gi goff 2.2
D_off  goff g D_gate_fast
S_mc   gi g s g SW_MC
M1 d gi s M_C3M0065090D
.ends
"""

def load_wrdata(path, expected_cols):
    data = np.loadtxt(path)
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
    return dt

# --- Netlists ---
dab_shoot_cir = os.path.join(OUT_DIR, "dab_shoot_p1_fixed.cir")
dab_shoot_dat = os.path.join(OUT_DIR, "dab_shoot_p1_fixed.dat")
with open(dab_shoot_cir, "w") as f:
    f.write(f"""* DAB Shoot-Through Check FIXED (Pri: IPT015N10N5 -2/+12V, Sec: C3M0065090D SiC -4/+15V + Active Miller Clamp)
.options method=gear maxord=2 reltol=1e-3 abstol=1e-5 vntol=1e-3 gmin=1e-9 rshunt=1e8 cshunt=5e-12
{MODELS_FIXED}

Vdc vin_src 0 DC 60
L2 vin_src vin_l 5e-6 ic=0
R2 vin_l vp 0.01
C2 vp 0 6000e-6 ic=60

Vg0 l0 0 PULSE(0 1 0.000000000000e+00 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg1 l1 0 PULSE(0 1 2.500000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg2 l2 0 PULSE(0 1 2.500000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg3 l3 0 PULSE(0 1 0.000000000000e+00 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)

Bg0 g0 va V = -2 + 14 * v(l0)
Bg1 g1 0  V = -2 + 14 * v(l1)
Bg2 g2 vb V = -2 + 14 * v(l2)
Bg3 g3 0  V = -2 + 14 * v(l3)

V_id0 vp d0 0
V_id1 va d1 0
V_id2 vp d2 0
V_id3 vb d3 0

X_fetd  d0 g0 va IPT015N10N5_ASYM
X_fetd1 d1 g1 0  IPT015N10N5_ASYM
X_fetd2 d2 g2 vb IPT015N10N5_ASYM
X_fetd3 d3 g3 0  IPT015N10N5_ASYM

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

Bg4 g4 vc   V = -4 + 19 * v(l4)
Bg5 g5 gnd2 V = -4 + 19 * v(l5)
Bg6 g6 vd   V = -4 + 19 * v(l6)
Bg7 g7 gnd2 V = -4 + 19 * v(l7)

V_id4 vout d4 0
V_id5 vc   d5 0
V_id6 vout d6 0
V_id7 vd   d7 0

X_fetd4 d4 g4 vc   C3M0065090D_ASYM
X_fetd5 d5 g5 gnd2 C3M0065090D_ASYM
X_fetd6 d6 g6 vd   C3M0065090D_ASYM
X_fetd7 d7 g7 gnd2 C3M0065090D_ASYM

Rgnd gnd2 0 1e6
C1 vout gnd2 4700e-6 ic=400
Rload vout gnd2 40

.control
tran 2n 260u 150u 2n uic
wrdata {dab_shoot_dat} i(V_id0) i(V_id1) i(V_id2) i(V_id3) i(V_id4) i(V_id5) i(V_id6) i(V_id7) v(X_fetd.gi,va) v(X_fetd1.gi) v(X_fetd2.gi,vb) v(X_fetd3.gi) v(X_fetd4.gi,vc) v(X_fetd5.gi,gnd2) v(X_fetd6.gi,vd) v(X_fetd7.gi,gnd2) v(vp) v(vout,gnd2) i(V_am2)
quit
.endc
.end
""")

inv_shoot_cir = os.path.join(OUT_DIR, "dab_shoot_inv_fixed.cir")
inv_shoot_dat = os.path.join(OUT_DIR, "dab_shoot_inv_fixed.dat")
with open(inv_shoot_cir, "w") as f:
    f.write(f"""* AC SPWM Inverter Shoot-Through Check FIXED (C3M0065090D SiC -4/+15V + Active Miller Clamp)
.options method=gear maxord=2 reltol=1e-3 abstol=1e-5 vntol=1e-3 gmin=1e-9 rshunt=1e8 cshunt=5e-12
{MODELS_FIXED}

Vdc_link vbus 0 DC 400
C1 vbus 0 4700e-6 ic=400

Vtri tri 0 PULSE(-1 1 0 25u 25u 1n 50u)
B_ref  refp 0 V = 0.813 * sin(2 * 3.141592653589793 * 50 * (time + 0.025))
B_refn refn 0 V = -v(refp)

Bg8  g8  va V = (v(refp) > v(tri) + 0.016) ? 15 : -4
Bg9  g9  0  V = (v(refp) < v(tri) - 0.016) ? 15 : -4
Bg10 g10 vb V = (v(refn) > v(tri) + 0.016) ? 15 : -4
Bg11 g11 0  V = (v(refn) < v(tri) - 0.016) ? 15 : -4

V_id8  vbus d8  0
V_id9  va   d9  0
V_id10 vbus d10 0
V_id11 vb   d11 0

X_fetd8  d8  g8  va C3M0065090D_ASYM
X_fetd9  d9  g9  0  C3M0065090D_ASYM
X_fetd10 d10 g10 vb C3M0065090D_ASYM
X_fetd11 d11 g11 0  C3M0065090D_ASYM

L3 va v_ac 0.8e-3 ic=24.17
C4 v_ac vb 10e-6 ic=319
R4 v_ac vb 26.4
R7 v_ac vb 26.4

.control
tran 2n 150u 50u 2n uic
wrdata {inv_shoot_dat} i(V_id8) i(V_id9) i(V_id10) i(V_id11) v(X_fetd8.gi,va) v(X_fetd9.gi) v(X_fetd10.gi,vb) v(X_fetd11.gi) v(vbus) v(v_ac,vb)
quit
.endc
.end
""")

dab_p1_cir = os.path.join(OUT_DIR, "dab_fixed_p1.cir")
dab_p1_dat = os.path.join(OUT_DIR, "dab_fixed_p1.dat")
with open(dab_p1_cir, "w") as f:
    f.write(f"""* Phase 1 DAB (d=0.0306, Vc1=400V, 0-2ms) FIXED SiC + Active Miller Clamp
.options method=gear maxord=2 reltol=2e-3 abstol=1e-5 vntol=1e-3 gmin=1e-9 rshunt=1e8 cshunt=5e-12
{MODELS_FIXED}

Vdc vin_src 0 DC 60
L2 vin_src vin_l 5e-6 ic=0
R2 vin_l vp 0.01
C2 vp 0 6000e-6 ic=60

Vg0 l0 0 PULSE(0 1 0.000000000000e+00 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg1 l1 0 PULSE(0 1 2.500000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg2 l2 0 PULSE(0 1 2.500000000000e-05 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)
Vg3 l3 0 PULSE(0 1 0.000000000000e+00 1.5e-08 1.5e-08 2.448500000000e-05 5.000000000000e-05)

Bg0 g0 va V = -2 + 14 * v(l0)
Bg1 g1 0  V = -2 + 14 * v(l1)
Bg2 g2 vb V = -2 + 14 * v(l2)
Bg3 g3 0  V = -2 + 14 * v(l3)

X_fetd  vp g0 va IPT015N10N5_ASYM
X_fetd1 va g1 0  IPT015N10N5_ASYM
X_fetd2 vp g2 vb IPT015N10N5_ASYM
X_fetd3 vb g3 0  IPT015N10N5_ASYM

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

Bg4 g4 vc   V = -4 + 19 * v(l4)
Bg5 g5 gnd2 V = -4 + 19 * v(l5)
Bg6 g6 vd   V = -4 + 19 * v(l6)
Bg7 g7 gnd2 V = -4 + 19 * v(l7)

X_fetd4 vout g4 vc   C3M0065090D_ASYM
X_fetd5 vc   g5 gnd2 C3M0065090D_ASYM
X_fetd6 vout g6 vd   C3M0065090D_ASYM
X_fetd7 vd   g7 gnd2 C3M0065090D_ASYM

Rgnd gnd2 0 1e6
C1 vout gnd2 4700e-6 ic=400
Rload vout gnd2 40

.control
tran 50n 2m 0 50n uic
wrdata {dab_p1_dat} v(va,vb) v(vc,vd) i(V_am2) v(vout,gnd2) v(vp) i(Vdc)
quit
.endc
.end
""")

inv_full_cir = os.path.join(OUT_DIR, "dab_fixed_inv.cir")
inv_full_dat = os.path.join(OUT_DIR, "dab_fixed_inv.dat")
with open(inv_full_cir, "w") as f:
    f.write(f"""* Downstream SPWM Inverter (400V bus, 40ms) FIXED SiC + Active Miller Clamp
.options method=gear maxord=2 reltol=1e-3 abstol=1e-5 vntol=1e-3 gmin=1e-9 rshunt=1e8 cshunt=5e-12
{MODELS_FIXED}

Vdc_link vbus 0 DC 400
C1 vbus 0 4700e-6 ic=400
V_ibus_inv vbus vbus_br 0

Vtri tri 0 PULSE(-1 1 0 25u 25u 1n 50u)
B_ref  refp 0 V = 0.813 * sin(2 * 3.141592653589793 * 50 * time)
B_refn refn 0 V = -v(refp)

Bg8  g8  va V = (v(refp) > v(tri) + 0.016) ? 15 : -4
Bg9  g9  0  V = (v(refp) < v(tri) - 0.016) ? 15 : -4
Bg10 g10 vb V = (v(refn) > v(tri) + 0.016) ? 15 : -4
Bg11 g11 0  V = (v(refn) < v(tri) - 0.016) ? 15 : -4

X_fetd8  vbus_br g8  va C3M0065090D_ASYM
X_fetd9  va      g9  0  C3M0065090D_ASYM
X_fetd10 vbus_br g10 vb C3M0065090D_ASYM
X_fetd11 vb      g11 0  C3M0065090D_ASYM

L3 va v_ac 0.8e-3 ic=0
C4 v_ac vb 10e-6 ic=0
R4 v_ac vb 26.4
R7 v_ac vb 26.4

.control
tran 100n 40m 0 100n uic
wrdata {inv_full_dat} v(v_ac,vb) i(V_ibus_inv)
quit
.endc
.end
""")

print("Running 4 fixed SiC + Active Miller Clamp simulations on VioMATRIXC...")
w_s_dab = run_ngspice(dab_shoot_cir); print(f"  dab_shoot_p1_fixed:  {w_s_dab:.2f} s")
w_s_inv = run_ngspice(inv_shoot_cir); print(f"  dab_shoot_inv_fixed: {w_s_inv:.2f} s")
w_f_dab = run_ngspice(dab_p1_cir);    print(f"  dab_fixed_p1:        {w_f_dab:.2f} s")
w_f_inv = run_ngspice(inv_full_cir);  print(f"  dab_fixed_inv:       {w_f_inv:.2f} s")

t_dab, dvals = load_wrdata(dab_shoot_dat, 19)
(id0, id1, id2, id3, id4, id5, id6, id7,
 vg0, vg1, vg2, vg3, vg4, vg5, vg6, vg7,
 v_vp, v_vout, i_am2) = dvals

t_inv, ivals = load_wrdata(inv_shoot_dat, 10)
(id8, id9, id10, id11,
 vg8, vg9, vg10, vg11,
 v_vbus, v_vac) = ivals

def analyze_leg(name, t, ih, il, vgh, vgl, vbus, vth, threshold_a=1.0):
    ishoot = np.minimum(np.maximum(0.0, ih), np.maximum(0.0, il))
    dt = np.diff(t, prepend=t[0])
    idx_pk = int(np.argmax(ishoot))
    ishoot_pk = float(ishoot[idx_pk])
    t_pk = float(t[idx_pk])

    chan_mask = (vgh > vth) & (vgl > vth)
    chan_ishoot_pk = float(np.max(ishoot[chan_mask])) if np.any(chan_mask) else 0.0
    chan_dur_ns = float(np.sum(dt[chan_mask]) * 1e9) if np.any(chan_mask) else 0.0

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
    for s, e in events:
        dur_ns = (t[e-1] - t[s]) * 1e9 if e - s > 1 else dt[s] * 1e9
        if e - s > 1:
            e_j = float(np.trapezoid(vbus[s:e] * ishoot[s:e], t[s:e]))
        else:
            e_j = float(vbus[s] * ishoot[s] * dt[s])
        e_uj = e_j * 1e6
        if e_uj >= max_e_uj:
            max_e_uj = e_uj
            max_dur_ns = dur_ns

    off_h_mask = (vgl > vth) & (vgh < 0.4 * np.max(vgh))
    off_l_mask = (vgh > vth) & (vgl < 0.4 * np.max(vgl))
    bounce_h = float(np.max(vgh[off_h_mask])) if np.any(off_h_mask) else float(np.min(vgh))
    bounce_l = float(np.max(vgl[off_l_mask])) if np.any(off_l_mask) else float(np.min(vgl))
    vgs_off_pk = max(bounce_h, bounce_l)
    margin = vth - vgs_off_pk

    if chan_ishoot_pk > 0.5 or chan_dur_ns > 0.0:
        status = "FAIL"
    elif vgs_off_pk >= vth:
        status = "WARN"
    else:
        status = "PASS"

    return {
        "name": name, "status": status,
        "ishoot_pk": ishoot_pk, "t_pk_us": t_pk * 1e6,
        "n_events": len(events), "max_dur_ns": max_dur_ns, "max_e_uj": max_e_uj,
        "vgs_off_pk": vgs_off_pk, "vth": vth, "margin": margin,
        "chan_ishoot_pk": chan_ishoot_pk, "chan_dur_ns": chan_dur_ns,
        "ishoot": ishoot,
    }

legs_after = [
    analyze_leg("DAB Pri Leg A (FETD/D1)",  t_dab, id0, id1, vg0, vg1, v_vp,   3.0),
    analyze_leg("DAB Pri Leg B (FETD2/D3)", t_dab, id2, id3, vg2, vg3, v_vp,   3.0),
    analyze_leg("DAB Sec Leg A (FETD4/D5)", t_dab, id4, id5, vg4, vg5, v_vout, 2.8),
    analyze_leg("DAB Sec Leg B (FETD6/D7)", t_dab, id6, id7, vg6, vg7, v_vout, 2.8),
    analyze_leg("INV Leg A (FETD8/D9)",     t_inv, id8, id9, vg8, vg9, v_vbus, 2.8),
    analyze_leg("INV Leg B (FETD10/D11)",   t_inv, id10, id11, vg10, vg11, v_vbus, 2.8),
]

ibus_pri = id0 + id2
ibus_sec = id4 + id6
ibus_inv = id8 + id10

print("\n=== FIXED SHOOT-THROUGH SUMMARY (2 ns max step, thresh > 1.0 A) ===")
for r in legs_after:
    print(f"{r['name']:26s} | {r['status']:4s} | I_sh_pk={r['ishoot_pk']:6.2f} A | dur>1A={r['max_dur_ns']:5.1f} ns | "
          f"E_ev={r['max_e_uj']:6.2f} uJ | Vgs_off={r['vgs_off_pk']:5.2f} V (Vth={r['vth']:.1f}, mgn={r['margin']:+5.2f} V) | "
          f"chan={r['chan_ishoot_pk']:.2f} A ({r['chan_dur_ns']:.1f} ns)")
print(f"Peak DC Bus Currents (FIXED):")
print(f"  DAB Primary   I_bus_peak = {np.max(np.abs(ibus_pri)):.2f} A (min={np.min(ibus_pri):.2f} A, max={np.max(ibus_pri):.2f} A)")
print(f"  DAB Secondary I_bus_peak = {np.max(np.abs(ibus_sec)):.2f} A (min={np.min(ibus_sec):.2f} A, max={np.max(ibus_sec):.2f} A)")
print(f"  SPWM Inverter I_bus_peak = {np.max(np.abs(ibus_inv)):.2f} A (min={np.min(ibus_inv):.2f} A, max={np.max(ibus_inv):.2f} A)")

tp1, p1v = load_wrdata(dab_p1_dat, 6)
vp_diff, vs_diff, iam2_p1, vout_p1, vp_bus, idc_p1 = p1v
m_p1 = tp1 >= 1.0e-3
iam2_rms = float(np.sqrt(np.mean(iam2_p1[m_p1]**2)))
iam2_min, iam2_max = float(np.min(iam2_p1[m_p1])), float(np.max(iam2_p1[m_p1]))
vp_rms = float(np.sqrt(np.mean(vp_diff[m_p1]**2)))
vs_rms = float(np.sqrt(np.mean(vs_diff[m_p1]**2)))
vout_avg = float(np.mean(vout_p1[m_p1]))
pin_p1 = float(np.trapezoid(-60.0 * idc_p1[m_p1], tp1[m_p1]) / (tp1[m_p1][-1] - tp1[m_p1][0]))
pout_p1 = float(np.trapezoid(vout_p1[m_p1]**2 / 40.0, tp1[m_p1]) / (tp1[m_p1][-1] - tp1[m_p1][0]))
eff_p1 = 100.0 * pout_p1 / pin_p1 if pin_p1 > 0 else 0.0
print(f"\n=== FIXED DAB PHASE 1 (1.0-2.0 ms, d=0.0306, WALL={w_f_dab:.2f} s) ===")
print(f"  i_Am2 RMS = {iam2_rms:.2f} A, pk = [{iam2_min:.2f}, {iam2_max:.2f}] A")
print(f"  Vp_rms = {vp_rms:.2f} V, Vs_rms = {vs_rms:.2f} V, Vout_avg = {vout_avg:.2f} V")
print(f"  P_in = {pin_p1:.1f} W, P_out = {pout_p1:.1f} W, Loss = {pin_p1-pout_p1:.1f} W, Eff = {eff_p1:.2f}%")

tiv, ivv = load_wrdata(inv_full_dat, 2)
vm4, ibus_iv = ivv
m_iv = tiv >= 20.0e-3
t_c2 = tiv[m_iv]
v_c2 = vm4[m_iv]
ib_c2 = ibus_iv[m_iv]
vm4_rms = float(np.sqrt(np.trapezoid(v_c2**2, t_c2) / (t_c2[-1] - t_c2[0])))
vm4_min, vm4_max = float(np.min(v_c2)), float(np.max(v_c2))
pin_iv = float(np.trapezoid(400.0 * ib_c2, t_c2) / (t_c2[-1] - t_c2[0]))
pout_iv = float(np.trapezoid(v_c2**2 / 13.2, t_c2) / (t_c2[-1] - t_c2[0]))
eff_iv = 100.0 * pout_iv / pin_iv if pin_iv > 0 else 0.0

pl_data = np.loadtxt(PLECS_SCOPE10, delimiter=",", skiprows=1)
pl_t = pl_data[:, 0]
pl_v = pl_data[:, 1]
mp = (pl_t >= 0.38) & (pl_t <= 0.40)
pl_t2 = pl_t[mp] - 0.38
pl_v2 = pl_v[mp]

t_grid = np.linspace(0, 0.02, 4000)
v_sim_g = np.interp(t_grid, t_c2 - 0.02, v_c2)
v_pl_g = np.interp(t_grid, pl_t2, pl_v2)
rmse_vs_plecs = float(np.sqrt(np.mean((v_sim_g - v_pl_g)**2)))
max_err = float(np.max(np.abs(v_sim_g - v_pl_g)))
zc_all = np.where((vm4[:-1] <= 0) & (vm4[1:] > 0))[0]
f0 = 1.0 / (tiv[zc_all[-1]] - tiv[zc_all[-2]]) if len(zc_all) >= 2 else 50.0

print(f"\n=== FIXED SPWM INVERTER (20-40 ms, WALL={w_f_inv:.2f} s) ===")
print(f"  V_m4 Vpk = [{vm4_min:.2f}, {vm4_max:.2f}] V, Vrms = {vm4_rms:.2f} V, f0 = {f0:.2f} Hz")
print(f"  RMSE vs PLECS scope10.csv = {rmse_vs_plecs:.2f} V (max |err| = {max_err:.2f} V)")
print(f"  P_in = {pin_iv:.1f} W, P_out = {pout_iv:.1f} W, Loss = {pin_iv-pout_iv:.1f} W, Eff = {eff_iv:.2f}%")

# --- Plot 1: Before vs After Shoot-Through Check ---
tb_dab, bdvals = load_wrdata(os.path.join(OUT_DIR, "dab_shoot_p1.dat"), 19)
tb_inv, bivals = load_wrdata(os.path.join(OUT_DIR, "dab_shoot_inv.dat"), 10)

b_pri_ih, b_pri_il, b_pri_vgh, b_pri_vgl = bdvals[2], bdvals[3], bdvals[10], bdvals[11]
b_sec_ih, b_sec_il, b_sec_vgh, b_sec_vgl = bdvals[4], bdvals[5], bdvals[12], bdvals[13]
b_inv_ih, b_inv_il, b_inv_vgh, b_inv_vgl = bivals[2], bivals[3], bivals[6], bivals[7]

b_pri_sh = np.minimum(np.maximum(0.0, b_pri_ih), np.maximum(0.0, b_pri_il))
b_sec_sh = np.minimum(np.maximum(0.0, b_sec_ih), np.maximum(0.0, b_sec_il))
b_inv_sh = np.minimum(np.maximum(0.0, b_inv_ih), np.maximum(0.0, b_inv_il))

cols_data = [
    ("DAB Pri Leg B (IPT015N10N5)", 3.0, 175.029,
     tb_dab, b_pri_sh, b_pri_vgl,
     t_dab, legs_after[1]["ishoot"], vg3, legs_after[1]["status"]),
    ("DAB Sec Leg A (C3M0065090D)", 2.8, 151.030,
     tb_dab, b_sec_sh, b_sec_vgh,
     t_dab, legs_after[2]["ishoot"], vg4, legs_after[2]["status"]),
    ("INV Leg B (C3M0065090D)", 2.8, 102.580,
     tb_inv, b_inv_sh, b_inv_vgh,
     t_inv, legs_after[5]["ishoot"], vg10, legs_after[5]["status"]),
]

fig, axes = plt.subplots(2, 3, figsize=(16, 8.2), sharex="col")
fig.suptitle("Shoot-Through & Miller Bounce: Before (CoolMOS 0/+15V) vs After (SiC -4/+15V + Active Miller Clamp)", fontsize=13.2, fontweight="bold", y=0.98)

for col, (title, vth_new, t0_us, tb, bsh, bvoff, ta, ash, avoff, status) in enumerate(cols_data):
    mb = (tb*1e6 >= t0_us - 0.35) & (tb*1e6 <= t0_us + 0.35)
    ma = (ta*1e6 >= t0_us - 0.35) & (ta*1e6 <= t0_us + 0.35)
    tub = (tb[mb]*1e6 - t0_us) * 1e3
    tua = (ta[ma]*1e6 - t0_us) * 1e3

    ax_i, ax_v = axes[0, col], axes[1, col]
    ax_i.plot(tub, bsh[mb], color="#d62728", lw=1.6, alpha=0.85, label="Before I_shoot")
    ax_i.fill_between(tub, 0, bsh[mb], color="#d62728", alpha=0.18)
    ax_i.plot(tua, ash[ma], color="#2ca02c", lw=1.8, label="After I_shoot (Fixed)")
    ax_i.set_title(f"{title} [{status}]\nAfter: pk={np.max(ash[ma]):.1f} A", fontsize=10.2, fontweight="bold")
    ax_i.set_ylabel("I_shoot (A)" if col == 0 else "")
    ax_i.grid(True, alpha=0.3, linestyle="--")
    ax_i.legend(loc="upper right", fontsize=8)

    vth_old = 3.0 if col == 0 else 3.5
    ax_v.plot(tub, bvoff[mb], color="#d62728", lw=1.6, alpha=0.85, label="Before Vgs_off")
    ax_v.plot(tua, avoff[ma], color="#2ca02c", lw=1.8, label="After Vgs_off (Fixed)")
    ax_v.axhline(vth_old, color="#d62728", linestyle=":", lw=1.0, label=f"Old Vth={vth_old:.1f} V")
    ax_v.axhline(vth_new, color="#1f77b4", linestyle="--", lw=1.2, label=f"New Vth={vth_new:.1f} V")
    ax_v.set_xlabel(f"Time relative to edge (ns)  [t0 = {t0_us:.3f} µs]")
    ax_v.set_ylabel("OFF-Switch Internal Vgs (V)" if col == 0 else "")
    ax_v.grid(True, alpha=0.3, linestyle="--")
    ax_v.legend(loc="upper right", fontsize=7.5)

plt.tight_layout(rect=[0, 0, 1, 0.94])
plt.savefig(PLOT_SHOOT, dpi=180)
plt.close()
print(f"Saved {PLOT_SHOOT}")

# --- Plot 2: Fixed AC Sine Wave vs PLECS scope10.csv ---
fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(12.5, 7.2), gridspec_kw={"height_ratios": [3, 1]}, sharex=True)
fig.suptitle("AC Output Voltage V_m4(t): Fixed SiC (C3M0065090D, -4/+15V + Active Miller Clamp) vs PLECS scope10.csv", fontsize=13.0, fontweight="bold", y=0.97)

ax1.plot(t_grid * 1e3, v_pl_g, color="#1f77b4", lw=2.0, label=f"PLECS scope10.csv (Vrms={np.sqrt(np.mean(v_pl_g**2)):.2f} V)")
ax1.plot(t_grid * 1e3, v_sim_g, color="#d62728", lw=1.6, linestyle="--", label=f"VioMATRIXC Fixed SiC (Vrms={vm4_rms:.2f} V, Eff={eff_iv:.2f}%)")
ax1.set_ylabel("AC Output Voltage V_m4 (V)")
ax1.grid(True, alpha=0.3, linestyle="--")
ax1.legend(loc="upper right", fontsize=9.5)
ax1.set_title(f"Cycle 2 Steady-State Overlay | RMSE = {rmse_vs_plecs:.2f} V | f0 = {f0:.2f} Hz | Vpk = [{vm4_min:.1f}, {vm4_max:.1f}] V", fontsize=10.5)

err = v_sim_g - v_pl_g
ax2.plot(t_grid * 1e3, err, color="#2ca02c", lw=1.2, label="Residual (VioMATRIXC − PLECS)")
ax2.axhline(0, color="black", lw=0.8)
ax2.set_xlabel("Time within 50 Hz Cycle (ms)")
ax2.set_ylabel("Error (V)")
ax2.grid(True, alpha=0.3, linestyle="--")
ax2.legend(loc="upper right", fontsize=8.5)

plt.tight_layout(rect=[0, 0, 1, 0.94])
plt.savefig(PLOT_AC, dpi=180)
plt.close()
print(f"Saved {PLOT_AC}")
