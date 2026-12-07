/*
 * Smart pass-through and override controller for an analog stove dial.
 * Reads physical 10k potentiometer, buffers to analog output, and
 * communicates with a 3.3V master device via 9600 baud UART.
 *
 * Microcontroller: PIC16F17114, Compiler: XC8
 *
 * xc8-cc.exe -mcpu=16F17114 -mdfp=Microchip.PIC16F1xxxx_DFP.1.30.457\xc8 \
 *   -O2 firmware.c -o firmware.hex
 */

#include <stdbool.h>
#include <stdint.h>
#include <xc.h>

// Clock Source: Internal Oscillator
#pragma config FEXTOSC = OFF          // Disable external oscillator
#pragma config RSTOSC = LFINTOSC      // Use internal 31kHz oscillator
#pragma config CLKOUTEN = OFF         // Disable clock out

// Watchdog Timer: Enabled
#pragma config WDTE = ON         // Enable watchdog timer
#pragma config WDTCPS = WDTCPS_7 // Set WDT divider ratio to 1:4096 (128ms nominal)
#pragma config WDTCWS = WDTCWS_7 // Set WDT window to always open

// Power-up and Code Protect
#pragma config PWRTS = PWRT_OFF // Disable power-up timer
#pragma config MCLRE = EXTMCLR  // MCLR pin is master clear
#pragma config CP = OFF         // Disable code memory protection
#pragma config LVP = ON         // Enable low voltage programming
#pragma config BOREN = ON       // Enable Brown-out Reset for hardware safety
#pragma config BORV = LO        // 1.9V brown-out threshold
#pragma config LPBOREN = OFF    // Disable low-power BOR
#pragma config DACAUTOEN = OFF  // Manual DAC buffer range selection

#define _XTAL_FREQ 31000 // 31 kHz CPU Clock

// Constants
#define SOFTWARE_WDT_MAX_TICKS 200 // 2 seconds / 10ms loops
#define PASSTHROUGH_BYTE 0x00
#define OFF_THRESHOLD 5
#define MIN_OVERRIDE_VAL 25
#define WAKEUP_THRESHOLD 222

#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#define MAX(a, b) (((a) > (b)) ? (a) : (b))

// Persistent System State
static uint8_t rx_byte =
    PASSTHROUGH_BYTE;           // Latest valid command byte from Master
static uint8_t current_adc = 0; // Most recent processed analog sample
static uint8_t sw_watchdog = 0; // Interval tracker since last Master packet
static bool error_latched = false;
static bool por_hold = false;

uint8_t calculate_parity(uint8_t val) {
  val ^= val >> 4;
  val ^= val >> 2;
  val ^= val >> 1;
  return val & 1;
}

bool check_uart_polled(void) {
  if (RC1STAbits.OERR) {
    RC1STAbits.CREN = 0;
    RC1STAbits.CREN = 1;
  }
  if (!PIR4bits.RC1IF) {
    return false;
  }
  bool err_frame = RC1STAbits.FERR;
  uint8_t p_rx = RC1STAbits.RX9D;
  uint8_t temp_byte = RC1REG;
  if (err_frame || p_rx != calculate_parity(temp_byte)) {
    return false;
  }
  if (por_hold || error_latched) {
    return true;
  }
  if (temp_byte == PASSTHROUGH_BYTE && rx_byte != PASSTHROUGH_BYTE &&
      current_adc >= OFF_THRESHOLD) {
    error_latched = true;
    return true;
  }
  rx_byte = temp_byte;
  sw_watchdog = 0;
  return true;
}

void send_telemetry(void) {
  while (!PIR4bits.TX1IF)
    ;
  TX1STAbits.TX9D = calculate_parity(current_adc);
  TX1REG = current_adc;
}

void update_actuator(uint8_t output_val) {
  // TODO: adjust output_val based on ref range.
  DAC1DATL = output_val;
  DAC1CONbits.OE0 = output_val >= OFF_THRESHOLD;
  DAC1CONbits.REFRNG = output_val >= 128;
}

uint8_t get_target_val(void) {
  if (por_hold) {
    return 0;
  }
  if (error_latched) {
    return OFF_THRESHOLD;
  }
  if (rx_byte == PASSTHROUGH_BYTE) {
    return current_adc;
  }
  if (sw_watchdog >= SOFTWARE_WDT_MAX_TICKS) {
    return OFF_THRESHOLD;
  }
  return MAX(rx_byte, MIN_OVERRIDE_VAL);
}

