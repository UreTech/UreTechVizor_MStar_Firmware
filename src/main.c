/*
    UreTechVizor monitor controller firmware for 8051 based MStar TSUM series SoC's
    https://github.com/UreTech/
*/

#include <stdint.h>
#include <registers.h>
#include <init/init.h>
#include <variables.h>
#include <unknown/util.h>
#include <timer/timer.h>

// boot init for SoC
uint8_t __sdcc_external_startup(void)
{
    __xdata uint8_t *p = (__xdata uint8_t *)0x0400;
    uint16_t n = 0x0400;

    P3 &= (uint8_t)~0x20; // stay in flash bank 0
    MCU_CONTROL_REGISTER_WD_SWZ1 = 0x55; // wdt disable
    MCU_CONTROL_REGISTER_WD_SWZ2 = 0xAA;
    while (n--) *p++ = 0; // we need to fill 0x0400-0x07FF with zero
    return 0;
}

// interrupt handlers

// external interrupt 0
uint8_t irq_state;
void ex0_isr(void)   __interrupt(0){
    if((irq_state & 0x0C) == 0){
        P12 = 1;
        EVENT_FLAGS |= ONEBIT(0);
        EVENT_042D = 0;
        irq_state |= 0x0C;
    }
    IE0 = 0; // clear interrupt
}

// timer 0
uint16_t timer_counter;
uint8_t gate20;
void timer0_isr(void)__interrupt(1){
    TH0 = 0xF6;
    TL0 = 0xAE;
    timer_counter--;
    if(UART_TMO){
        UART_TMO--;
    }
    if(gate20){
        gate20--;
    }
    
    // 32bit global timer
    if(*((uint32_t*)(&XDATA[0x040B])) != 0xFFFFFFFF){
        // inc counter
        (*((uint32_t*)(&XDATA[0x040B])))++;
    }else{
        // reset counter
        (*((uint32_t*)(&XDATA[0x040B]))) = 0;
    }

    if(timer_counter == 0){

        if(UNKNOWN_COUNTER_0401){
            UNKNOWN_COUNTER_0401--;
            if(UNKNOWN_COUNTER_0401 == 0){
                EVENT_FLAGS |= ONEBIT(7);
            }
        }

        if (UNKNOWN_COUNTER_040F) {
            UNKNOWN_COUNTER_040F--;

            if (UNKNOWN_COUNTER_040F == 0) {
                uint8_t flags_406 = UNKNOWN_FLAGS_0406;
                if (flags_406 & ONEBIT(7)) {
                    UNKNOWN_FLAGS_0405 |= ONEBIT(0);
                }

                UNKNOWN_FLAGS_0406 = flags_406;
            }
        }

        if(UNKNOWN_COUNTER_0402){
            UNKNOWN_COUNTER_0402--;
            if(UNKNOWN_COUNTER_0402 == 0){
                EVENT_FLAGS |= ONEBIT(2);
            }
        }

        UNKNOWN_FLAGS_0474 |= ONEBIT(2);
        timer_counter = 0x03E8;
    }

    if((timer_counter % 0xFA) == 0){
        UNKNOWN_FLAGS_0474 |= ONEBIT(4);
    }

    TF0 = 0;
}

// B1_7E65
// external interrupt 1 or 0x0013 (scaler / DDC interrupt)
uint8_t unknown_var_B2R1;
uint16_t unknown_var_B1R1_B1R2_16BIT;
uint8_t unknown_var_B1R6;
void ex1_isr(void)   __interrupt(2){
    // this is very sketchy logic
    uint8_t adc_interrupt_flags = MCU_CONTROL_REGISTER_ADC_INT_FLAG & (MCU_CONTROL_REGISTER_ADC_INT_DATR_FLAG | MCU_CONTROL_REGISTER_ADC_INT_DATW_FLAG);
    /*
    THIS SECTION IS RELATED TO DDCCI COMMUNICATION
    AND NOT IMPLEMENTED YET
    if(adc_interrupt_flags != 0){
        if(adc_interrupt_flags != MCU_CONTROL_REGISTER_ADC_INT_DATW_FLAG){
            if(adc_interrupt_flags != MCU_CONTROL_REGISTER_ADC_INT_DATR_FLAG){
                IE1 = 0; // clear interrupt
                return; // should not reach here? i think?
            }
            unknown_var_B2R1 = 6;
            if(unknown_var_B1R6 == 0){
                unknown_var_B2R1 = 0;
                MCU_CONTROL_REGISTER_ADC_RBUF_WDP = unknown_var_B1R6;
                IE1 = 0; // clear interrupt
                return;
            }

            unknown_var_B1R1_B1R2_16BIT++;
            
        }

    }
    */

    IE1 = 0; // clear interrupt
}

