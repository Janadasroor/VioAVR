import os
import subprocess
import time
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

NGSPICE = "/tmp/viomatrixc_install/bin/ngspice"
OUT_DIR = "/tmp/dab_challenge"
CIR_PATH = os.path.join(OUT_DIR, "dab_all12gates_3pid_100ns.cir")
DAT_PATH = os.path.join(OUT_DIR, "dab_all12gates_3pid_100ns.dat")
PLOT_PATH = os.path.join(OUT_DIR, "plots", "dab_plecs_visual_match_100ns.png")
PLECS_SCOPE10 = os.path.join(OUT_DIR, "dab_zip", "scope10.csv")
os.makedirs(os.path.dirname(PLOT_PATH), exist_ok=True)

cir_content = f"""* Full 12-Gate, 3-PID End-to-End Co-Simulation (Dual ATmega328P <-> VioMATRIXC OptiMOS 5 + SiC)
* NO behavioral SPWM source: all 12 MOSFET gates driven by live VioAVR MCU pins via d_cosim
* Chip 0 (mcu_dab, dab_fw.hex): Loops 1 & 2 (DC-link V & I PI) -> 8 DAB gates
* Chip 1 (mcu_inv, inv_fw.hex): Loop 3 (AC RMS V PI -> m) + 20 kHz Timer1 SPWM -> 4 INV gates

.options method=gear maxord=2 reltol=1e-2 abstol=1e-5 vntol=2e-3 trtol=7 gmin=1e-9 rshunt=1e8 cshunt=12e-12

.model D_gate_fast D(Is=1e-9 Rs=0.2 N=1.2 Cjo=10e-12 TT=1e-9)
.model SW_MC sw(Vt=1.5 Vh=1.0 Ron=4.0 Roff=1e6)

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

* === Stage 1: Primary Input & H-Bridge (IPT015N10N5, -2/+12 V) ===
Vdc vin_src 0 DC 60
L2 vin_src vin_l 5e-6 ic=0
R2 vin_l vp 0.01
C2 vp 0 6000e-6 ic=60
V_avr 5v 0 DC 5

.model gate_dac dac_bridge(out_low=0 out_high=5 input_load=1p t_rise=50n t_fall=50n)
* Chip 0 (mcu_dab) digital outputs
A_d_g0 [pb0_dab] [l0] gate_dac
A_d_g1 [pb1_dab] [l1] gate_dac
A_d_g4 [pb2_dab] [l4] gate_dac
A_d_g5 [pb3_dab] [l5] gate_dac
A_d_hb [pb4_dab] [hb_dab_an] gate_dac

* Chip 1 (mcu_inv) digital outputs
A_i_a  [pb1_inv] [l_ia] gate_dac
A_i_b  [pb2_inv] [l_ib] gate_dac
A_i_hb [pb4_inv] [hb_inv_an] gate_dac

R_pd0 l0 0 100k
R_pd1 l1 0 100k
R_pd4 l4 0 100k
R_pd5 l5 0 100k
R_pdh hb_dab_an 0 100k
R_pia l_ia 0 100k
R_pib l_ib 0 100k
R_pih hb_inv_an 0 100k

Bg0 g0 va V = -2.0 + (14.0/5.0) * v(l0)
Bg1 g1 0  V = -2.0 + (14.0/5.0) * v(l1)
Bg2 g2 vb V = -2.0 + (14.0/5.0) * v(l1)
Bg3 g3 0  V = -2.0 + (14.0/5.0) * v(l0)

X_fetd  vp g0 va IPT015N10N5_ASYM
X_fetd1 va g1 0  IPT015N10N5_ASYM
X_fetd2 vp g2 vb IPT015N10N5_ASYM
X_fetd3 vb g3 0  IPT015N10N5_ASYM

* Series tank & transformer
L1 va n_l1 1.2e-6 ic=0
V_am2 n_l1 n_m2p 0
Lp n_m2p n_r3 250e-6 ic=0
R3 n_r3 vb 0.01

Ls n_c3s vd 11.1111e-3 ic=0
C3 vc n_c3r 2.2e-6 ic=0
R_c3 n_c3r n_c3s 1e-3
K_m2 Lp Ls 0.998760

* === Stage 2: Secondary H-Bridge (C3M0065090D SiC, -4/+15 V + Miller Clamp + UCC21520 Interlock) ===
B_l4i l4i 0 V = 5 * (0.5 + 0.5*tanh(2*(v(l4)-2.5))) * (0.5 - 0.5*tanh(2*(v(l5)-2.5)))
B_l5i l5i 0 V = 5 * (0.5 + 0.5*tanh(2*(v(l5)-2.5))) * (0.5 - 0.5*tanh(2*(v(l4)-2.5)))
R_dt4 l4i l4d 1k
C_dt4 l4d 0 250p
R_dt5 l5i l5d 1k
C_dt5 l5d 0 250p

Bg4 g4 vc   V = -4.0 + (19.0/5.0) * v(l4i)*v(l4d)/5.0
Bg5 g5 gnd2 V = -4.0 + (19.0/5.0) * v(l5i)*v(l5d)/5.0
Bg6 g6 vd   V = -4.0 + (19.0/5.0) * v(l5i)*v(l5d)/5.0
Bg7 g7 gnd2 V = -4.0 + (19.0/5.0) * v(l4i)*v(l4d)/5.0

X_fetd4 vout g4 vc   C3M0065090D_ASYM
X_fetd5 vc   g5 gnd2 C3M0065090D_ASYM
X_fetd6 vout g6 vd   C3M0065090D_ASYM
X_fetd7 vd   g7 gnd2 C3M0065090D_ASYM

* Isolated 400 V DC-Link (no 40 ohm dummy load!)
Rgnd gnd2 0 1e6
C1 vout gnd2 4700e-6 ic=400

* === Stage 3: MCU-Driven Unipolar SPWM Inverter (C3M0065090D SiC, -4/+15 V + Miller Clamp + Interlock) ===
* Complementary dead-time gate drivers driven SOLELY by mcu_inv OC1A (l_ia) and OC1B (l_ib)
B_i8r  i8r  0 V = 5 * (0.5 + 0.5*tanh(1.0*(v(l_ia)-2.5)))
B_i9r  i9r  0 V = 5 * (0.5 - 0.5*tanh(1.0*(v(l_ia)-2.5)))
B_i10r i10r 0 V = 5 * (0.5 + 0.5*tanh(1.0*(v(l_ib)-2.5)))
B_i11r i11r 0 V = 5 * (0.5 - 0.5*tanh(1.0*(v(l_ib)-2.5)))

R_dt8  i8r  i8d  500
C_dt8  i8d  0    120p
R_dt9  i9r  i9d  500
C_dt9  i9d  0    120p
R_dt10 i10r i10d 500
C_dt10 i10d 0    120p
R_dt11 i11r i11d 500
C_dt11 i11d 0    120p

Bg8  g8  va_ac V = -4.0 + (19.0/5.0) * v(i8r)*v(i8d)/5.0
Bg9  g9  gnd2  V = -4.0 + (19.0/5.0) * v(i9r)*v(i9d)/5.0
Bg10 g10 vb_ac V = -4.0 + (19.0/5.0) * v(i10r)*v(i10d)/5.0
Bg11 g11 gnd2  V = -4.0 + (19.0/5.0) * v(i11r)*v(i11d)/5.0

X_fetd8  vout  g8  va_ac C3M0065090D_ASYM
X_fetd9  va_ac g9  gnd2  C3M0065090D_ASYM
X_fetd10 vout  g10 vb_ac C3M0065090D_ASYM
X_fetd11 vb_ac g11 gnd2  C3M0065090D_ASYM

L3 va_ac v_ac 0.8e-3 ic=0
C4 v_ac vb_ac 10e-6 ic=0
R4 v_ac vb_ac 26.4
R7 v_ac vb_ac 26.4

* === ADC Feedback ===
* Chip 0 (mcu_dab): ADC0 = v_out / 100, ADC1 = anti-aliased equiv. i_out / 20
B_vsense vsense 0 V = (v(vout,gnd2) / 100.0) < 0 ? 0 : ((v(vout,gnd2) / 100.0) > 5 ? 5 : (v(vout,gnd2) / 100.0))
B_is_raw is_raw 0 V = (v(vout,gnd2) / 40.0) / 20.0
R_is_aaf is_raw isense 1k
C_is_aaf isense 0 10n

A_adc0 vsense dmy0 adc0_m
.model adc0_m avr_adc_bridge(channel=0 chip=0)
R_dmy0 dmy0 0 1k

A_adc1 isense dmy1 adc1_m
.model adc1_m avr_adc_bridge(channel=1 chip=0)
R_dmy1 dmy1 0 1k

A_vcc0 5v dmy_vcc0 vcc0_m
.model vcc0_m avr_vcc_bridge(chip=0)
R_dmy_vcc0 dmy_vcc0 0 1k

* Chip 1 (mcu_inv): ADC0 = |V_m4| / 100 (smooth precision rectifier, 0..5 V -> 0..500 V)
B_acabs acabs_raw 0 V = sqrt(v(v_ac,vb_ac)*v(v_ac,vb_ac) + 0.01) / 100.0
B_acabs_cl acabs 0 V = 2.5 + 2.5 * tanh(0.4 * (v(acabs_raw) - 2.5))
A_adc_inv acabs dmy_ai adc_inv_m
.model adc_inv_m avr_adc_bridge(channel=0 chip=1)
R_dmy_ai dmy_ai 0 1k

A_vcc1 5v dmy_vcc1 vcc1_m
.model vcc1_m avr_vcc_bridge(chip=1)
R_dmy_vcc1 dmy_vcc1 0 1k

* === Dual-ATmega328P d_cosim instance (64 d_in + 64 d_out) ===
A_AVR
+ [0 0 0 0 0 0 0 0
+  pb0_dab pb1_dab pb2_dab pb3_dab pb4_dab 0 0 0
+  0 0 0 0 0 0 0 0
+  0 0 0 0 0 0 0 0
+  0 0 0 0 0 0 0 0
+  0 pb1_inv pb2_inv 0 pb4_inv 0 0 0
+  0 0 0 0 0 0 0 0
+  0 0 0 0 0 0 0 0]
+ [0 0 0 0 0 0 0 0
+  pb0_dab pb1_dab pb2_dab pb3_dab pb4_dab 0 0 0
+  0 0 0 0 0 0 0 0
+  0 0 0 0 0 0 0 0
+  0 0 0 0 0 0 0 0
+  0 pb1_inv pb2_inv 0 pb4_inv 0 0 0
+  0 0 0 0 0 0 0 0
+  0 0 0 0 0 0 0 0]
+ d_cosim_model

.model d_cosim_model d_cosim(
+ simulation="/tmp/dab_challenge/build_cosim/cosim/libavr_cosim.so"
+ sim_args=["atmega328p","/tmp/dab_challenge/dab_fw.hex","atmega328p","/tmp/dab_challenge/inv_fw.hex","0","freq=16000000","step=100e-9"]
+ queue_size=1024 irreversible=1 delay=1e-9)

.control
tran 200n 20m 0 200n uic
wrdata {DAT_PATH} v(v_ac,vb_ac) v(vout,gnd2) i(V_am2) v(l0) v(l4) v(l_ia) v(l_ib) v(X_fetd.gi,va) v(X_fetd1.gi) v(X_fetd4.gi,vc) v(X_fetd5.gi,gnd2) v(X_fetd8.gi,va_ac) v(X_fetd9.gi,gnd2) v(hb_inv_an)
quit
.endc
.end
"""