void init_hardware(void) {
  // 1. Pin Configuration
  ANSELAbits = (ANSELAbits_t){.ANSELA0 = 1, .ANSELA4 = 1};
  LATAbits = (LATAbits_t){.LATA2 = 1, .LATA5 = 1};
  WPUA = 0x00;
  TRISAbits =
      (TRISAbits_t){.TRISA0 = 1, .TRISA1 = 1, .TRISA4 = 1, .TRISA5 = 1};
  ODCONA = 0x00;
  INLVLAbits = (INLVLAbits_t){.INLVLA3 = 1}; // MCLR (RA3) ST, RX (RA1) and others TTL

  RX1PPS = 0x01;
  RA2PPS = 0x13;
  RA1PPS = 0x00;
  RA0PPS = 0x00;

  // 2. Peripheral Engine Enables
  ADCON0bits = (ADCON0bits_t){.CS = 1, .FM = 0b01}; // Sets ON=0
  ADPCHbits = (ADPCHbits_t){.PCH2 = 1};             // Channel Select RA4
  DAC1CONbits = (DAC1CONbits_t){.EN = 1, .PSS = 0b00};

  // 3. 7750 Baud Generator Configuration (Max speed at 31 kHz LFINTOSC)
  BAUD1CONbits = (BAUD1CONbits_t){.BRG16 = 1};
  TX1STAbits = (TX1STAbits_t){.TXEN = 1, .BRGH = 1, .TX9 = 1};
  RC1STAbits = (RC1STAbits_t){.SPEN = 1, .CREN = 1, .RX9 = 1};
  SP1BRGL = 0;
  SP1BRGH = 0;

  // 4. Disable all interrupts (polling only, no sleep)
  INTCON = 0x00;
  PIE4 = 0x00;

  // 5. Peripheral Module Disable (PMD) to shut down all unused modules
  PMD0bits = (PMD0bits_t){.TMR0MD = 1,
                          .CLKRMD = 1,
                          .IOCMD = 1,
                          .ACTMD = 1,
                          .SCANMD = 1,
                          .CRCMD = 1};
  PMD1bits = (PMD1bits_t){.TMR1MD = 1,
                          .TMR2MD = 1,
                          .TMR3MD = 1,
                          .TMR4MD = 1,
                          .CCP1MD = 1,
                          .CCP2MD = 1,
                          .PWM1MD = 1};
  PMD2bits = (PMD2bits_t){.CLC1MD = 1,
                          .CLC2MD = 1,
                          .CLC3MD = 1,
                          .CWG1MD = 1,
                          .PWM2MD = 1,
                          .NCO1MD = 1};
  PMD3bits = (PMD3bits_t){.CLC4MD = 1,
                          .UART2MD = 1,
                          .MSSP1MD = 1,
                          .MSSP2MD = 1,
                          .CM1MD = 1,
                          .CM2MD = 1,
                          .FVRMD = 1};
  PMD4bits = (PMD4bits_t){.DAC2MD = 1, .OPA1MD = 1, .ZCDMD = 1};
}

uint8_t read_adc(void) {
  ADCON0bits.ON = 1;
  TRISAbits.TRISA5 = 0;
  __delay_us(50); // Settle rails

  ADCON0bits.GO = 1;
  volatile uint16_t adc_timeout = 1000;
  while (ADCON0bits.GO && --adc_timeout > 0)
    ;

  uint8_t res = (adc_timeout > 0) ? (uint8_t)(ADRES >> 4) : 0;

  TRISAbits.TRISA5 = 1;
  ADCON0bits.ON = 0; // Return to zero-draw state
  return res;
}

int main(void) {
  CLRWDT();
  init_hardware();

  // Hold the output off after a power-on reset until the dial is seen at Off.
  // nPOR stays cleared until then, so a WDT or BOR reset during the hold
  // (e.g. while the hob's supply is still ramping) keeps holding.
  if (!PCON0bits.nPOR) {
    por_hold = true;
  }
  PCON0bits.nBOR = 1;

  uint8_t output_val = 0;
  uint8_t adc_counter = 0;

  while (1) {
    CLRWDT();

    // 1. Read ADC every 10th iteration.
    if (adc_counter == 0) {
      adc_counter = 10;
      current_adc = read_adc();
    }
    --adc_counter;

    // 2. Check UART for master commands
    bool msg_arrived = check_uart_polled();

    // Switch to passthrough if knob is in Off position.
    if (current_adc < OFF_THRESHOLD) {
      rx_byte = PASSTHROUGH_BYTE;
      error_latched = false;
      if (por_hold) {
        por_hold = false;
        PCON0bits.nPOR = 1;
      }
    }

    if (sw_watchdog >= SOFTWARE_WDT_MAX_TICKS &&
        rx_byte != PASSTHROUGH_BYTE) {
      error_latched = true;
    }

    // 3. Process dial / override logic
    uint8_t target_val = get_target_val();

    if (target_val > output_val) {
      output_val += MIN(target_val - output_val, 3);
    }
    if (target_val < output_val) {
      output_val -= MIN(output_val - target_val, 3);
    }

    // 4. Update DAC output
    update_actuator(output_val);

    // 5. Send telemetry if requested or boil trigger engaged
    if (msg_arrived || (!por_hold && current_adc > WAKEUP_THRESHOLD)) {
      send_telemetry();
    }

    if (sw_watchdog < SOFTWARE_WDT_MAX_TICKS) {
      sw_watchdog++;
    }
  }
  return 0;
}
