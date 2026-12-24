#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ngspice/sharedspice.h>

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

static double interp(const double* t, const double* y, int n, double tk, int* idx) {
    int j = *idx;
    while (j + 1 < n && t[j + 1] < tk) j++;
    *idx = j;
    if (j + 1 < n && t[j + 1] > t[j]) {
        double a = (tk - t[j]) / (t[j + 1] - t[j]);
        return y[j] + a * (y[j + 1] - y[j]);
    }
    return y[j];
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <netlist.cir> <out.csv>\n", argv[0]);
        return 2;
    }
    const char* net = argv[1];
    const char* csv_path = argv[2];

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
    const char* viospice_cm = getenv("VIOSPICE_CM");
    if (viospice_cm && viospice_cm[0]) {
        char cmd[512];
        snprintf(cmd, sizeof(cmd), "codemodel %s", viospice_cm);
        if (ngSpice_Command(cmd) != 0) {
            fprintf(stderr, "Failed to load VIOSPICE_CM=%s\n", viospice_cm);
            return 1;
        }
    }

    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "source %s", net);
    if (ngSpice_Command(cmd) != 0 || ngSpice_Command("run") != 0 || g_ng_error) {
        fprintf(stderr, "FAIL [classd_wav_amp]: simulation failed\n");
        return 1;
    }

    double *t = NULL, *vin = NULL, *va = NULL, *vb = NULL, *ibus = NULL;
    int nt = 0, nin = 0, na = 0, nb = 0, ni = 0;
    if (copy_vec("time", &t, &nt) != 0 ||
        copy_vec("audio", &vin, &nin) != 0 ||
        copy_vec("out_a", &va, &na) != 0 ||
        copy_vec("out_b", &vb, &nb) != 0) {
        fprintf(stderr, "FAIL [classd_wav_amp]: missing vectors\n");
        free(t); free(vin); free(va); free(vb);
        return 1;
    }
    (void)copy_vec("vbus#branch", &ibus, &ni);

    const int nsamp = 800;
    const double t0 = 0.0;
    const double t1 = t[nt - 1];
    FILE* csv = fopen(csv_path, "w");
    if (!csv) return 1;
    fprintf(csv, "t_ms,in_v,out_v\n");

    double *rx = (double*)malloc((size_t)nsamp * sizeof(double));
    double *ry = (double*)malloc((size_t)nsamp * sizeof(double));
    int j = 0;
    for (int k = 0; k < nsamp; k++) {
        double tk = t0 + (t1 - t0) * (double)k / (double)(nsamp - 1);
        double x = interp(t, vin, nt, tk, &j);
        double y = interp(t, va, nt, tk, &j) - interp(t, vb, nt, tk, &j);
        rx[k] = x;
        ry[k] = y;
        fprintf(csv, "%.4f,%.5f,%.5f\n", tk * 1000.0, x, y);
    }
    fclose(csv);

    /* Compute steady-state correlation & gain in [1.0 .. 9.5 ms] allowing small LC/ADC group delay */
    double best_r = -1.0, best_gain = 0.0;
    int best_lag = 0;
    double mean_x = 0.0, mean_y = 0.0, rms_x = 0.0, rms_y = 0.0;
    int i0 = (int)(nsamp * 0.15);
    int i1 = (int)(nsamp * 0.90);
    int count = i1 - i0;

    for (int i = i0; i < i1; i++) { mean_x += rx[i]; mean_y += ry[i]; }
    mean_x /= count;
    mean_y /= count;
    for (int i = i0; i < i1; i++) {
        rms_x += rx[i] * rx[i];
        rms_y += ry[i] * ry[i];
    }
    rms_x = sqrt(rms_x / count);
    rms_y = sqrt(rms_y / count);

    for (int lag = 0; lag <= 20; lag++) {
        double sxy = 0.0, sxx = 0.0, syy = 0.0;
        for (int i = i0; i < i1; i++) {
            double x = rx[i] - mean_x;
            double y = ry[i + lag] - mean_y;
            sxy += x * y;
            sxx += x * x;
            syy += y * y;
        }
        double r = (sxx > 0 && syy > 0) ? (sxy / sqrt(sxx * syy)) : 0.0;
        if (r > best_r) {
            best_r = r;
            best_gain = sxx > 0 ? (sxy / sxx) : 0.0;
            best_lag = lag;
        }
    }

    double lag_us = best_lag * ((t1 - t0) / (double)(nsamp - 1)) * 1e6;
    double ipk = 0.0;
    if (ibus && ni == nt) {
        for (int i = 0; i < ni; i++) {
            if (fabs(ibus[i]) > ipk) ipk = fabs(ibus[i]);
        }
    }

    int ok = (best_r > 0.90) && (rms_y > 5.0) && (fabs(mean_y) < 1.0) && (ipk < 10.0);
    printf("%s [classd_wav_amp] rows=%d\n", ok ? "PASS" : "FAIL", nt);
    printf("  Input  WAV: Vrms=%.3f V (dual-tone 500 Hz + 1500 Hz)\n", rms_x);
    printf("  Output SPK: Vrms=%.3f V, Vdc=%+.3f V, P_8ohm=%.2f W\n", rms_y, mean_y, (rms_y * rms_y) / 8.0);
    printf("  Match: Pearson r=%.4f | Gain=%.2fx (%.1f dB) | Delay=%.0f us | Ibus_pk=%.2f A\n",
           best_r, best_gain, 20.0 * log10(fabs(best_gain) + 1e-12), lag_us, ipk);

    free(t); free(vin); free(va); free(vb); free(ibus); free(rx); free(ry);
    return ok ? 0 : 1;
}
