import os
import shutil
import numpy as np
from numpy.linalg import lstsq
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

OUT_DIR = "/tmp/dab_challenge"
DAT_100NS = os.path.join(OUT_DIR, "dab_all12gates_3pid_100ns.dat")
PLECS_CSV = os.path.join(OUT_DIR, "dab_zip", "scope10.csv")
PLOT_PATH = os.path.join(OUT_DIR, "plots", "dab_plecs_visual_match_100ns_clean.png")
EXPORT_PATH = "/working_dir/c_9f4e806eda3dbadc/artifacts/file_generation/ttl=63d/output/dab_plecs_visual_match_100ns_clean.png"
os.makedirs(os.path.dirname(EXPORT_PATH), exist_ok=True)

da = np.loadtxt(DAT_100NS)
pl = np.loadtxt(PLECS_CSV, delimiter=",", skiprows=1)

t, vm4, vout, l_ia, l_ib = da[:, 0], da[:, 1], da[:, 3], da[:, 11], da[:, 13]
mp = (pl[:, 0] >= 0.38) & (pl[:, 0] <= 0.40)
tp, vp = pl[mp, 0] - 0.38, pl[mp, 1]

# Uniform grid over exact 20.00 ms
N = 4096
tg = np.linspace(0, 0.020, N, endpoint=False)
vsg = np.interp(tg, t, vm4)
vpg = np.interp(tg, tp, vp)

# Raw error (t = 0 aligned)
err_raw = vsg - vpg
rmse_raw = float(np.sqrt(np.mean(err_raw**2)))
max_err_raw = float(np.max(np.abs(err_raw)))

# Optimal phase shift alignment
best_rmse, best_shift_us = 1e9, 0.0
for s_us in np.linspace(-600, 600, 241):
    vpg_s = np.interp((tg + s_us * 1e-6) % 0.020, tp, vp)
    rv = float(np.sqrt(np.mean((vsg - vpg_s)**2)))
    if rv < best_rmse:
        best_rmse, best_shift_us = rv, float(s_us)

vpg_al = np.interp((tg + best_shift_us * 1e-6) % 0.020, tp, vp)
err_al = vsg - vpg_al
max_err_al = float(np.max(np.abs(err_al)))

# True RMS & FFT THD (H2-H40)
rms_p = float(np.sqrt(np.trapezoid(vp**2, tp) / (tp[-1] - tp[0])))
rms_s = float(np.sqrt(np.trapezoid(vm4**2, t) / (t[-1] - t[0])))

def fft_metrics(sig):
    spec = np.fft.rfft(sig) / (len(sig) / 2.0)
    mags = np.abs(spec)
    h1 = mags[1]
    thd = float(np.sqrt(np.sum(mags[2:41]**2)) / h1 * 100.0)
    return float(mags[0]/2.0), float(h1), mags, thd

dc_p, h1_p, mp_m, thd_p = fft_metrics(vpg)
dc_s, h1_s, ms_m, thd_s = fft_metrics(vsg)

# Best-fit fundamental f0 (least-squares sine fit)
freqs = np.linspace(48.0, 52.0, 401)
best_e, f0_s = 1e99, 50.0
for f in freqs:
    A = np.column_stack([np.sin(2*np.pi*f*tg), np.cos(2*np.pi*f*tg), np.ones_like(tg)])
    c, _, _, _ = lstsq(A, vsg, rcond=None)
    e = np.sum((A @ c - vsg)**2)
    if e < best_e:
        best_e, f0_s = e, float(f)

# HF ripple in 1 ms positive crest [4.5, 5.5 ms]
mc_s = (t >= 4.5e-3) & (t <= 5.5e-3)
mc_p = (tp >= 4.5e-3) & (tp <= 5.5e-3)
rip_s = vm4[mc_s] - np.polyval(np.polyfit(t[mc_s], vm4[mc_s], 2), t[mc_s])
rip_p = vp[mc_p] - np.polyval(np.polyfit(tp[mc_p], vp[mc_p], 2), tp[mc_p])
rs_pp, rs_rms = float(np.ptp(rip_s)), float(np.std(rip_s))
rp_pp, rp_rms = float(np.ptp(rip_p)), float(np.std(rip_p))