// serial interrupt (not used)
void serial_isr(void)__interrupt(4){ 
    // not used
}

#define XTAL_HZ 14318180UL
#define XTAL_KHZ (XTAL_HZ / 1000)

typedef struct {
    uint16_t width;
    uint16_t height;

    uint16_t htotal;
    uint16_t vtotal;

    uint32_t pixel_clock;
} input_mode_t;

static const input_mode_t input_modes[] = {
    //   W     H      HTOTAL  VTOTAL  Pixel clock
    {   640,  480,      800,    525,  25175000 },
    {   800,  600,     1056,    628,  40000000 },
    {  1024,  768,     1344,    806,  65000000 },
    {  1280, 1024,     1688,   1066, 108000000 },
};

static const input_mode_t *detect_input_mode(uint16_t hsprd, uint16_t vtotal, char ihdm){
    const input_mode_t *best = NULL;
    uint32_t best_score = UINT32_MAX;

    uint32_t line_multiplier = 1;
    if(ihdm){
        line_multiplier = 16;
    }

    for (uint8_t i = 0; i < sizeof(input_modes) / sizeof(input_modes[0]); i++) {

        const input_mode_t *m = &input_modes[i];

        uint32_t pixel_khz = m->pixel_clock / 1000UL;

        uint32_t expected_hsprd = (XTAL_KHZ * m->htotal + pixel_khz / 2) / pixel_khz;

        expected_hsprd *= line_multiplier;

        uint32_t dh = diff32(hsprd, expected_hsprd);
        uint32_t dv = diff32(vtotal, m->vtotal);

        if (dh * 100 > expected_hsprd * 3){
            continue;
        }

        if (dv > 2){
            continue;
        }

        uint32_t score = (dh * 10000 / expected_hsprd) + (dv * 100);

        if (score < best_score) {
            best_score = score;
            best = m;
        }
    }

    return best;
}

#define SYNC_NO_HSYNC  ONEBIT(2) // HSPRD overflow (0x1FFF) or < 10
#define SYNC_NO_VSYNC  ONEBIT(3) // VTOTAL overflow (0x7FF) or < 200
#define SYNC_INVALID   0x0C
#define SYNC_POL_MASK  0x03 // STATUS2 IHSP/IVSP
uint8_t sig_state;
uint8_t check_input_sync(void){
    uint8_t  st = 0;
    uint8_t s2;
    uint16_t hs, vt, vt2;

    SWITCH_DIP_BK();
 
    hs = reg_read16(DIP_HSPRD) & 0x1FFF;
    if (hs == 0x1FFF || hs < 0x000A) st |= SYNC_NO_HSYNC;
 
    vt = reg_read16(DIP_VTOTAL) & 0x07FF;
    if (vt == 0x07FF || vt < 0x00C8) st |= SYNC_NO_VSYNC;
 
    s2 = reg_read(DIP_STATUS2);
    st |= s2 & SYNC_POL_MASK;
    
    /*
    if (input_src == 2) { // dvi (not used)
        if (reg_read(DIP_INTCTROL) & DIP_INTCTROL_DCMD_FLAG){
            return st | SYNC_INVALID;
        }
        if ((reg_read(DIP_STATUS2) & (DIP_STATUS2_HSACT_FLAG | DIP_STATUS2_VSACT_FLAG)) == (DIP_STATUS2_HSACT_FLAG | DIP_STATUS2_VSACT_FLAG)){
            return st; // sync available
        }
        return st | SYNC_INVALID;
    }
 
    if ((sig_state & SYNC_INVALID) == 0){
        // previously good: nothing to verify     
        return st;
    }
    if (st & SYNC_INVALID){
        // still bad
        return st;
    }
    */
 
    // signal came back after being invalid: verify it is stable for two 20 ms windows
    if ((s2 & DIP_STATUS2_INTM_FLAG)) { 
        // port reset
        reg_write(DIP_SWRST, DIP_SWRST_GPR);
        wait_int0(1);
        reg_write(DIP_SWRST, 0);
    }
    wait_int0(20);
    if (EVENT_FLAGS & EVENT_INT0_FLAG){
        // INT0 fired
        return st;
    }
 
    s2 &= reg_read(DIP_STATUS2);
    if (((st ^ s2) & SYNC_POL_MASK) != 0){
        // polarity changed
        return st | SYNC_INVALID;
    }
    if ((s2 & (DIP_STATUS2_SOGD_FLAG | DIP_STATUS2_CSD_FLAG)) == 0){
        // neither composite sync nor SOG
        return st;
    }
 
    wait_int0(20);
    if (EVENT_FLAGS & EVENT_INT0_FLAG){
        // INT0 fired
        return st;
    }
 
    s2  = reg_read(DIP_STATUS2);
    vt2 = reg_read16(DIP_VTOTAL);
    if (diff16(vt2, vt) > 2){
        // VTOTAL moved by more than 2 lines
        return st | SYNC_INVALID;
    }
 
    if ((s2 & (DIP_STATUS2_INTM_FLAG | DIP_STATUS2_SOGD_FLAG)) == (DIP_STATUS2_INTM_FLAG | DIP_STATUS2_SOGD_FLAG)){
        // SOG together with interlace is not allowed
        return st | SYNC_INVALID;
    }

    return st;
}

