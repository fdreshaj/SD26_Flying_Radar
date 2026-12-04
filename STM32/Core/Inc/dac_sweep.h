/**
 * @file    dac_sweep.h
 * @brief   VCO tuning sweep on DAC1_OUT1 (PA4), clocked by TIM3 TRGO at 100 kHz.
 *
 * One period = SWEEP_HOLD samples at the start code, then SWEEP_RAMP samples
 * rising linearly to the end code: 7 ms hold + 50 ms ramp = 57 ms.
 * Codes assume VREF+ = 2.9 V (VREFBUF scale 2, set up by CubeMX in
 * HAL_MspInit); the x5.02 op-amp stage maps 0.80 V -> 2.64 V onto the
 * HMC587 VTUNE range for 26-40 GHz after the ADAR x4.
 *
 * TIM8 (center-aligned, ARR = SWEEP_LEN / 2) counts the same TIM3 ticks so
 * the MADV pulses land at the flyback and at the 32 GHz BPF switch point.
 */
#ifndef DAC_SWEEP_H
#define DAC_SWEEP_H

#include "main.h"

#define SWEEP_HOLD       700u                       /* 7.00 ms at 100 kHz */
#define SWEEP_RAMP       5000u                      /* 50.00 ms           */
#define SWEEP_LEN        (SWEEP_HOLD + SWEEP_RAMP)  /* 5700 = 57.00 ms    */

#define SWEEP_CODE_START 1130u   /* 0.80 V -> VTUNE ~4.0 V  -> 26 GHz */
#define SWEEP_CODE_END   3728u   /* 2.64 V -> VTUNE ~13.3 V -> 40 GHz */

#if (SWEEP_LEN % 2u) != 0u
#error "SWEEP_LEN must be even: TIM8 center-aligned period is 2 * ARR"
#endif

/* Fill the sweep table. Call once before DAC_Sweep_Start(). */
void DAC_Sweep_BuildTable(void);

/* Arm DAC1 CH1 + circular DMA. Output starts stepping on the first TIM3 TRGO. */
HAL_StatusTypeDef DAC_Sweep_Start(void);

#endif /* DAC_SWEEP_H */
