/**
 * @file    dac_sweep.c
 * @brief   VCO tuning sweep on DAC1_OUT1 (PA4). See dac_sweep.h for timing.
 */
#include "dac_sweep.h"

extern DAC_HandleTypeDef hdac1;

/* 5700 x 16 bit = 11.4 KB in SRAM. The DMA reads it circularly, so it must stay
 * in RAM: RM0440 does not list flash as a DMA source on the G4. */
static uint16_t sweep_table[SWEEP_LEN] __attribute__((aligned(4)));

void DAC_Sweep_BuildTable(void)
{
  const uint32_t span = SWEEP_CODE_END - SWEEP_CODE_START;

  for (uint32_t k = 0; k < SWEEP_HOLD; k++)
  {
    sweep_table[k] = (uint16_t)SWEEP_CODE_START;
  }

  /* Linear ramp, k = 0 -> START, k = SWEEP_RAMP-1 -> END, rounded to nearest code. */
  for (uint32_t k = 0; k < SWEEP_RAMP; k++)
  {
    sweep_table[SWEEP_HOLD + k] =
        (uint16_t)(SWEEP_CODE_START + (span * k + (SWEEP_RAMP - 1u) / 2u) / (SWEEP_RAMP - 1u));
  }
}

HAL_StatusTypeDef DAC_Sweep_Start(void)
{
  /* No DMA linked means DAC1_CH1 has no DMA request in the .ioc (DMA1 Channel 4). */
  if (hdac1.DMA_Handle1 == NULL)
  {
    return HAL_ERROR;
  }

  /* With a hardware trigger, each TIM3 TRGO moves DHR -> output and then asks the
   * DMA for the next sample. Preload DHR so the first trigger outputs the hold
   * level instead of 0 V. Net effect: output lags the table by one sample (10 us). */
  if (HAL_DAC_SetValue(&hdac1, DAC_CHANNEL_1, DAC_ALIGN_12B_R, SWEEP_CODE_START) != HAL_OK)
  {
    return HAL_ERROR;
  }

  return HAL_DAC_Start_DMA(&hdac1, DAC_CHANNEL_1, (uint32_t *)sweep_table,
                           SWEEP_LEN, DAC_ALIGN_12B_R);
}
