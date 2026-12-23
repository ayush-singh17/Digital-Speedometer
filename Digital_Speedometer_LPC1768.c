/*
 * Digital speedometer / stepper speed controller for LPC1768
 *
 * Peripherals and pins (as described in the project report):
 *   Stepper phases: P0.4-P0.7
 *   LCD data D4-D7: P0.23-P0.26, RS: P0.27, EN: P0.28
 *   4x4 keypad rows: P0.15-P0.18, columns: P0.19-P0.22
 *   Warning LEDs: P1.23-P1.26 and P2.10-P2.13
 *
 * Key presets: 0 = stop, 1 = 2 RPM, 2 = 4 RPM,
 *              3 = 10 RPM, 4 = 14 RPM.
 *
 * This project displays the commanded speed of the stepper motor; it does not
 * measure an independent shaft speed. Use a suitable motor driver between the
 * LPC1768 GPIO pins and the motor. Do not connect motor coils directly to GPIO.
 *
 * Build with the LPC17xx CMSIS/device headers and startup code for LPC1768.
 */

#include <LPC17xx.h>
#include <stdint.h>
#include <stdio.h>

#define MOTOR_MASK       (0x0Fu << 4)
#define LCD_DATA_MASK    (0x0Fu << 23)
#define LCD_RS           (1u << 27)
#define LCD_EN           (1u << 28)
#define LCD_CONTROL_MASK (LCD_RS | LCD_EN)
#define LED1_MASK        (0x0Fu << 23)
#define LED2_MASK        (0x0Fu << 10)
#define KEYPAD_ROWS      (0x0Fu << 15)
#define KEYPAD_COLS      (0x0Fu << 19)

/* Report calibration values, in microseconds per motor step. */
static const uint32_t rpm_step_delay_us[5] = {
    0u, 14650u, 7300u, 2900u, 2085u
};
static const uint8_t rpm_preset[5] = { 0u, 2u, 4u, 10u, 14u };

static const uint8_t step_sequence[4] = { 0x01u, 0x02u, 0x04u, 0x08u };
static volatile uint8_t step_index;
static volatile uint8_t current_rpm;
static volatile uint32_t current_step_delay_us;

static void delay_us(uint32_t us)
{
    uint32_t start = LPC_TIM1->TC;
    while ((uint32_t)(LPC_TIM1->TC - start) < us) {
        /* Timer1 free-runs at 1 MHz. */
    }
}

static void delay_ms(uint32_t ms)
{
    while (ms-- != 0u) {
        delay_us(1000u);
    }
}

static void timer1_init(void)
{
    LPC_SC->PCONP |= (1u << 2);             /* Power Timer1. */
    LPC_SC->PCLKSEL0 &= ~(3u << 4);
    LPC_SC->PCLKSEL0 |=  (1u << 4);         /* Timer1 clock = CCLK. */
    LPC_TIM1->TCR = 0x02u;
    LPC_TIM1->PR = (SystemCoreClock / 1000000u) - 1u;
    LPC_TIM1->TC = 0u;
    LPC_TIM1->TCR = 0x01u;
}

static void lcd_pulse_enable(void)
{
    LPC_GPIO0->FIOSET = LCD_EN;
    delay_us(2u);
    LPC_GPIO0->FIOCLR = LCD_EN;
    delay_us(50u);
}

static void lcd_write_nibble(uint8_t nibble)
{
    LPC_GPIO0->FIOCLR = LCD_DATA_MASK;
    LPC_GPIO0->FIOSET = ((uint32_t)(nibble & 0x0Fu) << 23);
    lcd_pulse_enable();
}

static void lcd_write_byte(uint8_t value, uint8_t is_data)
{
    if (is_data != 0u) {
        LPC_GPIO0->FIOSET = LCD_RS;
    } else {
        LPC_GPIO0->FIOCLR = LCD_RS;
    }

    lcd_write_nibble((uint8_t)(value >> 4));
    lcd_write_nibble(value);
    delay_us(50u);
}