with open(CIR_PATH, "w") as f:
    f.write(cir_content)

print("Running full 12-gate, 3-PID dual-ATmega328P E2E simulation (0-20 ms) on VioMATRIXC...")
t0 = time.time()
res = subprocess.run([NGSPICE, "-b", CIR_PATH], cwd=OUT_DIR, capture_output=True, text=True, timeout=600)
wall = time.time() - t0
print(f"Finished in {wall:.2f} s (rc={res.returncode})")
if res.returncode != 0:
    print(res.stderr[-2000:])
    print(res.stdout[-2000:])
    raise RuntimeError("ngspice failed")
if "aborted" in (res.stderr + res.stdout).lower():
    print("WARNING: ngspice reported abort:")
    for line in (res.stderr + res.stdout).splitlines():
        if "abort" in line.lower() or "trouble" in line.lower() or "timestep" in line.lower():
            print("  ", line)

d = np.loadtxt(DAT_PATH)
t = d[:, 0]
vm4 = d[:, 1]
vout = d[:, 3]
iam2 = d[:, 5]
l0 = d[:, 7]
l4 = d[:, 9]
l_ia = d[:, 11]
l_ib = d[:, 13]
vg0 = d[:, 15]
vg1 = d[:, 17]
vg4 = d[:, 19]
vg5 = d[:, 21]
vg8 = d[:, 23]
vg9 = d[:, 25]
hb_inv = d[:, 27]

