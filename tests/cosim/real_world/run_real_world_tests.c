#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ngspice/sharedspice.h>

static int g_ng_error = 0;

static int cb_getchar(char* output, int ident, void* userdata) {
    (void)ident; (void)userdata;
    if (!output) return 0;
    if (strstr(output, "ERROR") || strstr(output, "failed to load simulation binary")) {
        g_ng_error = 1;
        fprintf(stderr, "  [ngspice] %s\n", output);
    }
    return 0;
}

static int cb_getstat(char* output, int ident, void* userdata) {
    (void)output; (void)ident; (void)userdata;
    return 0;
}

static int cb_exit(int status, NG_BOOL immediate, NG_BOOL quitexit, int ident, void* userdata) {
    (void)immediate; (void)quitexit; (void)ident; (void)userdata;
    return status;
}

static int cb_initdata(pvecinfoall intdata, int ident, void* userdata) {
    (void)intdata; (void)ident; (void)userdata;
    return 0;
}

static int cb_bgthread(NG_BOOL finished, int ident, void* userdata) {
    (void)finished; (void)ident; (void)userdata;
    return 0;
}

typedef struct {
    int len;
    double* t;
} TimeVec;

static void free_time(TimeVec* tv) {
    free(tv->t);
    tv->t = NULL;
    tv->len = 0;
}

static int copy_vec(const char* name, double** out, int* out_len) {
    pvector_info v = ngGet_Vec_Info((char*)name);
    if (!v || !v->v_realdata || v->v_length <= 0) return -1;
    double* buf = (double*)malloc((size_t)v->v_length * sizeof(double));
    if (!buf) return -1;
    memcpy(buf, v->v_realdata, (size_t)v->v_length * sizeof(double));
    *out = buf;
    *out_len = v->v_length;
    return 0;
}

static int run_netlist(const char* path, TimeVec* tv) {
    char cmd[1024];
    g_ng_error = 0;
    ngSpice_Command("remcirc");
    snprintf(cmd, sizeof(cmd), "source %s", path);
    if (ngSpice_Command(cmd) != 0) return -1;
    if (ngSpice_Command("run") != 0) return -1;
    if (g_ng_error) return -1;
    return copy_vec("time", &tv->t, &tv->len);
}

static double avg_in_window(const TimeVec* tv, const double* y, double t0, double t1) {
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i < tv->len; i++) {
        if (tv->t[i] >= t0 && tv->t[i] <= t1) {
            sum += y[i];
            n++;
        }
    }
    return n > 0 ? sum / (double)n : NAN;
}

static double max_in_window(const TimeVec* tv, const double* y, double t0, double t1) {
    double m = -1e30;
    for (int i = 0; i < tv->len; i++) {
        if (tv->t[i] >= t0 && tv->t[i] <= t1 && y[i] > m) m = y[i];
    }
    return m;
}

static double min_in_window(const TimeVec* tv, const double* y, double t0, double t1) {
    double m = 1e30;
    for (int i = 0; i < tv->len; i++) {
        if (tv->t[i] >= t0 && tv->t[i] <= t1 && y[i] < m) m = y[i];
    }
    return m;
}

static void write_pins32(FILE* f, const char* prefix) {
    for (int i = 0; i < 32; i++) fprintf(f, "%s%s%d", i ? " " : "", prefix, i);
}

