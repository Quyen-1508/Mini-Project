#define _XTAL_FREQ 16384000
#include <xc.h>
#include <pic.h>
#include <stdio.h>
#include <stdlib.h>

// BEGIN CONFIG
#pragma config FOSC = HS
#pragma config WDTE = OFF
#pragma config PWRTE = OFF
#pragma config BOREN = ON
#pragma config LVP = OFF
#pragma config CPD = OFF
#pragma config WRT = OFF
#pragma config CP = OFF
// END CONFIG

#define uchar unsigned char
#define uint unsigned int
#define LEDdir TRISC2
#define LED RC2
#define SWPORTdir TRISD
#define SWPORT PORTD
#define match RD5
#define enrol RD4
#define delet RD7
#define ok RD6
#define up RD5
#define down RD4
#define HIGH 1
#define LOW 0
#define PASS 0
#define ERROR 1
#define checkKey(id) id = up < down ? ++id : down < up ? --id : id;

// I2C LCD Definitions
#define I2C_WRITE 0
#define I2C_READ 1
#define LCD_I2C_ADDRESS 0x27 // 7-bit address (Change if different)

// PCF8574 pin mapping to LCD signals
#define LCD_BACKLIGHT 0x08
#define LCD_ENABLE 0x04
#define LCD_RW 0x02
#define LCD_RS 0x01

uchar buf[20];
uchar buf1[20];
volatile uint index = 0;
volatile int flag = 0;
uint msCount = 0;
uint g_timerflag = 1;
volatile uint count = 0;
uchar data[10];
uint id = 1;

enum
{
 CMD,
 DATA,
 SBIT_CREN = 4,
 SBIT_TXEN,
 SBIT_SPEN,
};

const char passPack[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x7, 0x13, 0x0, 0x0, 0x0, 0x0, 0x0, 0x1B};
const char f_detect[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x3, 0x1, 0x0, 0x5};
const char f_imz2ch1[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x4, 0x2, 0x1, 0x0, 0x8};
const char f_imz2ch2[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x4, 0x2, 0x2, 0x0, 0x9};
const char f_createModel[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x3, 0x5, 0x0, 0x9};
unsigned char f_storeModel[16] = {0xEF, 0x01,0xFF, 0xFF, 0xFF, 0xFF,0x01,0x00, 0x06,0x06,0x01,0x00, 0x00,0x00, 0x00};
const char f_search[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x8, 0x1B, 0x1, 0x0, 0x0, 0x0, 0xA3, 0x0, 0xC8};
char f_delete[] = {0xEF, 0x1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1, 0x0, 0x7, 0xC, 0x0, 0x0, 0x0, 0x1, 0x0, 0x15};

// I2C functions for PIC16F877A MSSP module

void I2C_Init(void)
{
    // Initialize MSSP module for I2C Master mode, 100 kHz assuming 16.384MHz XTAL
    SSPCON = 0b00101000;  // SSPEN = 1, I2C Master mode, clock = FOSC / (4 * (SSPADD+1))
    SSPCON2 = 0;
    SSPADD = ((_XTAL_FREQ / 100000) / 4) - 1; // 100kHz
    SSPSTAT = 0;
    TRISC3 = 1; // SCL as input
    TRISC4 = 1; // SDA as input
}

void I2C_Wait(void)
{
    while ((SSPCON2 & 0x1F) || (SSPSTAT & 0x04)); // Wait for SEN, RSEN, PEN, RCEN, ACKEN bits to be zero and for R/W bit
}

void I2C_Start(void)
{
    I2C_Wait();
    SEN = 1; // initiate start condition
}

void I2C_RepeatedStart(void)
{
    I2C_Wait();
    RSEN = 1; // initiate repeated start condition
}

void I2C_Stop(void)
{
    I2C_Wait();
    PEN = 1; // initiate stop condition
}

void I2C_Write(uchar data)
{
    I2C_Wait();
    SSPBUF = data;
    while(!BF);
    I2C_Wait(); // wait until write complete
}

uchar I2C_Read(uchar ack)
{
    uchar received;
    I2C_Wait();
    RCEN = 1; // Enable receive
    I2C_Wait();
    while(!BF);
    received = SSPBUF;
    I2C_Wait();
    if (ack)
        ACKDT = 0;
    else
        ACKDT = 1;
    ACKEN = 1; // send ack/nack
    return received;
}

// I2C LCD Helper Functions

void LCD_I2C_Write4Bits(uchar nibble)
{
    I2C_Start();
    I2C_Write((LCD_I2C_ADDRESS << 1) | I2C_WRITE);
    // Send nibble with backlight and EN high
    I2C_Write(nibble | LCD_BACKLIGHT | LCD_ENABLE);
    __delay_us(1);
    // EN low
    I2C_Write(nibble | LCD_BACKLIGHT);
    I2C_Stop();
    __delay_us(50);
}