uint16_t ref_hs, ref_vt;
uint8_t ihdm;

uint8_t sync_changed(void){
    uint8_t  st = check_input_sync();
    uint16_t hs, vt;
 
    if(st & SYNC_INVALID){
        sig_state = (sig_state & 0xF0) | st;
        return 1;
    }

    if((st & 3) != (sig_state & 3)) {
        sig_state = (sig_state & 0xF0) | st;
        return 1;
    }

    sig_state = (sig_state & 0xF0) | st;
 
    uint16_t raw_hs = reg_read16(DIP_HSPRD);
    hs = raw_hs & 0x1FFF;
    if(EVENT_042D == 0) {
        ref_hs = hs;
        ihdm = (raw_hs >> 8) & ONEBIT(7);
    }

    if(diff16(hs, ref_hs) > 10){
        // H period moved
        return 1;
    }
 
    vt = reg_read16(DIP_VTOTAL) & 0x07FF;
    if (EVENT_042D == 0) {
        ref_vt = vt;
    }

    if (diff16(vt, ref_vt) > 6){
        // V total moved
        return 1;
    }
 
    // analog stable
    return 0;
}

void panel_on(void){
    wait_int0(100);
    P10 = 0;
    delay_ms(14);
    reg_write(DIP_OCTRL3, DIP_OCTRL3_CKSEL_LVDS_OUTPUT);
    reg_write(DIP_TRISTATE, 0);
    reg_write(DIP_OCTRL2, reg_read(DIP_OCTRL2) | DIP_OCTRL2_BLSK);
    delay_ms(100);
    reg_write(DIP_OCTRL2, reg_read(DIP_OCTRL2) & ~DIP_OCTRL2_BLSK);
    return;
}

void panel_off(void){
    reg_write(DIP_OCTRL2, reg_read(DIP_OCTRL2) & ~DIP_OCTRL2_BLSK);
    delay_ms(100);
    reg_write(DIP_OCTRL2, reg_read(DIP_OCTRL2) | DIP_OCTRL2_BLSK);
    return;
}

void adc_set_plldiv(uint16_t div)
{
    SWITCH_ADC_BK();

    uint8_t old = reg_read(ADC_PLLDIVL);
    reg_write(ADC_PLLDIVM, (uint8_t)(div >> 4));
    reg_write(ADC_PLLDIVL, (old & 0x0F) | ((div & 0x0F) << 4));

    SWITCH_DIP_BK();
}