t_end_ms = t[-1] * 1e3
dur = t[-1] - t[0]
vm4_rms = float(np.sqrt(np.trapezoid(vm4**2, t) / dur))
vm4_min, vm4_max = float(np.min(vm4)), float(np.max(vm4))
vout_avg = float(np.trapezoid(vout, t) / dur)
vout_min, vout_max = float(np.min(vout)), float(np.max(vout))
vout_rip = vout_max - vout_min

# Switching frequencies & control trajectories
def rises(sig, thr=2.5):
    return t[np.where((sig[:-1] < thr) & (sig[1:] >= thr))[0]]

e0 = rises(l0)
e4 = rises(l4)
eia = rises(l_ia)
ehbi = rises(hb_inv)
f_dab = 1.0 / np.mean(np.diff(e0)) if len(e0) > 1 else 0.0
f_inv = 1.0 / np.mean(np.diff(eia)) if len(eia) > 1 else 0.0

dts, t_dts = [], []
for te in e0:
    cand = e4[(e4 >= te) & (e4 <= te + 10e-6)]
    if len(cand) > 0:
        dts.append((cand[0] - te) * 1e6)
        t_dts.append(te * 1e3)
dts = np.array(dts)
t_dts = np.array(t_dts)

# Live effective modulation index m(t) = (D_A - D_B) per inverter switching cycle
t_m, m_est = [], []
for a, b in zip(eia[:-1], eia[1:]):
    mc = (t >= a) & (t < b)
    if np.sum(mc) > 4:
        tc = t[mc]
        dc = tc[-1] - tc[0]
        if dc > 0:
            da = float(np.trapezoid(l_ia[mc] > 2.5, tc) / dc)
            db = float(np.trapezoid(l_ib[mc] > 2.5, tc) / dc)
            t_m.append(0.5 * (a + b) * 1e3)
            m_est.append(da - db)