static int test_pwm_rc_dac(const char* lib, const char* hex, const char* tmpdir) {
    char net[512];
    snprintf(net, sizeof(net), "%s/pwm_rc_dac.cir", tmpdir);
    FILE* f = fopen(net, "w");
    if (!f) return 1;
    fprintf(f, "* Real-World 1: ATmega328P Timer0 Fast PWM (62.5 kHz) -> RC Low-Pass DAC\n");
    fprintf(f, "A_avr ["); write_pins32(f, "di"); fprintf(f, "] ["); write_pins32(f, "do"); fprintf(f, "] avr_m\n");
    fprintf(f, ".model avr_m d_cosim(simulation=\"%s\" sim_args=[\"atmega328p\" \"%s\" \"0\" \"step=1e-7\"] delay=1e-9 queue_size=1024)\n", lib, hex);
    fprintf(f, "A_dac [do30] [pwm_raw] dac_m\n"); /* PD6 = 24 + 6 = 30 */
    fprintf(f, ".model dac_m dac_bridge(out_low=0 out_high=5 out_undef=0 input_load=1e-12 t_rise=5e-9 t_fall=5e-9)\n");
    fprintf(f, "R1 pwm_raw v_dac 1k\n");
    fprintf(f, "C1 v_dac 0 100n\n");
    fprintf(f, ".tran 1u 4m 0 2u\n.end\n");
    fclose(f);

    TimeVec tv = {0};
    double* vdac = NULL;
    int len = 0;
    if (run_netlist(net, &tv) != 0 || copy_vec("v_dac", &vdac, &len) != 0) {
        fprintf(stderr, "FAIL [pwm_rc_dac]: simulation failed\n");
        free_time(&tv); free(vdac);
        return 1;
    }

    double avg25 = avg_in_window(&tv, vdac, 1.0e-3, 1.9e-3);
    double avg75 = avg_in_window(&tv, vdac, 3.0e-3, 3.9e-3);
    int ok = (avg25 > 1.05 && avg25 < 1.45) && (avg75 > 3.55 && avg75 < 3.95);
    printf("%s [pwm_rc_dac] 25%% avg=%.3f V (expect ~1.25 V), 75%% avg=%.3f V (expect ~3.75 V), rows=%d\n",
           ok ? "PASS" : "FAIL", avg25, avg75, tv.len);
    free_time(&tv); free(vdac);
    return ok ? 0 : 1;
}

static int test_bjt_led_driver(const char* lib, const char* hex, const char* tmpdir) {
    char net[512];
    snprintf(net, sizeof(net), "%s/bjt_led_driver.cir", tmpdir);
    FILE* f = fopen(net, "w");
    if (!f) return 1;
    fprintf(f, "* Real-World 2: ATmega328P PB5 -> 2N2222 NPN Low-Side LED Driver\n");
    fprintf(f, "Vcc vcc 0 DC 5.0\n");
    fprintf(f, "A_avr ["); write_pins32(f, "di"); fprintf(f, "] ["); write_pins32(f, "do"); fprintf(f, "] avr_m\n");
    fprintf(f, ".model avr_m d_cosim(simulation=\"%s\" sim_args=[\"atmega328p\" \"%s\" \"0\"] delay=1e-9 queue_size=1024)\n", lib, hex);
    fprintf(f, "A_dac [do13] [pb5] dac_m\n");
    fprintf(f, ".model dac_m dac_bridge(out_low=0 out_high=5 out_undef=0 input_load=1e-12 t_rise=5e-9 t_fall=5e-9)\n");
    fprintf(f, "Rb pb5 base 1k\n");
    fprintf(f, "Q1 coll base 0 Q2N2222\n");
    fprintf(f, ".model Q2N2222 NPN(Is=14.34f Bf=255.9 Vaf=74.03 Ikf=0.2847 Rb=10 Rc=1 Cjc=7.306p Cje=22.01p)\n");
    fprintf(f, "Dled anode coll LED_RED\n");
    fprintf(f, ".model LED_RED D(Is=1e-22 N=2.2 Rs=5)\n");
    fprintf(f, "Rled vcc anode 220\n");
    fprintf(f, ".tran 2u 2m 0 5u\n.end\n");
    fclose(f);

    TimeVec tv = {0};
    double *vcoll = NULL, *vcc = NULL, *vanode = NULL;
    int l1 = 0, l2 = 0, l3 = 0;
    if (run_netlist(net, &tv) != 0 ||
        copy_vec("coll", &vcoll, &l1) != 0 ||
        copy_vec("vcc", &vcc, &l2) != 0 ||
        copy_vec("anode", &vanode, &l3) != 0) {
        fprintf(stderr, "FAIL [bjt_led_driver]: simulation failed\n");
        free_time(&tv); free(vcoll); free(vcc); free(vanode);
        return 1;
    }

    double vce_on  = min_in_window(&tv, vcoll, 0.1e-3, 0.45e-3);
    double vce_off = max_in_window(&tv, vcoll, 0.6e-3, 0.95e-3);
    double i_led_on = 0.0;
    double i_led_off = 0.0;
    for (int i = 0; i < tv.len; i++) {
        if (tv.t[i] >= 0.1e-3 && tv.t[i] <= 0.45e-3) {
            double curr = (vcc[i] - vanode[i]) / 220.0;
            if (curr > i_led_on) i_led_on = curr;
        } else if (tv.t[i] >= 0.6e-3 && tv.t[i] <= 0.95e-3) {
            double curr = (vcc[i] - vanode[i]) / 220.0;
            if (curr > i_led_off) i_led_off = curr;
        }
    }
    int ok = (vce_on < 0.30) && (vce_off > 3.0) &&
             (i_led_on > 0.008 && i_led_on < 0.020) && (i_led_off < 1.0e-5);
    printf("%s [bjt_led_driver] Vce_on=%.3f V, Vce_off=%.3f V, I_led_on=%.2f mA, I_led_off=%.4f mA, rows=%d\n",
           ok ? "PASS" : "FAIL", vce_on, vce_off, i_led_on * 1000.0, i_led_off * 1000.0, tv.len);
    free_time(&tv); free(vcoll); free(vcc); free(vanode);
    return ok ? 0 : 1;
}