static uint32_t calculate_ratio(uint16_t input, uint16_t output, uint8_t fractional_bits){
    if (input <= 1 || output <= 1){
        return 0;
    }

    uint32_t numerator = (uint32_t)(input - 1) << fractional_bits;

    return (numerator + (output - 1) / 2) / (output - 1);
}

void set_horizontal_downscale(uint16_t input_width, uint16_t output_width)
{
    SWITCH_DIP_BK();

    if(input_width <= output_width){
        reg_write(DIP_RDCRH_H, 0);
        return;
    }

    uint32_t ratio = calculate_ratio(input_width, output_width, 19);

    reg_write(DIP_RDCRH_L, (uint8_t)ratio);
    reg_write(DIP_RDCRH_M, (uint8_t)(ratio >> 8));
    reg_write(DIP_RDCRH_H, DIP_RDCRH_H_RDCENH_FLAG | ((ratio >> 16) & 0x7F));
}

void set_vertical_downscale(uint16_t input_height, uint16_t output_height)
{
    SWITCH_DIP_BK();

    if(input_height <= output_height){
        reg_write(DIP_RCRV_H, 0);
        return;
    }

    uint32_t ratio = calculate_ratio(input_height, output_height, 20);

    reg_write(DIP_RCRV_L, (uint8_t)ratio);
    reg_write(DIP_RCRV_M, (uint8_t)(ratio >> 8));

    // RCENV = 1, VFMD = 0 (N-1/M-1)
    reg_write(DIP_RCRV_H, DIP_RCRV_H_RDCENV_FLAG | ((ratio >> 16) & 0x3F));
}

void adc_signal_init(void){
    const input_mode_t* mode = detect_input_mode(ref_hs, ref_vt, ihdm);
    
    if(mode == NULL){
        return; // mode not found
    }

    adc_set_plldiv(mode->htotal - 3);
    set_horizontal_downscale(mode->width, 1400);
    set_vertical_downscale(mode->height, 900);

    uint8_t status = reg_read(DIP_STATUS2);
    uint8_t gctrl;

    SWITCH_ADC_BK();

    gctrl = reg_read(ADC_GCTRL);

    gctrl &= ~(ADC_GCTRL_HSP_FLAG | ADC_GCTRL_ECLK_FLAG);
    if (status & DIP_STATUS2_IHSP_FLAG){
        // HSYNC active high
        gctrl |= ADC_GCTRL_HSP_FLAG;
    }

    reg_write(ADC_GCTRL, gctrl);

    SWITCH_DIP_BK();
}

void main(void)
{
    REGBK = 0x00; // use bank0 DIP (digital image processor)
    // REGBK = 0x01; // use bank1 ADC (analog digital converter)
    // REGBK = 0x02; // use bank2 TCON (timer control register)
    // REGBK = 0x03; // use bank3 MWE (??? i have no idea what that short name means but this bank controls some sort of window?)
    
    // init
    boot_init();
    software_reset_external_devices();
    do_something_in_MCU();
    wait_int0(200);
    init_external_devices();

    green_led(true);
    delay_ms(500);
    green_led(false);

    green_led_blinking(false);
    orange_led_blinking(true);
    green_led(false);
    orange_led(false);

    uint8_t last_signal_status = 0;
    while (true){
        // main loop
        
        if(sync_changed()){
            if(sig_state & (SYNC_INVALID | SYNC_NO_VSYNC | SYNC_NO_HSYNC)){
                // no signal
                if(last_signal_status != false){
                    green_led(false);
                    orange_led_blinking(true);
                    panel_off();
                    reg_write(DIP_ISELECT, reg_read(DIP_ISELECT) | DIP_ISELECT_NIS_FLAG); // set No Input Signal flag
                    last_signal_status = false;
                }
            }else{
                // signal!
                if(last_signal_status == false){
                    orange_led_blinking(false);
                    green_led(true);
                    adc_signal_init();
                    panel_on();
                    reg_write(DIP_ISELECT, reg_read(DIP_ISELECT) & ~DIP_ISELECT_NIS_FLAG); // clear No Input Signal flag
                    last_signal_status = true;
                }
            }
        }

        led_blinking_routine(); // some weird trick for making a blinking led
    }
}