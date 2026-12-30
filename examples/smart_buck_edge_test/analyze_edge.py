#!/usr/bin/env python3
"""Verify all 7 real-world edge-case assertions for Smart Buck co-simulation."""
import sys
import numpy as np

data = np.loadtxt("smart_buck_edge.dat", skiprows=1)
t       = data[:, 0] * 1e3        # ms
v_bus   = data[:, 1]
v_out   = data[:, 2]
v_lfb   = data[:, 3]
v_ghs   = data[:, 4]
v_gls   = data[:, 5]
v_fault = data[:, 6]
v_ocp   = data[:, 7]
v_hb    = data[:, 8]
v_ovf   = data[:, 9]

i_ind = (v_lfb - v_out) / 0.20    # Inductor current (A)

def win(t0, t1):
    return (t >= t0) & (t <= t1)

checks = []

# 1. Zero shoot-through across entire 14.5 ms run
shoot_pts = int(np.sum((v_ghs > 2.5) & (v_gls > 2.5)))
checks.append(("Zero Shoot-Through (500 ns dead-time)", shoot_pts == 0,
               f"overlap_samples={shoot_pts}"))

# 2. Soft-start & steady-state regulation (t = 2.8..3.9 ms, 24V in, 0.5A load)
m_ss = win(3.2, 3.9)
v_ss_mean = float(np.mean(v_out[m_ss]))
v_ss_rms  = float(np.sqrt(np.mean(v_out[m_ss] ** 2)))
v_ss_peak = float(np.max(v_out[win(0.0, 3.9)]))
flt_pre   = float(np.max(v_fault[win(0.0, 9.9)]))
checks.append(("Soft-Start & 5.0V Regulation (24V, 0.5A)",
               (4.75 <= v_ss_mean <= 5.25) and (v_ss_peak < 6.0) and (flt_pre < 0.5),
               f"Vavg={v_ss_mean:.3f}V, Vrms={v_ss_rms:.3f}V, Vpeak={v_ss_peak:.3f}V, false_trips={int(flt_pre>2.5)}"))

# 3. 2.5x Dynamic Load Step (t = 4.0..6.5 ms, 0.5A -> 1.25A)
m_step = win(4.0, 6.5)
m_step_settle = win(5.2, 6.4)
v_step_min = float(np.min(v_out[m_step]))
v_step_avg = float(np.mean(v_out[m_step_settle]))
v_step_rms = float(np.sqrt(np.mean(v_out[m_step_settle] ** 2)))
i_step_avg = float(np.mean(i_ind[m_step_settle]))
checks.append(("2.5x Load-Step Regulation (0.5A -> 1.25A)",
               (4.70 <= v_step_avg <= 5.30) and (v_step_min > 3.5) and (i_step_avg > 1.0),
               f"Vmin={v_step_min:.3f}V, Vsettled={v_step_avg:.3f}V, Vrms={v_step_rms:.3f}V, Iavg={i_step_avg:.3f}A"))

# 4. 42% Line Voltage Sag (t = 8.0 ms: 24V -> 14V)
m_sag_settle = win(8.8, 9.9)
v_sag_min = float(np.min(v_out[win(8.0, 9.9)]))
v_sag_avg = float(np.mean(v_out[m_sag_settle]))
v_sag_rms = float(np.sqrt(np.mean(v_out[m_sag_settle] ** 2)))
checks.append(("42% Line-Sag Recovery (24V -> 14V)",
               (4.70 <= v_sag_avg <= 5.30) and (v_sag_min > 3.2),
               f"Vmin={v_sag_min:.3f}V, Vsettled={v_sag_avg:.3f}V, Vrms={v_sag_rms:.3f}V"))

# 5. Hard Short-Circuit (t = 10.0 ms) + Asynchronous INT0 Hardware Trip Latency
ocp_idx = np.where((t >= 10.0) & (v_ocp > 2.5))[0]
flt_idx = np.where((t >= 10.0) & (v_fault > 2.5))[0]
if len(ocp_idx) > 0 and len(flt_idx) > 0:
    t_ocp = float(t[ocp_idx[0]])
    t_flt = float(t[flt_idx[0]])
    trip_lat_us = (t_flt - t_ocp) * 1e3
    m_off = win(t_flt + 0.05, t_flt + 1.0)
    gates_off_max = float(max(np.max(v_ghs[m_off]), np.max(v_gls[m_off])))
    ok_ocp = (trip_lat_us >= 0.0) and (trip_lat_us < 50.0) and (gates_off_max < 0.5)
    detail_ocp = f"t_ocp={t_ocp:.4f}ms, t_fault={t_flt:.4f}ms, latency={trip_lat_us:.2f}us, gates_max={gates_off_max:.3f}V"
else:
    ok_ocp = False
    detail_ocp = f"ocp_events={len(ocp_idx)}, fault_events={len(flt_idx)}"
checks.append(("Hard Short INT0 Trip & Immediate Gate Kill", ok_ocp, detail_ocp))

# 6. Automatic Hiccup Recovery & Re-Soft-Start after Short Clears (t = 13.8..14.4 ms)
m_rec = win(14.6, 15.9)
v_rec_avg = float(np.mean(v_out[m_rec]))
v_rec_rms = float(np.sqrt(np.mean(v_out[m_rec] ** 2)))
flt_rec_max = float(np.max(v_fault[m_rec]))
hb_edges = int(np.sum((v_hb[:-1] < 2.5) & (v_hb[1:] >= 2.5)))
checks.append(("Auto Hiccup Recovery & Control Heartbeat",
               (4.70 <= v_rec_avg <= 5.30) and (flt_rec_max < 0.5) and (hb_edges > 80),
               f"Vrec_avg={v_rec_avg:.3f}V, Vrec_rms={v_rec_rms:.3f}V, fault_clr={flt_rec_max:.2f}V, hb_edges={hb_edges}"))

# 7. Timer1 ICR1 Integrity across PB0/ICP1 Fault LED Toggle (40 kHz OVF = 20 kHz square wave)
m_post = win(12.0, 14.0)
ovf_post_edges = int(np.sum((v_ovf[m_post][:-1] < 2.5) & (v_ovf[m_post][1:] >= 2.5)))
ovf_khz = (ovf_post_edges * 2.0) / 2.0   # toggles / 2.0 ms => kHz
checks.append(("Timer1 ICR1 TOP Immune to PB0/ICP1 Toggle",
               39.0 <= ovf_khz <= 41.0,
               f"post_fault_OVF_freq={ovf_khz:.2f}kHz (expected 40.00kHz)"))

print(f"=== Smart Buck Edge-Case Verification ({len(t)} samples, 0..{t[-1]:.2f} ms) ===")
passed = 0
for name, ok, info in checks:
    status = "PASS" if ok else "FAIL"
    if ok:
        passed += 1
    print(f"[{status}] {name}: {info}")
print(f"Summary: {passed}/{len(checks)} edge tests passed")

sys.exit(0 if passed == len(checks) else 1)