# Pulse symmetry check
r = t[np.where((l_ia[:-1] < 2.5) & (l_ia[1:] >= 2.5))[0]]
p_us = np.diff(r) * 1e6
f_inv = 1.0 / np.mean(np.diff(r)) if len(r) > 1 else 0.0

print("=== RAW METRICS (100 ns d_cosim, Guarded |da−db|>160 Slack-Sched inv_fw.c) ===")
print(f"  Samples: {len(t)} (PLECS: {len(tp)})")
print(f"  Vpk: [{vm4.min():.2f}, {vm4.max():.2f}] V (PLECS: [{vp.min():.2f}, {vp.max():.2f}] V)")
print(f"  Mean (DC): {vm4.mean():.2f} V (FFT DC: {dc_s:.2f} V) | True RMS: {rms_s:.2f} V (PLECS: {rms_p:.2f} V)")
print(f"  f0 (sine fit): {f0_s:.2f} Hz | INV f_sw: {f_inv/1e3:.3f} kHz ({len(r)} rises, T={np.min(p_us):.2f}/{np.median(p_us):.2f}/{np.max(p_us):.2f} us)")
print(f"  THD (H2-H40): {thd_s:.2f}% (PLECS: {thd_p:.2f}%)")
print(f"  Harmonics (% of H1): H2={ms_m[2]/h1_s*100:.2f}%, H3={ms_m[3]/h1_s*100:.2f}%, H4={ms_m[4]/h1_s*100:.2f}%, H5={ms_m[5]/h1_s*100:.2f}%, H7={ms_m[7]/h1_s*100:.2f}%, H9={ms_m[9]/h1_s*100:.2f}%")
print(f"  RMSE (t=0): {rmse_raw:.2f} V (max |err|={max_err_raw:.2f} V)")
print(f"  RMSE (aligned {best_shift_us:+.1f} us): {best_rmse:.2f} V (max |err|={max_err_al:.2f} V)")
print(f"  HF ripple [4.5-5.5 ms]: SIM={rs_pp:.2f} Vpp ({rs_rms:.2f} Vrms) | PLECS={rp_pp:.2f} Vpp ({rp_rms:.2f} Vrms)")
for idx_i in [100, 300]:
    a, b = r[idx_i], r[idx_i+1]
    mc = (t >= a) & (t < b)
    tc = t[mc]
    ta_hi = np.trapezoid((l_ia[mc] > 2.5).astype(float), tc) * 1e6
    tb_hi = np.trapezoid((l_ib[mc] > 2.5).astype(float), tc) * 1e6
    print(f"  Crest idx={idx_i} (t={a*1e3:.2f} ms): T={(b-a)*1e6:.2f} us | ia={ta_hi:.2f} us, ib={tb_hi:.2f} us | sum={ta_hi+tb_hi:.2f} us | diff={ta_hi-tb_hi:+.2f} us")

# --- 3-Row Plot ---
fig = plt.figure(figsize=(16.5, 9.8))
gs = fig.add_gridspec(2, 6, height_ratios=[1.05, 1.0], hspace=0.36, wspace=0.55)
fig.suptitle(
    "PLECS scope10.csv vs Dual-ATmega328P VioMATRIXC (100 ns d_cosim, Guarded |da−db|>160 Slack-Sched inv_fw.c)",
    fontsize=13.5, fontweight="bold", y=0.975
)

ax1a = fig.add_subplot(gs[0, 0:2])
ax1a.plot(tg * 1e3, vpg, color="#1f77b4", lw=1.8)
ax1a.axhline(0, color="gray", lw=0.6, alpha=0.5)
ax1a.set_title(f"PLECS scope10.csv Alone\n{rms_p:.2f} Vrms | [{vp.min():.1f}, {vp.max():.1f}] V | THD={thd_p:.2f}%", fontweight="bold", fontsize=10)
ax1a.set_xlabel("Time (ms)")
ax1a.set_ylabel("V_m4 (V)")
ax1a.set_xlim(0, 20)
ax1a.set_ylim(-365, 365)
ax1a.grid(True, alpha=0.3, linestyle="--")