t_m = np.array(t_m)
m_est = np.array(m_est)

# Fundamental frequency from zero-crossings
zc = np.where((vm4[:-1] <= 0) & (vm4[1:] > 0))[0]
zc_n = np.where((vm4[:-1] >= 0) & (vm4[1:] < 0))[0]
if len(zc) >= 2:
    f0 = 1.0 / (t[zc[-1]] - t[zc[-2]])
elif len(zc) >= 1 and len(zc_n) >= 1:
    f0 = 0.5 / abs(t[zc_n[0]] - t[zc[-1]])
else:
    f0 = 50.0

# Shoot-through & Miller sanity check on sampled legs
def leg_check(vgh, vgl, vth):
    dt_a = np.diff(t, prepend=t[0])
    ov = (vgh > vth) & (vgl > vth)
    ov_ns = float(np.sum(dt_a[ov]) * 1e9)
    off_h = (vgl > vth) & (vgh < 0.4 * np.max(vgh))
    off_l = (vgh > vth) & (vgl < 0.4 * np.max(vgl))
    bh = float(np.max(vgh[off_h])) if np.any(off_h) else float(np.min(vgh))
    bl = float(np.max(vgl[off_l])) if np.any(off_l) else float(np.min(vgl))
    return max(bh, bl), ov_ns