static void lcd_command(uint8_t command)
{
    lcd_write_byte(command, 0u);
    if (command == 0x01u || command == 0x02u) {
        delay_ms(2u);
    }
}

static void lcd_data(uint8_t data)
{
    lcd_write_byte(data, 1u);
}

static void lcd_init(void)
{
    delay_ms(40u);
    LPC_GPIO0->FIOCLR = LCD_CONTROL_MASK | LCD_DATA_MASK;

    /* Standard HD44780 4-bit initialization sequence. */
    lcd_write_nibble(0x03u);
    delay_ms(5u);
    lcd_write_nibble(0x03u);
    delay_us(150u);
    lcd_write_nibble(0x03u);
    lcd_write_nibble(0x02u);

    lcd_command(0x28u); /* 4-bit, 2-line, 5x8 font. */
    lcd_command(0x0Cu); /* Display on, cursor off. */
    lcd_command(0x06u); /* Increment cursor. */
    lcd_command(0x01u); /* Clear display. */
}

static void lcd_set_cursor(uint8_t row, uint8_t column)
{
    uint8_t address = (row == 0u) ? 0x00u : 0x40u;
    lcd_command((uint8_t)(0x80u | (address + column)));
}

static void lcd_display_rpm(uint8_t rpm)
{
    char line[17];
    unsigned column;

    lcd_set_cursor(0u, 0u);
    for (column = 0u; column < 16u; ++column) {
        lcd_data((uint8_t)"Motor Speed:    "[column]);
    }

    (void)snprintf(line, sizeof line, "RPM: %u", (unsigned)rpm);
    lcd_set_cursor(1u, 0u);
    for (column = 0u; column < 16u; ++column) {
        lcd_data((uint8_t)(line[column] != '\0' ? line[column] : ' '));
    }
}

static void gpio_function_init(void)
{
    /* Select GPIO for P0.4-P0.28 used by the motor, keypad and LCD. */
    LPC_PINCON->PINSEL0 &= ~((3u << 8) | (3u << 10) | (3u << 12) |
                             (3u << 14) | (3u << 30));
    LPC_PINCON->PINSEL1 &= ~0x03FFFFFFu; /* P0.16-P0.28. */
    LPC_PINCON->PINSEL3 &= ~((3u << 14) | (3u << 16) |
                             (3u << 18) | (3u << 20)); /* P1.23-26. */
    LPC_PINCON->PINSEL4 &= ~((3u << 20) | (3u << 22) |
                             (3u << 24) | (3u << 26)); /* P2.10-13. */

    /* Default pull-up mode on keypad columns (00 in PINMODE). */
    LPC_PINCON->PINMODE0 &= ~(3u << 30);
    LPC_PINCON->PINMODE1 &= ~0x0000FFFFu;

    LPC_GPIO0->FIODIR |= MOTOR_MASK | LCD_DATA_MASK | LCD_CONTROL_MASK |
                         KEYPAD_ROWS;
    LPC_GPIO0->FIODIR &= ~KEYPAD_COLS;
    LPC_GPIO0->FIOSET = KEYPAD_ROWS;

    LPC_GPIO1->FIODIR |= LED1_MASK;
    LPC_GPIO2->FIODIR |= LED2_MASK;
    LPC_GPIO1->FIOCLR = LED1_MASK;
    LPC_GPIO2->FIOCLR = LED2_MASK;
    LPC_GPIO0->FIOCLR = MOTOR_MASK;
}

static char keypad_read_once(void)
{
    static const char keymap[4][4] = {
        { '1', '2', '3', 'A' },
        { '4', '5', '6', 'B' },
        { '7', '8', '9', 'C' },
        { '*', '0', '#', 'D' }
    };
    uint8_t row;
    uint8_t column;

    for (row = 0u; row < 4u; ++row) {
        LPC_GPIO0->FIOSET = KEYPAD_ROWS;
        LPC_GPIO0->FIOCLR = (1u << (15u + row));
        delay_us(5u);

        for (column = 0u; column < 4u; ++column) {
            if ((LPC_GPIO0->FIOPIN & (1u << (19u + column))) == 0u) {
                LPC_GPIO0->FIOSET = KEYPAD_ROWS;
                return keymap[row][column];
            }
        }
    }

    LPC_GPIO0->FIOSET = KEYPAD_ROWS;
    return '\0';
}

