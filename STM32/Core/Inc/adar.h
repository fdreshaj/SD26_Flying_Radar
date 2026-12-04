/**
 * @file    adar.h
 * @brief   SPI setup of the ADAR2004 (Rx, SPI2) and ADAR2001 (Tx, SPI3) sequencers.
 *
 * Sweep: LO in 6.5-10 GHz, x4 -> 26-40 GHz. Only the band-pass filter corner
 * changes during the ramp (datasheet Table 7 on both chips):
 *
 *   Multiplier state 1 = mode 1: high band active, BPF low   (26-32 GHz)
 *   Multiplier state 2 = mode 2: high band active, BPF high  (32-40 GHz)
 *   MULT_STATES = 1 -> two states in the loop, so the TIM8 MADV pulses
 *   alternate 1 -> 2 (at 32 GHz) -> 1 (at the flyback) -> ...
 *
 *   Rx (ADAR2004) state 1 = mode 1: all four channels on, fixed gain.
 *   Tx (ADAR2001) state 1 = mode 1: one PA active.
 *   RX_STATES = TX_STATES = 0 -> one state; RxADV/TxADV are pulsed once.
 *
 *   Mode 0 (state 0, reached by any RST pulse) is left as sleep on every block.
 *
 * Control latches are enabled, so a sequencer pulse loads the next state on
 * its rising edge and applies it on its falling edge.
 */
#ifndef ADAR_H
#define ADAR_H

#include "main.h"

/* ---- User settings ------------------------------------------------------ */

/* ADAR2004 per-channel gain code, 0..7 (about 2.9 dB per step, 7 = max). */
#define ADAR2004_RX_GAIN      7u

/* ADAR2001 PA used for transmit, 1..4. */
#define ADAR2001_TX_CHANNEL   1u

/* ---- Results ------------------------------------------------------------- */

typedef enum
{
  ADAR_OK = 0,
  ADAR_ERR_SPI,        /* HAL SPI call failed or timed out                     */
  ADAR_ERR_LINK,       /* scratch-pad write/read mismatch: wiring, cable, level
                          shifters, CS, or chip not powered                     */
  ADAR_ERR_VERIFY,     /* a configuration register did not read back as written */
  ADAR_ERR_STATE       /* sequencer not in the expected state after the pulses  */
} ADAR_Status;

typedef enum
{
  ADAR_RX_2004 = 0,
  ADAR_TX_2001 = 1
} ADAR_Chip;

/* Details of the last failure, for the debugger. */
typedef struct
{
  ADAR_Chip chip;
  uint16_t  addr;
  uint8_t   wrote;
  uint8_t   read;
} ADAR_Fault;

extern ADAR_Fault adar_last_fault;

/* Soft-reset both chips, check the SPI link, program modes, states and
 * sequencer setup, and verify every register by reading it back.
 * Call after MX_SPI2_Init/MX_SPI3_Init and before the RST/ADV pulses. */
ADAR_Status ADAR_Init(void);

/* Check over SPI that, after RxRST/TxRST/MRST and one RxADV/TxADV pulse,
 * Rx and Tx sit in state 1 / mode 1 and both multipliers in state 0 / mode 0. */
ADAR_Status ADAR_CheckStartState(void);

/* Raw register access (16-bit address, ADI SPI: R/W bit + 15-bit address). */
ADAR_Status ADAR_Write(ADAR_Chip chip, uint16_t addr, uint8_t value);
ADAR_Status ADAR_Read(ADAR_Chip chip, uint16_t addr, uint8_t *value);

#endif /* ADAR_H */