void lcdwrite(uchar ch, uchar rw)
{
    uchar highNib = (ch & 0xF0);       // High nibble
    uchar lowNib = (ch << 4) & 0xF0;   // Low nibble

    uchar rs_val = (rw == DATA) ? LCD_RS : 0;

    // Send high nibble
    LCD_I2C_Write4Bits(highNib | rs_val);
    __delay_ms(2); // Wait for the command to be processed

    // Send low nibble
    LCD_I2C_Write4Bits(lowNib | rs_val);
    __delay_ms(2); // Wait for the command to be processed
}

void lcdprint(char *str)
{
    while (*str)
        lcdwrite(*str++, DATA);
}

void lcdbegin(void)
{
    __delay_ms(50);
    // Initialization sequence
    // Per HD44780 datasheet recommended for 4-bit mode using I2C expander
    LCD_I2C_Write4Bits(0x30); // Wake up
    __delay_ms(5);
    LCD_I2C_Write4Bits(0x30);
    __delay_us(100);
    LCD_I2C_Write4Bits(0x30);
    __delay_us(100);
    LCD_I2C_Write4Bits(0x20); // Set 4-bit mode
    __delay_us(100);

    lcdwrite(0x28, CMD);   // Function set: 4-bit/2-line
    lcdwrite(0x0C, CMD);   // Display ON, Cursor OFF, Blink OFF
    lcdwrite(0x06, CMD);   // Entry mode set: Increment cursor
    lcdwrite(0x01, CMD);   // Clear display
    __delay_ms(2);
}

void lcdinst(void)
{
    lcdwrite(0x80, CMD);
    lcdprint("1-Match 2-Enroll");
    lcdwrite(0xC0, CMD);
    lcdprint("3-delete Finger");
    __delay_ms(10);
}

// Serial and fingerprint functions unchanged below

void serialbegin(uint baudrate)
{
    SPBRG = (_XTAL_FREQ / (64UL * baudrate)) - 1;
    TXSTAbits.SYNC = 0;
    RCSTAbits.SPEN = 1;
    TRISC7 = 1;
    TRISC6 = 0;
    RCSTAbits.CREN = 1;
    TXSTAbits.TXEN = 1;
    GIE = 1;
    INTCONbits.PEIE = 1;
    PIE1bits.RCIE = 1;
    PIE1bits.TXIE = 0;
    PIR1bits.RCIF = 0;
}

void serialwrite(char ch)
{
    while (!TXIF);
    TXREG = ch;
}

void serialprint(char *str)
{
    while (*str)
        serialwrite(*str++);
}

void __interrupt() SerialRxPinInterrupt(void)
{
    if ((PIR1bits.RCIF == 1) && (PIE1bits.RCIE == 1))
    {
        uchar ch = RCREG;
        buf[index++] = ch;
        if (index > 0)
            flag = 1;
        PIR1bits.RCIF = 0;
    }
}

void serialFlush(void)
{
    for (int i = 0; i < sizeof(buf); i++)
        buf[i] = 0;
}

int sendcmd2fp(char *pack, int len)
{
    uint res = ERROR;
    serialFlush();
    index = 0;
    __delay_ms(100);
    for (int i = 0; i < len; i++)
        serialwrite(pack[i]);
    __delay_ms(1000);
    if (flag == 1 && buf[0] == 0xEF && buf[1] == 0x01 && buf[6] == 0x07 && buf[9] == 0)
    {
        uint data_len = (buf[7] << 8) | buf[8];
        for (int i = 0; i < data_len - 2; i++)
            data[i] = buf[10 + i];
        res = PASS;
    }
    index = 0;
    flag = 0;
    return res;
}

uint getId(void)
{
    uint id = 0;
    lcdwrite(1, CMD);
    while (1)
    {
        lcdwrite(0x80, CMD);
        checkKey(id);
        sprintf(buf1, "Enter Id:%d  ", id);
        lcdprint(buf1);
        __delay_ms(200);
        if (ok == LOW)
            return id;
    }
}

