#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ngspice/sharedspice.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int g_ng_error = 0;

static int cb_getchar(char* output, int ident, void* userdata) {
    (void)ident; (void)userdata;
    if (!output) return 0;
    if (strstr(output, "ERROR") || strstr(output, "failed to load") || strstr(output, "Error:")) {
        g_ng_error = 1;
        fprintf(stderr, "  [ngspice] %s\n", output);
    }
    return 0;
}
static int cb_getstat(char* o, int i, void* u) { (void)o; (void)i; (void)u; return 0; }
static int cb_exit(int s, NG_BOOL im, NG_BOOL q, int i, void* u) { (void)im; (void)q; (void)i; (void)u; return s; }
static int cb_initdata(pvecinfoall d, int i, void* u) { (void)d; (void)i; (void)u; return 0; }
static int cb_bgthread(NG_BOOL f, int i, void* u) { (void)f; (void)i; (void)u; return 0; }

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

static void resample_dft(const double* t, const double* y, int n,
                         double t0, double t1, int nsamp, double f0,
                         double* out_vdc, double* out_vrms, double* out_vpk,
                         double* out_fund_pk, double* out_thd_pct) {
    double dt = (t1 - t0) / (double)nsamp;
    double* s = (double*)malloc((size_t)nsamp * sizeof(double));
    int j = 0;
    double sum = 0.0, sum2 = 0.0, vmax = 0.0;

    for (int k = 0; k < nsamp; k++) {
        double tk = t0 + (double)k * dt;
        while (j + 1 < n && t[j + 1] < tk) j++;
        double val;
        if (j + 1 < n && t[j + 1] > t[j]) {
            double alpha = (tk - t[j]) / (t[j + 1] - t[j]);
            val = y[j] + alpha * (y[j + 1] - y[j]);
        } else {
            val = y[j];
        }
        s[k] = val;
        sum += val;
        sum2 += val * val;
        if (fabs(val) > vmax) vmax = fabs(val);
    }

    *out_vdc = sum / (double)nsamp;
    *out_vrms = sqrt(sum2 / (double)nsamp);
    *out_vpk = vmax;

    double harm_sq = 0.0;
    double fund_pk = 0.0;
    int max_h = 15;
    for (int h = 1; h <= max_h; h++) {
        double re = 0.0, im = 0.0;
        double w = 2.0 * M_PI * f0 * (double)h;
        for (int k = 0; k < nsamp; k++) {
            double ang = w * ((double)k * dt);
            re += s[k] * cos(ang);
            im += s[k] * sin(ang);
        }
        double mag = (2.0 / (double)nsamp) * hypot(re, im);
        if (h == 1) fund_pk = mag;
        else harm_sq += mag * mag;
    }
    *out_fund_pk = fund_pk;
    *out_thd_pct = (fund_pk > 1e-6) ? (100.0 * sqrt(harm_sq) / fund_pk) : 999.0;
    free(s);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <netlist.cir> [label] [f0_hz] [t_start] [t_end]\n", argv[0]);
        return 2;
    }
    const char* net = argv[1];
    const char* label = argc >= 3 ? argv[2] : "spwm";
    double f0 = argc >= 4 ? atof(argv[3]) : 500.0;
    double t0 = argc >= 5 ? atof(argv[4]) : 2.0e-3;
    double t1 = argc >= 6 ? atof(argv[5]) : 6.0e-3;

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

    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "source %s", net);
    if (ngSpice_Command(cmd) != 0 || ngSpice_Command("run") != 0 || g_ng_error) {
        fprintf(stderr, "FAIL [%s]: simulation failed\n", label);
        return 1;
    }

    double *t = NULL, *va = NULL, *vb = NULL, *ibus = NULL;
    int nt = 0, na = 0, nb = 0, ni = 0;
    if (copy_vec("time", &t, &nt) != 0 ||
        copy_vec("out_a", &va, &na) != 0 ||
        copy_vec("out_b", &vb, &nb) != 0) {
        fprintf(stderr, "FAIL [%s]: missing output vectors\n", label);
        free(t); free(va); free(vb);
        return 1;
    }
    (void)copy_vec("vbus#branch", &ibus, &ni);

    double* vdiff = (double*)malloc((size_t)nt * sizeof(double));
    for (int i = 0; i < nt; i++) vdiff[i] = va[i] - vb[i];

    double vdc = 0, vrms = 0, vpk = 0, fund_pk = 0, thd = 0;
    resample_dft(t, vdiff, nt, t0, t1, 4096, f0, &vdc, &vrms, &vpk, &fund_pk, &thd);

    double ipk = 0.0;
    if (ibus && ni == nt) {
        for (int i = 0; i < ni; i++) {
            if (fabs(ibus[i]) > ipk) ipk = fabs(ibus[i]);
        }
    }

    int ok = (fund_pk > 12.0 && fund_pk < 24.0) &&
             (fabs(vdc) < 1.0) &&
             (thd < 15.0) &&
             (ipk < 10.0); /* no shoot-through (would be > 100 A for 24 V / 0.2 Ohm) */

    printf("%s [%s] rows=%d window=[%.1f..%.1f ms]\n", ok ? "PASS" : "FAIL", label, nt, t0 * 1e3, t1 * 1e3);
    printf("  V_out(diff): Vpk=%.2f V, Vrms=%.2f V, Vdc=%+.3f V\n", vpk, vrms, vdc);
    printf("  Fundamental (%.0f Hz): %.2f Vpk | THD (h2..h15): %.2f%% | Ibus_pk: %.2f A\n",
           f0, fund_pk, thd, ipk);

    free(t); free(va); free(vb); free(vdiff); free(ibus);
    return ok ? 0 : 1;
}