ax1b = fig.add_subplot(gs[0, 2:4])
ax1b.plot(tg * 1e3, vsg, color="#d62728", lw=1.6)
ax1b.axhline(0, color="gray", lw=0.6, alpha=0.5)
ax1b.set_title(f"Dual-MCU VioMATRIXC (100 ns) Alone\n{rms_s:.2f} Vrms | [{vm4.min():.1f}, {vm4.max():.1f}] V | THD={thd_s:.2f}%", fontweight="bold", fontsize=10)
ax1b.set_xlabel("Time (ms)")
ax1b.set_ylabel("V_m4 (V)")
ax1b.set_xlim(0, 20)
ax1b.set_ylim(-365, 365)
ax1b.grid(True, alpha=0.3, linestyle="--")

ax1c = fig.add_subplot(gs[0, 4:6])
ax1c.plot(tg * 1e3, vpg, color="#1f77b4", lw=2.0, label="PLECS scope10.csv")
ax1c.plot(tg * 1e3, vsg, color="#d62728", lw=1.3, linestyle="--", label="Dual-MCU (100 ns)")
ax1c.axhline(0, color="gray", lw=0.6, alpha=0.5)
ax1c.set_title(f"Exact Overlay (t=0 aligned)\nRMSE={rmse_raw:.2f} V | f0={f0_s:.2f} Hz", fontweight="bold", fontsize=10)
ax1c.set_xlabel("Time (ms)")
ax1c.set_ylabel("V_m4 (V)")
ax1c.set_xlim(0, 20)
ax1c.set_ylim(-365, 365)
ax1c.grid(True, alpha=0.3, linestyle="--")
ax1c.legend(loc="lower left", fontsize=8)

ax2 = fig.add_subplot(gs[1, 0:3])
ax2.plot(tg * 1e3, err_raw, color="#9467bd", lw=1.1, alpha=0.85, label=f"Raw error (t=0): RMSE={rmse_raw:.2f} V, max={max_err_raw:.2f} V")
ax2.plot(tg * 1e3, err_al, color="#2ca02c", lw=1.2, label=f"Phase-aligned ({best_shift_us:+.0f} µs): RMSE={best_rmse:.2f} V, max={max_err_al:.2f} V")
ax2.axhline(0, color="black", lw=0.8, alpha=0.6)
ax2.set_title("Panel 2: Direct Pointwise Error Trace  V_sim(t) − V_plecs(t)", fontweight="bold", fontsize=10.8)
ax2.set_xlabel("Time (ms)")
ax2.set_ylabel("Error (V)")
ax2.set_xlim(0, 20)
ax2.grid(True, alpha=0.3, linestyle="--")
ax2.legend(loc="lower left", fontsize=8.3, framealpha=0.95)

ax3 = fig.add_subplot(gs[1, 3:6])
ax3.plot(tp[mc_p] * 1e3, vp[mc_p], color="#1f77b4", lw=2.2, label=f"PLECS (HF ripple = {rp_pp:.2f} Vpp)")
ax3.plot(t[mc_s] * 1e3, vm4[mc_s], color="#d62728", lw=1.1, alpha=0.9, label=f"Dual-MCU 100 ns (HF ripple = {rs_pp:.2f} Vpp)")
ax3.set_title("Panel 3: Zoomed 1 ms Positive Crest (4.5–5.5 ms) — HF Ripple", fontweight="bold", fontsize=10.8)
ax3.set_xlabel("Time (ms)")
ax3.set_ylabel("V_m4 (V)")
ax3.set_xlim(4.5, 5.5)
ax3.grid(True, alpha=0.3, linestyle="--")
ax3.legend(loc="lower center", fontsize=8.5, framealpha=0.95)

plt.subplots_adjust(top=0.89, bottom=0.07, left=0.055, right=0.985)
plt.savefig(PLOT_PATH, dpi=180)
plt.close()
shutil.copy2(PLOT_PATH, EXPORT_PATH)
print(f"Saved: {PLOT_PATH}")
print(f"Copied: {EXPORT_PATH}")
