#include <assert.h>
#include <stdio.h>
#include "touch.h"

static enum Feedback repeat(Detector *d, enum Reading sample, int count) {
    enum Feedback last=WAIT;
    for (int i=0; i<count; ++i) {
        assert(last!=TAP);
        last=observe(d,sample);
    }
    return last;
}

int main(void) {
    assert(pressure(0,4095)==UP);
    assert(pressure(0,0)==NO_DATA && pressure(4095,4095)==NO_DATA);
    assert(pressure(60,3000)==UP && pressure(90,4090)==UP);
    assert(pressure(181,3800)==UNSTEADY);
    int x[]={2101,2050,2130,2100,2095}, y[]={1930,1974,2041,1959,1870};
    assert(position(x,y)==CENTER);
    assert(x[2]==2100 && y[2]==1959);
    x[0]=110;
    assert(position(x,y)==UNSTEADY);
    int edge[]={380,400,415,382,397};
    assert(position(edge,y)==OUTSIDE);

    Detector d={0};
    /* A held finger at startup must never authorize the display. */
    assert(observe(&d,CENTER)==LIFT);
    assert(repeat(&d,CENTER,100)==WAIT);
    assert(repeat(&d,UP,4)==WAIT);
    assert(repeat(&d,CENTER,20)==WAIT);
    assert(repeat(&d,UP,5)==ARMED);
    /* First sample is outside, then noisy, followed by stable contact. */
    assert(observe(&d,OUTSIDE)==WAIT);
    assert(observe(&d,UNSTEADY)==WAIT);
    assert(repeat(&d,CENTER,2)==WAIT);
    assert(observe(&d,CENTER)==TAP);

    d=(Detector){0};
    assert(repeat(&d,UP,5)==ARMED);
    assert(repeat(&d,OUTSIDE,3)==MISSED);
    assert(repeat(&d,CENTER,50)==WAIT); /* dragged onto the target */
    assert(repeat(&d,UP,5)==ARMED);
    assert(repeat(&d,UNSTEADY,10)==UNSTABLE);
    assert(repeat(&d,CENTER,2)==WAIT);
    assert(observe(&d,UNSTEADY)==WAIT);
    assert(repeat(&d,CENTER,2)==WAIT);
    assert(repeat(&d,NO_DATA,150)==NO_SIGNAL);
    assert(observe(&d,CENTER)==LIFT);
    assert(repeat(&d,UP,5)==ARMED);
    assert(repeat(&d,CENTER,3)==TAP);
    puts("Touch filter passed release, noise, offset, drag, stuck input and recovery checks.");
}