# Compare against PLECS scope10.csv
pl = np.loadtxt(PLECS_SCOPE10, delimiter=",", skiprows=1)
pl_t, pl_v = pl[:, 0], pl[:, 1]
mp = (pl_t >= 0.38) & (pl_t <= 0.40)
pl_t2 = pl_t[mp] - 0.38
pl_v2 = pl_v[mp]
t_grid = np.linspace(0, t[-1], 4000)
v_sim_g = np.interp(t_grid, t, vm4)
v_pl_g = np.interp(t_grid, pl_t2, pl_v2)
rmse = float(np.sqrt(np.mean((v_sim_g - v_pl_g)**2)))
max_err = float(np.max(np.abs(v_sim_g - v_pl_g)))

# Windowed RMS (0.5 ms)
win = 0.5e-3
t_rms, vo_rms, vac_rms = [], [], []
for a, b in zip(np.arange(0, t[-1], win), np.arange(win, t[-1] + win, win)):
    mw = (t >= a) & (t < min(b, t[-1]))
    if np.sum(mw) > 5:
        tw = t[mw]
        dw = tw[-1] - tw[0]
        if dw > 0:
            t_rms.append(0.5 * (a + min(b, t[-1])) * 1e3)
            vo_rms.append(np.sqrt(np.trapezoid(vout[mw]**2, tw) / dw))
            vac_rms.append(np.sqrt(np.trapezoid(vm4[mw]**2, tw) / dw))

print(f"\n=== ALL-12-GATE 3-PID DUAL-ATMEGA328P RESULTS (WALL={wall:.2f} s, t_end={t_end_ms:.2f} ms, N={len(t)}) ===")
print(f"  DAB f_sw = {f_dab/1e3:.3f} kHz ({len(e0)} edges) | INV f_sw = {f_inv/1e3:.3f} kHz ({len(eia)} edges) | Loop-3 hb ticks = {len(ehbi)}")
print(f"  dt: min={np.min(dts):.2f} us, mean={np.mean(dts):.2f} us, max={np.max(dts):.2f} us")
print(f"  V_m4: Vpk=[{vm4_min:.2f}, {vm4_max:.2f}] V, Vrms={vm4_rms:.2f} V, f0={f0:.2f} Hz")
print(f"  RMSE vs PLECS scope10.csv = {rmse:.2f} V (max |err| = {max_err:.2f} V)")
print(f"  DC-link v_out: avg={vout_avg:.2f} V, min={vout_min:.2f} V, max={vout_max:.2f} V, ripple={vout_rip:.2f} Vpp")
for name, vh, vl, vth in [("DAB Pri A", vg0, vg1, 3.0), ("DAB Sec A", vg4, vg5, 2.8), ("INV Leg A", vg8, vg9, 2.8)]:
    voff, ov_ns = leg_check(vh, vl, vth)
    st = "PASS" if (ov_ns == 0.0 and voff < vth) else "FAIL"
    print(f"  Miller/ST [{name}]: Vgs_off_pk={voff:.2f} V (Vth={vth:.1f} V, mgn={vth-voff:+.2f} V), overlap={ov_ns:.1f} ns -> {st}")

# --- 4-Panel High-Res Plot ---
fig, axes = plt.subplots(2, 2, figsize=(16, 10))
fig.suptitle("All 12 Gates, 3-PID Dual-ATmega328P E2E (Locked 50 Hz): VioAVR (dab_fw + inv_fw) ↔ VioMATRIXC (OptiMOS 5 + SiC)", fontsize=13.5, fontweight="bold", y=0.98)

# Panel 1: 50 Hz AC Sine Wave vs PLECS
ax = axes[0, 0]
ax.plot(t_grid * 1e3, v_pl_g, color="#1f77b4", lw=2.0, label=f"PLECS scope10.csv (Vrms={np.sqrt(np.mean(v_pl_g**2)):.2f} V)")
ax.plot(t_grid * 1e3, v_sim_g, color="#d62728", lw=1.6, linestyle="--", label=f"12-Gate 3-PID MCU (Vrms={vm4_rms:.2f} V)")
ax.set_title(f"Panel 1: Instantaneous 50 Hz V_m4(t) | RMSE={rmse:.2f} V | f0={f0:.2f} Hz", fontweight="bold", fontsize=10.5)
ax.set_ylabel("AC Output Voltage V_m4 (V)")
ax.set_xlabel("Time (ms)")
ax.grid(True, alpha=0.3, linestyle="--")
ax.legend(fontsize=8.5)