void matchFinger(void)
{
    lcdwrite(1, CMD);
    lcdprint("Place Finger");
    lcdwrite(192, CMD);
    __delay_ms(2000);
    if (!sendcmd2fp((char *)f_detect, sizeof(f_detect)))
    {
        if (!sendcmd2fp((char *)f_imz2ch1, sizeof(f_imz2ch1)))
        {
            if (!sendcmd2fp((char *)f_search, sizeof(f_search)))
            {
                lcdwrite(1, CMD);
                lcdprint("Finger Found");
                uint fid = (data[0] << 8) | data[1];
                uint score = (data[2] << 8) | data[3];
                sprintf(buf1, "Id:%d Score:%d", fid, score);
                lcdwrite(192, CMD);
                lcdprint(buf1);
                LED = 1;
                __delay_ms(5000);
                LED = 0;
            }
            else
            {
                lcdwrite(1, CMD);
                lcdprint("Not Found");
            }
        }
    }
    else
    {
        lcdprint("No Finger");
    }
    __delay_ms(2000);
}

void enrolFinger(void)
{   uint16_t sum;
    lcdwrite(1, CMD);
    lcdprint("Enroll Finger");
    __delay_ms(2000);
    lcdwrite(1, CMD);
    lcdprint("Place Finger");
    lcdwrite(192, CMD);
    __delay_ms(1000);
    if (!sendcmd2fp((char *)f_detect, sizeof(f_detect)))
    {
        if (!sendcmd2fp((char *)f_imz2ch1, sizeof(f_imz2ch1)))
        {
            lcdprint("Finger Detected");
            __delay_ms(1000);
            lcdwrite(1, CMD);
            lcdprint("Place Finger");
            lcdwrite(192, CMD);
            lcdprint("    Again   ");
            __delay_ms(2000);
            if (!sendcmd2fp((char *)f_detect, sizeof(f_detect)))
            {
                if (!sendcmd2fp((char *)f_imz2ch2, sizeof(f_imz2ch2)))
                {
                    lcdwrite(1, CMD);
                    lcdprint("Finger Detected");
                    __delay_ms(1000);
                    if (!sendcmd2fp((char *)f_createModel, sizeof(f_createModel)))
                    {
                        id = getId();

                        f_storeModel[11] = (id >> 8) & 0xFF;
                        f_storeModel[12] = id & 0xFF;

                        // === Correct checksum calculation ===
                        sum = 0;
                        for (int i = 6; i <= 12; i++)  // from Packet Identifier to last param
                            sum += f_storeModel[i];

                        f_storeModel[13] = (sum >> 8) & 0xFF;
                        f_storeModel[14] = sum & 0xFF;
                        if (!sendcmd2fp(f_storeModel, sizeof(f_storeModel)))
                        {
                            lcdwrite(1, CMD);
                            lcdprint("Finger Stored");
                            sprintf(buf1, "Id:%d", id);
                            lcdwrite(192, CMD);
                            lcdprint(buf1);
                            __delay_ms(1000);
                        }
                        else
                        {
                            lcdwrite(1, CMD);
                            lcdprint("Finger Not Stored");
                        }
                    }
                    else lcdprint("Error");
                }
                else lcdprint("Error");
            }
            else lcdprint("No Finger");
        }
    }
    else lcdprint("No Finger");
    __delay_ms(2000);
}

void deleteFinger(void)
{
    id = getId();
    f_delete[10] = (id >> 8) & 0xFF;
    f_delete[11] = id & 0xFF;
    uint16_t sum = 0;
    for (int i = 6; i < 14; i++) sum += f_delete[i];
    f_delete[14] = (sum >> 8) & 0xFF;
    f_delete[15] = sum & 0xFF;
    if (!sendcmd2fp(f_delete, sizeof(f_delete)))
    {
        lcdwrite(1, CMD);
        sprintf(buf1, "Finger ID %d", id);
        lcdprint(buf1);
        lcdwrite(192, CMD);
        lcdprint("Deleted Success");
    }
    else
    {
        lcdwrite(1, CMD);
        lcdprint("Error");
    }
    __delay_ms(2000);
}

int main(void)
{
    void (*FP)();
    ADCON1 = 0b00000110;
    LEDdir = 0;
    SWPORTdir = 0xF0;
    SWPORT = 0x0F;
    serialbegin(57600);
    I2C_Init();
    lcdbegin();
    lcdprint("Fingerprint");
    lcdwrite(192, CMD);
    lcdprint("Doorlock");
    __delay_ms(2000);
    index = 0;
    while (sendcmd2fp((char *)passPack, sizeof(passPack)))
    {
        lcdwrite(1, CMD);
        lcdprint("FP Not Found");
        __delay_ms(2000);
        index = 0;
    }
    lcdwrite(1, CMD);
    lcdprint("FP Found");
    __delay_ms(1000);
    lcdinst();
       while (1) {
        if (match==0) {
            FP = matchFinger;
        } else if (enrol==0) {
            FP = enrolFinger;
        } else if (delet==0) {
            FP = deleteFinger;
        } else {
            FP = lcdinst;
        }
        FP();
    }

    return 0;
}