static int test_button_debounce(const char* lib, const char* hex, const char* tmpdir) {
    char net[512];
    snprintf(net, sizeof(net), "%s/button_debounce_led.cir", tmpdir);
    FILE* f = fopen(net, "w");
    if (!f) return 1;
    fprintf(f, "* Real-World 3: Button Bounce Glitch Rejection (5 us glitch vs real press)\n");
    fprintf(f, "Vbtn btn 0 PWL(0 0 99u 0 100u 5 105u 5 106u 0 299u 0 300u 5 800u 5 801u 0 1200u 0)\n");
    fprintf(f, "Rpd btn 0 10k\n");
    fprintf(f, "A_adc [btn] [di26] adc_m\n"); /* PD2 = 24 + 2 = 26 */
    fprintf(f, ".model adc_m adc_bridge(in_low=1.5 in_high=3.0)\n");
    fprintf(f, "A_avr ["); write_pins32(f, "di"); fprintf(f, "] ["); write_pins32(f, "do"); fprintf(f, "] avr_m\n");
    fprintf(f, ".model avr_m d_cosim(simulation=\"%s\" sim_args=[\"atmega328p\" \"%s\" \"0\"] delay=1e-9 queue_size=1024)\n", lib, hex);
    fprintf(f, "A_dac [do13] [led] dac_m\n");
    fprintf(f, ".model dac_m dac_bridge(out_low=0 out_high=5 out_undef=0 input_load=1e-12 t_rise=5e-9 t_fall=5e-9)\n");
    fprintf(f, "Rload led 0 10k\n");
    fprintf(f, ".tran 1u 1.2m 0 2u\n.end\n");
    fclose(f);

    TimeVec tv = {0};
    double* vled = NULL;
    int len = 0;
    if (run_netlist(net, &tv) != 0 || copy_vec("led", &vled, &len) != 0) {
        fprintf(stderr, "FAIL [button_debounce_led]: simulation failed\n");
        free_time(&tv); free(vled);
        return 1;
    }

    double max_glitch = max_in_window(&tv, vled, 0.0, 290e-6);
    double max_press  = max_in_window(&tv, vled, 400e-6, 780e-6);
    double min_after  = min_in_window(&tv, vled, 900e-6, 1180e-6);
    int ok = (max_glitch < 0.5) && (max_press > 4.5) && (min_after < 0.5);
    printf("%s [button_debounce_led] glitch_max=%.3f V (<0.5), press_max=%.3f V (>4.5), released_min=%.3f V (<0.5), rows=%d\n",
           ok ? "PASS" : "FAIL", max_glitch, max_press, min_after, tv.len);
    free_time(&tv); free(vled);
    return ok ? 0 : 1;
}

