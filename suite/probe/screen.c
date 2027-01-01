/* Deliberately freestanding. This program never initializes flash, NVS or radio.
   Targets the ELEGOO E32R28T pins verified in the Touch firmware. A power cycle
   discards all state. The blue circle is the only target and requires a fresh tap. */
#include "soc/io_mux_reg.h"
#include "soc/gpio_reg.h"
#include "soc/rtc_io_reg.h"
#include "soc/gpio_sig_map.h"
#include "touch.h"
typedef unsigned int u32;
extern void gpio_pad_select_gpio(u32 pin);
extern void gpio_output_set(u32,u32,u32,u32);
extern void gpio_matrix_out(u32,u32,_Bool,_Bool);
extern int uart_tx_one_char(char c);
extern void ets_delay_us(u32 us);
enum { DC=2, MOSI=13, SCK=14, CS=15, BL=21, TCLK=25, TDIN=32, TCS=33, TDOUT=39 };
static inline void set(int pin,int val) {
    if(pin<32) REG_WRITE(val?GPIO_OUT_W1TS_REG:GPIO_OUT_W1TC_REG, BIT(pin));
    else REG_WRITE(val?GPIO_OUT1_W1TS_REG:GPIO_OUT1_W1TC_REG, BIT(pin-32));
}
static void put(const char *s) { while(*s) uart_tx_one_char(*s++); }
static void byte(u32 b) {
    for(int i=7;i>=0;--i) {
        set(MOSI,(b>>i)&1); set(SCK,1); set(SCK,0);
    }
}
static void cmd(u32 c) { set(DC,0);byte(c);set(DC,1); }
static void word(u32 w) { byte(w>>8);byte(w); }
static void paint(void) {
    set(CS,0);
    cmd(1);ets_delay_us(150000);
    cmd(0x11);ets_delay_us(120000);
    cmd(0x3a);byte(0x55);cmd(0x36);byte(0x28);cmd(0x20);
    cmd(0x2a);word(0);word(319);cmd(0x2b);word(0);word(239);cmd(0x2c);
    for(int y=-120;y<120;++y) for(int x=-160;x<160;++x) {
        int d=x*x+y*y;
        word(d<=900?0x34ff:d<=1156?0xd71f:d<=1849?0x116b:0);
    }
    cmd(0x29);set(CS,1);set(BL,1);
}
static int read12(int c) {
    for(int i=7;i>=0;--i) {
        set(TDIN,(c>>i)&1);set(TCLK,1);ets_delay_us(1);set(TCLK,0);ets_delay_us(1);
    }
    int v=0;
    for(int i=0;i<16;++i) {
        set(TCLK,1);ets_delay_us(1);v=(v<<1)|((REG_READ(GPIO_IN1_REG)>>(TDOUT-32))&1);
        set(TCLK,0);ets_delay_us(1);
    }
    return (v>>3)&4095;
}
static void touch_begin(void) {
    /* ROM download mode does not run Arduino pinMode. Select the digital
       path explicitly for the four RTC-capable touch pins. GPIO39 is an
       input-only pin. Function selection alone does not request FUN_IE. */
    REG_CLR_BIT(RTC_IO_SENSOR_PADS_REG, RTC_IO_SENSE4_MUX_SEL);
    REG_CLR_BIT(RTC_IO_PAD_DAC1_REG, RTC_IO_PDAC1_MUX_SEL);
    REG_CLR_BIT(RTC_IO_XTAL_32K_PAD_REG, RTC_IO_X32P_MUX_SEL | RTC_IO_X32N_MUX_SEL);
    PIN_FUNC_SELECT(IO_MUX_GPIO39_REG, FUNC_GPIO39_GPIO39);
    PIN_INPUT_ENABLE(IO_MUX_GPIO39_REG);
    PIN_FUNC_SELECT(IO_MUX_GPIO25_REG, FUNC_GPIO25_GPIO25);
    PIN_FUNC_SELECT(IO_MUX_GPIO32_REG, FUNC_GPIO32_GPIO32);
    PIN_FUNC_SELECT(IO_MUX_GPIO33_REG, FUNC_GPIO33_GPIO33);
    set(TCS,1); set(TDIN,0); set(TCLK,0);
    gpio_matrix_out(TCS,SIG_GPIO_OUT_IDX,0,0);
    gpio_matrix_out(TDIN,SIG_GPIO_OUT_IDX,0,0);
    gpio_matrix_out(TCLK,SIG_GPIO_OUT_IDX,0,0);
    REG_WRITE(GPIO_ENABLE1_W1TS_REG, BIT(TCS-32)|BIT(TDIN-32));
    REG_WRITE(GPIO_ENABLE_W1TS_REG, BIT(TCLK));
}

static enum Reading sample(void) {
    int x[5], y[5];
    set(TCS,0);
    ets_delay_us(2);
    int z1=read12(0xb0);
    int z2=read12(0xc0);
    enum Reading s=pressure(z1,z2);
    if(s==UNSTEADY) {
        read12(0xd0); /* discard the conversion after switching axes */
        for(int i=0;i<5;++i) {
            x[i]=read12(0xd0);
            y[i]=read12(0x90);
        }
        s=position(x,y);
    }
    read12(0x80);
    set(TCS,1);
    return s;
}

static void confirmed(void) {
    /* Only redraw the target, leaving the display lit until host reset. */
    set(CS,0);
    cmd(0x2a);word(130);word(190);
    cmd(0x2b);word(90);word(150);cmd(0x2c);
    for(int y=-30;y<=30;++y) for(int x=-30;x<=30;++x) {
        int d=x*x+y*y;
        word(d<=900?0x27cd:d<=1156?0xd71f:0x116b);
    }
    set(CS,1);
}

__attribute__((noreturn)) void start(void) {
    const u32 lo=BIT(DC)|BIT(MOSI)|BIT(SCK)|BIT(CS)|BIT(BL);
    for(int n=0;n<32;n++) if(lo&(1u<<n)) gpio_pad_select_gpio(n);
    gpio_output_set(BIT(CS),lo^BIT(CS),lo,0);
    touch_begin();
    paint();
    Detector d={0};
    put("\r\nAT2 READY\r\n");
    for(int i=0; i<5400; ++i) {
        enum Feedback feedback=observe(&d,sample());
        switch(feedback) {
            case ARMED: put("AT2 ARMED\r\n"); break;
            case LIFT: put("AT2 LIFT\r\n"); break;
            case MISSED: put("AT2 MISS\r\n"); break;
            case UNSTABLE: put("AT2 UNSTABLE\r\n"); break;
            case NO_SIGNAL: put("AT2 SIGNAL\r\n"); break;
            case TAP:
                confirmed();
                for(;;) {put("AT2 TAP\r\n");ets_delay_us(200000);}
            default: break;
        }
        if(i%100==99) {
            put("AT2 READY\r\n");
            if(d.armed) put("AT2 ARMED\r\n");
        }
        ets_delay_us(10000);
    }
    put("AT2 TIMEOUT\r\n");
    set(BL,0);
    for(;;)ets_delay_us(100000);
}
