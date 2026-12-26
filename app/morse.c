// Timed Morse transmission, asked for over the programming cable.
//
// Commands on the cable are handled with interrupts off, so the command only leaves a request and
// the main loop carries it out. All waiting is counted in steps of 10 ms: after the time limit, a
// key press or any other command, the transmitter is turned off.

#include "app/app.h"
#include "app/chFrScanner.h"
#include "app/morse.h"
#include "app/uart.h"
#include "bsp/dp32g030/gpio.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/keyboard.h"
#include "driver/system.h"
#include "functions.h"
#include "misc.h"
#include "radio.h"
#include "settings.h"
#include "ui/ui.h"

MORSE_Request_t gMorseRequest;
volatile bool   gMorseRequested;

#define TONE_HZ      700u
#define STEP_MS      10u

// One byte for each sign, read from the top: a leading 1, then 0 for a dot and 1 for a dash.
static const uint8_t Letters[26] = {
	0x05, 0x18, 0x1A, 0x0C, 0x02, 0x12, 0x0E, 0x10, 0x04, 0x17, 0x0D, 0x14, 0x07,
	0x06, 0x0F, 0x16, 0x1D, 0x0A, 0x08, 0x03, 0x09, 0x11, 0x0B, 0x19, 0x1B, 0x1C };
static const uint8_t Digits[10] = {
	0x3F, 0x2F, 0x27, 0x23, 0x21, 0x20, 0x30, 0x38, 0x3C, 0x3E };

static uint16_t       Used;
static uint16_t       Limit;
static MORSE_Result_t Result;

static uint8_t Sign(char c)
{
	if (c >= 'A' && c <= 'Z') return Letters[c - 'A'];
	if (c >= '0' && c <= '9') return Digits[c - '0'];
	if (c == '/') return 0x32;
	if (c == '?') return 0x4C;
	if (c == '.') return 0x55;
	if (c == '=') return 0x31;
	return 0;
}

static bool TextIsGood(void)
{
	bool any = false;
	for (unsigned int i = 0; i < MORSE_TEXT_SIZE; i++) {
		const char c = gMorseRequest.Text[i];
		if (c == 0)
			return any;
		if (Sign(c))
			any = true;
		else if (c != ' ')
			return false;
	}
	return false;   // no end within the field
}

// Waits; false when the transmission has to end.
static bool Wait(uint16_t ms)
{
	while (ms > 0) {
		if (Used >= Limit) {
			Result = MORSE_TIMEOUT;
			return false;
		}
		if (KEYBOARD_Poll() != KEY_INVALID || !GPIO_CheckBit(&GPIOC->DATA, GPIOC_PIN_PTT) || UART_IsCommandAvailable()) {
			Result = MORSE_STOPPED;
			return false;
		}
		const uint16_t step = ms < STEP_MS ? ms : STEP_MS;
		SYSTEM_DelayMs(step);
		Used += step;
		ms   -= step;
	}
	return true;
}

static bool SendSign(uint8_t sign, uint16_t dot)
{
	uint8_t mask = 0x80;
	while (!(sign & mask))
		mask >>= 1;
	while (mask >>= 1) {
		BK4819_ExitTxMute();
		const bool more = Wait((sign & mask) ? 3 * dot : dot);
		BK4819_EnterTxMute();
		if (!more || !Wait(dot))
			return false;
	}
	return Wait(2 * dot);   // three dots between letters
}

MORSE_Result_t MORSE_Transmit(uint16_t *pMilliseconds)
{
	gMorseRequested = false;
	*pMilliseconds  = 0;
	Used            = 0;

	if (gMorseRequest.Seconds < 1 || gMorseRequest.Seconds > MORSE_MAX_SECONDS ||
	    gMorseRequest.Wpm < 8 || gMorseRequest.Wpm > 25 ||
	    gMorseRequest.Power > OUTPUT_POWER_HIGH || !TextIsGood())
		return MORSE_REFUSED;

	if (gCurrentFunction == FUNCTION_TRANSMIT || gScanStateDir != SCAN_OFF)
		return MORSE_NOT_ALLOWED;

	// the choice that RADIO_PrepareTX() makes
	const bool  heard = gEeprom.DUAL_WATCH != DUAL_WATCH_OFF ? gRxVfoIsActive : gEeprom.CROSS_BAND_RX_TX == CROSS_BAND_OFF;
	VFO_Info_t *pVfo  = heard ? gRxVfo : gTxVfo;
	if (pVfo->pTX->Frequency != gMorseRequest.Frequency)
		return MORSE_REFUSED;

	const uint8_t Power = pVfo->OUTPUT_POWER;
	pVfo->OUTPUT_POWER  = gMorseRequest.Power;
	RADIO_ConfigureSquelchAndOutputPower(pVfo);

	gSerialConfigCountDown_500ms = 0;   // the greeting of the computer would forbid to transmit
	RADIO_PrepareTX();                  // checks frequency, battery and band lock

	Result = MORSE_NOT_ALLOWED;
	if (gCurrentFunction == FUNCTION_TRANSMIT) {
		const uint16_t dot = 1200u / gMorseRequest.Wpm;
		Limit  = gMorseRequest.Seconds * 1000u;
		Result = MORSE_DONE;

		BK4819_EnterTxMute();
		BK4819_WriteRegister(BK4819_REG_70, BK4819_REG_70_ENABLE_TONE1 | (66u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN));
		BK4819_WriteRegister(BK4819_REG_71, (TONE_HZ * 1353245u + (1u << 16)) >> 17);
		BK4819_SetAF(BK4819_AF_MUTE);
		BK4819_EnableTXLink();

		bool more = Wait(300);
		for (const char *p = gMorseRequest.Text; more && *p; p++)
			more = (*p == ' ') ? Wait(4 * dot) : SendSign(Sign(*p), dot);

		BK4819_EnterTxMute();
		BK4819_WriteRegister(BK4819_REG_70, 0);
		FUNCTION_Select(FUNCTION_FOREGROUND);
		*pMilliseconds = Used;
	}

	pVfo->OUTPUT_POWER = Power;
	RADIO_ConfigureSquelchAndOutputPower(pVfo);
	RADIO_SetupRegisters(true);
	gRequestDisplayScreen = DISPLAY_MAIN;
	gUpdateStatus         = true;
	return Result;
}