static int test_dual_mcu_mosfet(const char* lib, const char* hex_master, const char* hex_slave, const char* tmpdir) {
    char net[512];
    snprintf(net, sizeof(net), "%s/dual_mcu_mosfet.cir", tmpdir);
    FILE* f = fopen(net, "w");
    if (!f) return 1;
    fprintf(f, "* Real-World 4: Dual ATmega328P Link -> 12V N-MOSFET Power Stage\n");
    fprintf(f, "V12 v12 0 DC 12.0\n");
    fprintf(f, "A_avr [");
    for (int i = 0; i < 64; i++) {
        if (i == 58) fprintf(f, "%sdo13", i ? " " : ""); /* chip 0 PB5 -> chip 1 PD2 */
        else fprintf(f, "%sdi%d", i ? " " : "", i);
    }
    fprintf(f, "] [");
    for (int i = 0; i < 64; i++) fprintf(f, "%sdo%d", i ? " " : "", i);
    fprintf(f, "] avr_m\n");
    fprintf(f, ".model avr_m d_cosim(simulation=\"%s\" sim_args=[\"atmega328p\" \"%s\" \"atmega328p\" \"%s\" \"0\"] delay=1e-9 queue_size=1024)\n",
            lib, hex_master, hex_slave);
    fprintf(f, "A_dac0 [do13] [m_pb5] dac_m\n");
    fprintf(f, "A_dac1 [do45] [s_gate_drv] dac_m\n");
    fprintf(f, ".model dac_m dac_bridge(out_low=0 out_high=5 out_undef=0 input_load=1e-12 t_rise=5e-9 t_fall=5e-9)\n");
    fprintf(f, "Rm m_pb5 0 10k\n");
    fprintf(f, "Rg s_gate_drv gate 100\n");
    fprintf(f, "Rgs gate 0 10k\n");
    fprintf(f, "M1 load gate 0 0 NMOS_LOGIC\n");
    fprintf(f, ".model NMOS_LOGIC NMOS(Level=1 Vto=1.5 Kp=1.0 Lambda=0.01)\n");
    fprintf(f, "Rload v12 load 50\n");
    fprintf(f, ".tran 1u 1m 0 2u\n.end\n");
    fclose(f);

    TimeVec tv = {0};
    double *vm = NULL, *vload = NULL;
    int l1 = 0, l2 = 0;
    if (run_netlist(net, &tv) != 0 ||
        copy_vec("m_pb5", &vm, &l1) != 0 ||
        copy_vec("load", &vload, &l2) != 0) {
        fprintf(stderr, "FAIL [dual_mcu_mosfet]: simulation failed\n");
        free_time(&tv); free(vm); free(vload);
        return 1;
    }

    /* Master HIGH (~50-180 us): slave inverts -> gate LOW -> MOSFET OFF -> load ~12 V */
    double load_when_master_hi = avg_in_window(&tv, vload, 50e-6, 180e-6);
    /* Master LOW (~250-380 us): slave inverts -> gate HIGH -> MOSFET ON -> load ~0 V */
    double load_when_master_lo = avg_in_window(&tv, vload, 250e-6, 380e-6);
    double m_hi = avg_in_window(&tv, vm, 50e-6, 180e-6);
    double m_lo = avg_in_window(&tv, vm, 250e-6, 380e-6);

    int ok = (m_hi > 4.5) && (m_lo < 0.5) && (load_when_master_hi > 11.5) && (load_when_master_lo < 0.5);
    printf("%s [dual_mcu_mosfet] master=%.2f/%.2f V, 12V load=%.2f/%.2f V (inverted), rows=%d\n",
           ok ? "PASS" : "FAIL", m_hi, m_lo, load_when_master_hi, load_when_master_lo, tv.len);
    free_time(&tv); free(vm); free(vload);
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <libavr_cosim.so> <hex_dir> <tmpdir>\n", argv[0]);
        return 2;
    }
    const char* lib = argv[1];
    const char* hexdir = argv[2];
    const char* tmpdir = argv[3];

    if (ngSpice_Init(cb_getchar, cb_getstat, cb_exit, NULL, cb_initdata, cb_bgthread, NULL) != 0) {
        fprintf(stderr, "ngSpice_Init failed\n");
        return 1;
    }

    const char* cm_dir = getenv("VMX_CM_DIR");
    if (cm_dir && cm_dir[0]) {
        const char* cms[] = {"analog.cm", "digital.cm", "xtradev.cm", "xtraevt.cm", NULL};
        for (int i = 0; cms[i]; i++) {
            char cmd[512];
            snprintf(cmd, sizeof(cmd), "codemodel %s/%s", cm_dir, cms[i]);
            ngSpice_Command(cmd);
        }
    }

    char h1[512], h2[512], h3[512], h4m[512], h4s[512];
    snprintf(h1, sizeof(h1), "%s/pwm_rc_dac.hex", hexdir);
    snprintf(h2, sizeof(h2), "%s/bjt_led_driver.hex", hexdir);
    snprintf(h3, sizeof(h3), "%s/button_debounce_led.hex", hexdir);
    snprintf(h4m, sizeof(h4m), "%s/dual_mcu_master.hex", hexdir);
    snprintf(h4s, sizeof(h4s), "%s/dual_mcu_slave_inv.hex", hexdir);

    int failures = 0;
    failures += test_pwm_rc_dac(lib, h1, tmpdir);
    failures += test_bjt_led_driver(lib, h2, tmpdir);
    failures += test_button_debounce(lib, h3, tmpdir);
    failures += test_dual_mcu_mosfet(lib, h4m, h4s, tmpdir);

    printf("\nSummary: %d/4 real-world co-simulation tests passed.\n", 4 - failures);
    return failures ? 1 : 0;
}
