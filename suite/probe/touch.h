/* A contact is eligible only after a clean release. No Arduino or ESP
   dependencies, so the same detector can be exercised on the host. */
#ifndef AUDOBD_PROBE_TOUCH_H
#define AUDOBD_PROBE_TOUCH_H

enum Reading { UP, NO_DATA, UNSTEADY, OUTSIDE, CENTER };
enum Feedback { WAIT, ARMED, LIFT, MISSED, UNSTABLE, NO_SIGNAL, TAP };
typedef struct {
    unsigned quiet, hits, outside, jitter, flat;
    int armed, touched;
} Detector;

static inline enum Reading pressure(int z1, int z2) {
    if ((z1==0 && z2==0) || (z1==4095 && z2==4095)) return NO_DATA;
    if (z1<=60 || z1+4095-z2<=350) return UP;
    return UNSTEADY; /* contact, still needs position */
}

static inline void sort5(int v[5]) {
    for (int i=1; i<5; ++i) {
        int k=v[i], j=i;
        while (j>0 && v[j-1]>k) { v[j]=v[j-1]; --j; }
        v[j]=k;
    }
}

static inline enum Reading position(int x[5], int y[5]) {
    sort5(x);
    sort5(y);
    /* Use the monitor's median and span check before classifying a press.
       The raw center window stays the same as the original screen test. */
    if (x[4]-x[0]>=250 || y[4]-y[0]>=250) return UNSTEADY;
    if (x[2]>=1560 && x[2]<=2680 && y[2]>=1510 && y[2]<=2380) return CENTER;
    return OUTSIDE;
}

static inline enum Feedback observe(Detector *d, enum Reading sample) {
    if (sample==NO_DATA) {
        d->quiet=d->hits=d->outside=d->jitter=0;
        d->armed=0;
        if (++d->flat==150) return NO_SIGNAL;
        return WAIT;
    }
    d->flat=0;
    if (sample==UP) {
        d->hits=d->outside=d->jitter=0;
        if (++d->quiet==5) {
            d->armed=1;
            d->touched=0;
            return ARMED;
        }
        return WAIT;
    }
    d->quiet=0;
    if (!d->armed) {
        if (!d->touched) { d->touched=1; return LIFT; }
        return WAIT;
    }
    if (sample==CENTER) {
        d->outside=d->jitter=0;
        if (++d->hits==3) { d->armed=0; return TAP; }
        return WAIT;
    }
    d->hits=0;
    if (sample==UNSTEADY) {
        if (++d->jitter==10) return UNSTABLE;
        return WAIT;
    }
    /* A single settling sample outside the target used to invalidate
       the whole press. A deliberate press starting elsewhere still needs
       a lift, so dragging across the target cannot confirm the screen. */
    d->jitter=0;
    if (++d->outside>=3) {
        d->armed=0;
        d->touched=1;
        return MISSED;
    }
    return WAIT;
}
#endif