static char keypad_get_key(void)
{
    char key = keypad_read_once();
    if (key == '\0') {
        return '\0';
    }

    delay_ms(20u); /* Debounce. */
    if (keypad_read_once() != key) {
        return '\0';
    }

    while (keypad_read_once() != '\0') {
        delay_ms(10u); /* One action per press. */
    }
    return key;
}

static void timer0_stop_motor(void)
{
    NVIC_DisableIRQ(TIMER0_IRQn);
    LPC_TIM0->TCR = 0x02u;
    LPC_TIM0->IR = 0xFFu;
    LPC_GPIO0->FIOCLR = MOTOR_MASK;
}

static void timer0_start_motor(uint32_t step_delay_us)
{
    if (step_delay_us == 0u) {
        timer0_stop_motor();
        return;
    }

    LPC_SC->PCONP |= (1u << 1);             /* Power Timer0. */
    LPC_SC->PCLKSEL0 &= ~(3u << 2);
    LPC_SC->PCLKSEL0 |=  (1u << 2);         /* Timer0 clock = CCLK. */

    NVIC_DisableIRQ(TIMER0_IRQn);
    LPC_TIM0->TCR = 0x02u;
    LPC_TIM0->PR = (SystemCoreClock / 1000000u) - 1u;
    LPC_TIM0->TC = 0u;
    LPC_TIM0->MR0 = step_delay_us - 1u;
    LPC_TIM0->MCR = 0x03u;                  /* Interrupt and reset on MR0. */
    LPC_TIM0->IR = 0xFFu;
    NVIC_ClearPendingIRQ(TIMER0_IRQn);
    NVIC_SetPriority(TIMER0_IRQn, 5u);
    NVIC_EnableIRQ(TIMER0_IRQn);
    LPC_TIM0->TCR = 0x01u;
}

void TIMER0_IRQHandler(void)
{
    if ((LPC_TIM0->IR & 0x01u) != 0u) {
        LPC_TIM0->IR = 0x01u;
        LPC_GPIO0->FIOCLR = MOTOR_MASK;
        LPC_GPIO0->FIOSET = ((uint32_t)step_sequence[step_index] << 4);
        step_index = (uint8_t)((step_index + 1u) & 0x03u);
    }
}

static void update_speed_from_key(char key)
{
    if (key >= '0' && key <= '4') {
        uint8_t index = (uint8_t)(key - '0');
        current_rpm = rpm_preset[index];
        current_step_delay_us = rpm_step_delay_us[index];
    }
}

int main(void)
{
    char key;
    uint8_t displayed_rpm = 0xFFu;

    SystemInit();
    SystemCoreClockUpdate();
    gpio_function_init();
    timer1_init();
    lcd_init();
    lcd_display_rpm(current_rpm);

    for (;;) {
        key = keypad_get_key();
        if (key != '\0') {
            update_speed_from_key(key);
        }

        if (displayed_rpm != current_rpm) {
            displayed_rpm = current_rpm;
            lcd_display_rpm(displayed_rpm);

            if (current_rpm >= 10u) {
                LPC_GPIO1->FIOSET = LED1_MASK;
                LPC_GPIO2->FIOSET = LED2_MASK;
            } else {
                LPC_GPIO1->FIOCLR = LED1_MASK;
                LPC_GPIO2->FIOCLR = LED2_MASK;
            }

            if (current_rpm == 0u) {
                timer0_stop_motor();
            } else {
                timer0_start_motor(current_step_delay_us);
            }
        }
    }
}
