// Host only. Clock the real screen program against synthetic ADC responses.
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <setjmp.h>
#define BIT(n) (1u<<(n))
enum { GPIO_OUT_W1TS_REG, GPIO_OUT_W1TC_REG, GPIO_OUT1_W1TS_REG, GPIO_OUT1_W1TC_REG,
       GPIO_ENABLE1_W1TS_REG, GPIO_ENABLE_W1TS_REG, SIG_GPIO_OUT_IDX=256, IO_MUX_GPIO39_REG=39 };
// This is a bus model. It checks which pins the compiled C code clocks and
// how it consumes the bit stream. It cannot test the silicon or pad voltage.
static unsigned in_enabled,levels[2],clocks,cmdbyte,linebit,frame;
static int flat;
static jmp_buf finish;
static char transcript[4096];
static unsigned size;
static void putreg(unsigned reg,unsigned value);
#define REG_READ(reg) linebit
#define REG_WRITE(reg,bits) putreg((reg),(bits))
#define PIN_INPUT_ENABLE(pin) (in_enabled=(pin))
#define PIN_FUNC_SELECT(pin,func) ((void)0)
#define REG_CLR_BIT(reg,bits) ((void)0)
#include "screen.c"
void gpio_pad_select_gpio(u32 pin){(void)pin;}
void gpio_output_set(u32 set,u32 clear,u32 ena,u32 dis){(void)ena;(void)dis;levels[0]=(levels[0]|set)&~clear;}
void gpio_matrix_out(u32 pin,u32 out,_Bool a,_Bool b){assert(pin==25||pin==32||pin==33);assert(out==256&&!a&&!b);}
void ets_delay_us(u32 n){(void)n;}
int uart_tx_one_char(char c){
    assert(size<sizeof(transcript)-1);
    transcript[size++]=c; transcript[size]=0;
    if(c=='\n' && (strstr(transcript,"AT2 TAP") || strstr(transcript,"AT2 TIMEOUT")))longjmp(finish,1);
    return 0;
}
static void putreg(unsigned reg,unsigned value){
    if(reg>=4)return;
    if(reg&1)levels[reg>>1]&=~value;else levels[reg>>1]|=value;
    if(reg==GPIO_OUT1_W1TC_REG && value==2){clocks=cmdbyte=0;frame++;}
    if(reg!=GPIO_OUT_W1TS_REG || value!=BIT(25) || (levels[1]&2))return;
    int clock=(clocks++)%24;
    if(clock<8){
        if(!clock)cmdbyte=0;
        cmdbyte=(cmdbyte<<1)|(levels[1]&1);
    }else{
        int down=frame>=10, raw=0;
        switch(cmdbyte){
            case 0xb0:raw=down?500:0;break;
            case 0xc0:raw=down?2900:4095;break;
            case 0xd0:raw=frame==10?800:2112;break;
            case 0x90:raw=1940;break;
            case 0x80:break;
            default:assert(0);
        }
        assert(in_enabled==39);
        linebit=flat?0:(((raw<<3)>>(23-clock))&1)<<7;
    }
}
int main(void){
    if(!setjmp(finish))start();
    assert(frame==13 && strstr(transcript,"AT2 READY\r\nAT2 ARMED\r\nAT2 TAP\r\n"));
    printf("One stray sample, then stable contact -> %s",transcript);
    flat=1;size=frame=0;
    if(!setjmp(finish))start();
    assert(frame==5400 && strstr(transcript,"AT2 SIGNAL") && !strstr(transcript,"AT2 TAP"));
    puts("Flat input -> no signal and timeout, no confirmation");
}