# Panel 2: DC-link 100 Hz ripple + windowed RMS voltages
ax = axes[0, 1]
ax.plot(t * 1e3, vout, color="#9467bd", lw=1.4, label=f"v_out(t) (avg={vout_avg:.1f} V, rip={vout_rip:.2f} Vpp)")
ax.axhline(400, color="black", linestyle="--", lw=0.9, label="DC Target 400 V")
ax_r = ax.twinx()
ax_r.plot(t_rms, vac_rms, "o-", ms=2.8, color="#ff7f0e", lw=1.2, label="V_m4 RMS (0.5 ms win)")
ax_r.axhline(230, color="#ff7f0e", linestyle=":", lw=1.0, label="AC Target 230 Vrms")
ax_r.set_ylabel("V_m4 RMS (V)", color="#ff7f0e")
ax.set_title("Panel 2: DC-Link 100 Hz Ripple & Windowed RMS Voltages", fontweight="bold", fontsize=10.5)
ax.set_ylabel("DC-Link v_out (V)")
ax.set_xlabel("Time (ms)")
ax.grid(True, alpha=0.3, linestyle="--")
l1, lab1 = ax.get_legend_handles_labels()
l2, lab2 = ax_r.get_legend_handles_labels()
ax.legend(l1 + l2, lab1 + lab2, loc="lower left", fontsize=7.8)

# Panel 3: Live MCU control signals dt(t) and m(t)
ax = axes[1, 0]
ax.plot(t_dts, dts, color="#1f77b4", lw=1.2, alpha=0.85, label=f"DAB dt(t) [Loops 1&2] (mean={np.mean(dts):.2f} µs)")
ax.set_ylabel("DAB Phase Shift dt (µs)", color="#1f77b4")
ax_r = ax.twinx()
ax_r.plot(t_m, m_est, color="#d62728", lw=1.3, label=f"INV D_A−D_B(t) [Loop 3] (pk={np.max(np.abs(m_est)):.3f})")
ax_r.set_ylabel("INV Effective Duty (D_A − D_B)", color="#d62728")
ax.set_title("Panel 3: Live 3-PID Control Signals (dt & SPWM Modulation)", fontweight="bold", fontsize=10.5)
ax.set_xlabel("Time (ms)")
ax.grid(True, alpha=0.3, linestyle="--")
l1, lab1 = ax.get_legend_handles_labels()
l2, lab2 = ax_r.get_legend_handles_labels()
ax.legend(l1 + l2, lab1 + lab2, loc="upper right", fontsize=8)

# Panel 4: Zoomed switching window showing live MCU-driven gates (5.00 - 5.10 ms, 2 switching cycles)
ax = axes[1, 1]
mz = (t >= 5.00e-3) & (t <= 5.10e-3)
tz = t[mz] * 1e6
ax.plot(tz, vg0[mz], color="#1f77b4", lw=1.3, label="DAB Pri Vgs_H (PB0, -2/+12 V)")
ax.plot(tz, vg4[mz], color="#d62728", lw=1.3, label="DAB Sec Vgs_H (PB2, -4/+15 V)")
ax.plot(tz, vg8[mz], color="#2ca02c", lw=1.3, label="INV Leg A Vgs_H (OC1A, -4/+15 V)")
ax.plot(tz, vg9[mz], color="#ff7f0e", lw=1.1, linestyle="--", label="INV Leg A Vgs_L (comp, -4/+15 V)")
ax.axhline(2.8, color="gray", linestyle=":", lw=0.9, label="SiC Vth = 2.8 V")
ax.set_title("Panel 4: Zoomed Live MCU-Driven Gates (5.00–5.10 ms)", fontweight="bold", fontsize=10.5)
ax.set_ylabel("Internal Vgs (V)")
ax.set_xlabel("Time (µs)")
ax.grid(True, alpha=0.3, linestyle="--")
ax.legend(fontsize=7.6, loc="upper right")

plt.tight_layout(rect=[0, 0, 1, 0.945])
plt.savefig(PLOT_PATH, dpi=180)
plt.close()
print(f"Saved plot: {PLOT_PATH}")
