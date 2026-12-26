#ifndef APP_MORSE_H
#define APP_MORSE_H

#include <stdbool.h>
#include <stdint.h>

#define MORSE_TEXT_SIZE   48
#define MORSE_MAX_SECONDS 60

typedef struct {
	uint32_t Frequency;               // in 10 Hz; has to be the transmit frequency of the VFO in use
	uint8_t  Seconds;                 // time limit, 1 to MORSE_MAX_SECONDS
	uint8_t  Wpm;                     // 8 to 25
	uint8_t  Power;                   // OUTPUT_POWER_LOW, _MID or _HIGH
	uint8_t  Padding;
	char     Text[MORSE_TEXT_SIZE];   // ends with a zero
} MORSE_Request_t;

typedef enum {
	MORSE_DONE = 0,
	MORSE_REFUSED,      // the request itself: text, limits or frequency
	MORSE_NOT_ALLOWED,  // the radio does not transmit there or now
	MORSE_STOPPED,      // by a key or by any command on the cable
	MORSE_TIMEOUT       // the text did not fit the time limit
} MORSE_Result_t;

extern MORSE_Request_t gMorseRequest;
extern volatile bool   gMorseRequested;

// Transmits the requested text and returns when the transmitter is off again. The time on the air
// is bounded here and does not depend on the computer, the cable or an interrupt.
MORSE_Result_t MORSE_Transmit(uint16_t *pMilliseconds);

#endif
