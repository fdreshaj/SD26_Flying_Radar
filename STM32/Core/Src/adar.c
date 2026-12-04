/**
 * @file    adar.c
 * @brief   SPI setup of the ADAR2004 (Rx) and ADAR2001 (Tx) sequencers.
 *          Register addresses and bit fields: ADAR2004 / ADAR2001 Rev. A,
 *          Table 10 (register summary) and Table 7 (multiplier/filter settings).
 */
#include "adar.h"

extern SPI_HandleTypeDef hspi2;   /* ADAR2004, CS = SPI2_Rx_CS (PC1) */
extern SPI_HandleTypeDef hspi3;   /* ADAR2001, CS = SPI3_Tx_CS (PC2) */

#if (ADAR2004_RX_GAIN > 7u)
#error "ADAR2004_RX_GAIN must be 0..7"
#endif
#if (ADAR2001_TX_CHANNEL < 1u) || (ADAR2001_TX_CHANNEL > 4u)
#error "ADAR2001_TX_CHANNEL must be 1..4"
#endif

#define ADAR_SPI_TIMEOUT_MS   10u

/* ---- Registers common to both chips (ADI SPI) ---------------------------- */
#define REG_INTERFACE_CONFIG_A   0x000u
#define   IFA_SOFTRESET          0x81u   /* SOFTRESET (b7) + mirror (b0)       */
#define   IFA_SDO_ACTIVE         0x18u   /* SDOACTIVE (b4) + mirror (b3): 4-wire */
#define REG_SCRATCH_PAD          0x00Au
#define REG_TRANSFER             0x00Fu
#define   TRANSFER_MASTER_SLAVE  0x01u

/* Sequencer setup bits (same layout on both chips) */
#define SEQ_EN                   0x80u
#define SEQ_LATCH_BYP            0x10u   /* left clear: latch enabled          */

/* ---- ADAR2004 (Rx) -------------------------------------------------------- */
#define R04_RX_SEQ_SETUP         0x018u  /* EN | SLP_CTRL | SLP_HOLD | LATCH_BYP | RX_STATES[3:0]  */
#define R04_MULT_SEQ_SETUP       0x019u  /* EN | SLP_CTRL | SLP_HOLD | LATCH_BYP | MULT_STATES[3:0] */
#define R04_RX_STATES_1_2        0x01Au  /* [7:4] state 1 mode, [3:0] state 2 mode */
#define R04_MULT_STATES_1_2      0x022u
#define R04_RX_EN_MODE(n)        (0x040u + 3u * (n))  /* SPLT1 b6, SPLT12 b5, SPLT34 b4, CH1..CH4 b3..b0 */
#define R04_RX_GAIN12_MODE(n)    (0x041u + 3u * (n))  /* CH1 [6:4], CH2 [2:0] */
#define R04_RX_GAIN34_MODE(n)    (0x042u + 3u * (n))  /* CH3 [6:4], CH4 [2:0] */
#define R04_MULT_EN_MODE(n)      (0x070u + (n))       /* BPF b7, LOAMP b6, LOW/MID/HIGH RDY,ACT b5..b0 */
#define R04_RX_STATUS            0x032u  /* [7:4] current state, [3:0] current mode */
#define R04_MULT_STATUS          0x033u

/* Table 7, LO in 6.25-8.00 GHz and 8.00-10.10 GHz */
#define R04_MULT_HIGH_BPF_LOW    0xEBu
#define R04_MULT_HIGH_BPF_HIGH   0x6Bu

#define R04_RX_ALL_ON            0x7Fu   /* all splitters + CH1..CH4 */
#define R04_GAIN_PAIR            ((uint8_t)((ADAR2004_RX_GAIN << 4) | ADAR2004_RX_GAIN))

/* ---- ADAR2001 (Tx) -------------------------------------------------------- */
#define R01_TX_SEQ_SETUP         0x016u  /* EN | SLP_CTRL | SLP_HOLD | LATCH_BYP */
#define R01_TX_SEQ_SETUP2        0x017u  /* TX_STATES[6:0]                       */
#define R01_MULT_SEQ_SETUP       0x018u  /* EN | SLP_CTRL | SLP_HOLD | LATCH_BYP | MULT_STATES[3:0] */
#define R01_TX_STATES_1_2        0x019u
#define R01_MULT_STATES_1_2      0x03Cu
#define R01_TX_EN1_MODE(n)       (0x050u + 2u * (n))  /* CHk RDY/ACT, CH1 in b7:b6 ... CH4 in b1:b0 */
#define R01_TX_EN2_MODE(n)       (0x051u + 2u * (n))  /* SPLT1 b2, SPLT12 b1, SPLT34 b0 */
#define R01_MULT_EN_MODE(n)      (0x070u + 2u * (n))  /* RFAMP b6, LOW/MID/HIGH RDY,ACT b5..b0 */
#define R01_MULT_PASS_MODE(n)    (0x071u + 2u * (n))  /* BPF b7, PA_NOTCH b6, ATTN [4:0] */
#define R01_TX_CURR_MODE         0x04Cu  /* [3:0] */
#define R01_TX_CURR_STATE        0x04Du  /* [6:0] */
#define R01_MULT_STATUS          0x04Eu  /* [7:4] state, [3:0] mode */

/* Table 7: high band active; BPF low/high; notch off; attenuator 0x1F */
#define R01_MULT_EN_HIGH         0x6Bu
#define R01_MULT_PASS_BPF_LOW    0x9Fu
#define R01_MULT_PASS_BPF_HIGH   0x1Fu

#define R01_TX_PA_ON             ((uint8_t)(0xC0u >> (2u * (ADAR2001_TX_CHANNEL - 1u))))
#define R01_TX_SPLT              ((uint8_t)(0x04u | ((ADAR2001_TX_CHANNEL <= 2u) ? 0x02u : 0x01u)))

/* ---- Configuration tables (written in order, then read back) ------------ */
typedef struct
{
  uint16_t addr;
  uint8_t  value;
} ADAR_Reg;

static const ADAR_Reg adar2004_cfg[] =
{
  /* Receiver modes: 0 = sleep, 1 = all channels on */
  { R04_RX_EN_MODE(0),      0x00u },
  { R04_RX_GAIN12_MODE(0),  0x00u },
  { R04_RX_GAIN34_MODE(0),  0x00u },
  { R04_RX_EN_MODE(1),      R04_RX_ALL_ON },
  { R04_RX_GAIN12_MODE(1),  R04_GAIN_PAIR },
  { R04_RX_GAIN34_MODE(1),  R04_GAIN_PAIR },
  /* Multiplier modes: 0 = sleep, 1 = BPF low, 2 = BPF high */
  { R04_MULT_EN_MODE(0),    0x00u },
  { R04_MULT_EN_MODE(1),    R04_MULT_HIGH_BPF_LOW },
  { R04_MULT_EN_MODE(2),    R04_MULT_HIGH_BPF_HIGH },
  /* States: Rx state 1 -> mode 1; mult state 1 -> mode 1, state 2 -> mode 2 */
  { R04_RX_STATES_1_2,      0x10u },
  { R04_MULT_STATES_1_2,    0x12u },
  /* Enable last: Rx depth 0 (1 state), mult depth 1 (2 states), latches on */
  { R04_RX_SEQ_SETUP,       SEQ_EN | 0x00u },
  { R04_MULT_SEQ_SETUP,     SEQ_EN | 0x01u },
};

static const ADAR_Reg adar2001_cfg[] =
{
  /* Transmit modes: 0 = sleep, 1 = one PA active */
  { R01_TX_EN1_MODE(0),     0x00u },
  { R01_TX_EN2_MODE(0),     0x00u },
  { R01_TX_EN1_MODE(1),     R01_TX_PA_ON },
  { R01_TX_EN2_MODE(1),     R01_TX_SPLT },
  /* Multiplier modes: 0 = sleep, 1 = BPF low, 2 = BPF high */
  { R01_MULT_EN_MODE(0),    0x00u },
  { R01_MULT_PASS_MODE(0),  0x00u },
  { R01_MULT_EN_MODE(1),    R01_MULT_EN_HIGH },
  { R01_MULT_PASS_MODE(1),  R01_MULT_PASS_BPF_LOW },
  { R01_MULT_EN_MODE(2),    R01_MULT_EN_HIGH },
  { R01_MULT_PASS_MODE(2),  R01_MULT_PASS_BPF_HIGH },
  /* States */
  { R01_TX_STATES_1_2,      0x10u },
  { R01_MULT_STATES_1_2,    0x12u },
  /* Enable last: Tx depth 0, mult depth 1, latches on */
  { R01_TX_SEQ_SETUP2,      0x00u },
  { R01_TX_SEQ_SETUP,       SEQ_EN },
  { R01_MULT_SEQ_SETUP,     SEQ_EN | 0x01u },
};

ADAR_Fault adar_last_fault;

/* ---- SPI ------------------------------------------------------------------ */
static void adar_select(ADAR_Chip chip, GPIO_PinState level)
{
  if (chip == ADAR_RX_2004)
  {
    HAL_GPIO_WritePin(SPI2_Rx_CS_GPIO_Port, SPI2_Rx_CS_Pin, level);
  }
  else
  {
    HAL_GPIO_WritePin(SPI3_Tx_CS_GPIO_Port, SPI3_Tx_CS_Pin, level);
  }
}

/* One 24-bit transaction: [R/W | A14..A8] [A7..A0] [D7..D0], MSB first, mode 0. */
static ADAR_Status adar_xfer(ADAR_Chip chip, uint16_t addr, uint8_t data, int read, uint8_t *out)
{
  SPI_HandleTypeDef *hspi = (chip == ADAR_RX_2004) ? &hspi2 : &hspi3;
  uint8_t tx[3];
  uint8_t rx[3] = { 0u, 0u, 0u };

  tx[0] = (uint8_t)((read ? 0x80u : 0x00u) | ((addr >> 8) & 0x7Fu));
  tx[1] = (uint8_t)(addr & 0xFFu);
  tx[2] = read ? 0x00u : data;

  adar_select(chip, GPIO_PIN_RESET);
  HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(hspi, tx, rx, 3u, ADAR_SPI_TIMEOUT_MS);
  adar_select(chip, GPIO_PIN_SET);

  if (st != HAL_OK)
  {
    adar_last_fault = (ADAR_Fault){ chip, addr, data, 0u };
    return ADAR_ERR_SPI;
  }
  if (out != NULL)
  {
    *out = rx[2];
  }
  return ADAR_OK;
}

ADAR_Status ADAR_Write(ADAR_Chip chip, uint16_t addr, uint8_t value)
{
  return adar_xfer(chip, addr, value, 0, NULL);
}

ADAR_Status ADAR_Read(ADAR_Chip chip, uint16_t addr, uint8_t *value)
{
  return adar_xfer(chip, addr, 0u, 1, value);
}

/* Read `addr`, keep the bits in `mask`, compare with `expect`. */
static ADAR_Status adar_expect(ADAR_Chip chip, uint16_t addr, uint8_t mask, uint8_t expect,
                               ADAR_Status on_mismatch)
{
  uint8_t v;
  ADAR_Status st = ADAR_Read(chip, addr, &v);
  if (st != ADAR_OK)
  {
    return st;
  }
  if ((uint8_t)(v & mask) != expect)
  {
    adar_last_fault = (ADAR_Fault){ chip, addr, expect, v };
    return on_mismatch;
  }
  return ADAR_OK;
}

/* ---- Per-chip setup -------------------------------------------------------- */
static ADAR_Status adar_setup_chip(ADAR_Chip chip, const ADAR_Reg *cfg, uint32_t n)
{
  ADAR_Status st;

  /* Soft reset, then 4-wire SPI (SDO active) so register reads work. */
  st = ADAR_Write(chip, REG_INTERFACE_CONFIG_A, IFA_SOFTRESET);
  if (st != ADAR_OK) return st;
  HAL_Delay(2);
  st = ADAR_Write(chip, REG_INTERFACE_CONFIG_A, IFA_SDO_ACTIVE);
  if (st != ADAR_OK) return st;

  /* Link test: two complementary patterns through the scratch pad. */
  static const uint8_t pattern[2] = { 0xA5u, 0x5Au };
  for (uint32_t i = 0; i < 2u; i++)
  {
    st = ADAR_Write(chip, REG_SCRATCH_PAD, pattern[i]);
    if (st != ADAR_OK) return st;
    st = adar_expect(chip, REG_SCRATCH_PAD, 0xFFu, pattern[i], ADAR_ERR_LINK);
    if (st != ADAR_OK) return st;
  }

  for (uint32_t i = 0; i < n; i++)
  {
    st = ADAR_Write(chip, cfg[i].addr, cfg[i].value);
    if (st != ADAR_OK) return st;
  }

  /* Copy any double-buffered registers to the active side (self-clearing). */
  st = ADAR_Write(chip, REG_TRANSFER, TRANSFER_MASTER_SLAVE);
  if (st != ADAR_OK) return st;

  for (uint32_t i = 0; i < n; i++)
  {
    st = adar_expect(chip, cfg[i].addr, 0xFFu, cfg[i].value, ADAR_ERR_VERIFY);
    if (st != ADAR_OK) return st;
  }
  return ADAR_OK;
}

ADAR_Status ADAR_Init(void)
{
  /* CS lines idle high (MX_GPIO_Init already does this). */
  adar_select(ADAR_RX_2004, GPIO_PIN_SET);
  adar_select(ADAR_TX_2001, GPIO_PIN_SET);

  ADAR_Status st = adar_setup_chip(ADAR_RX_2004, adar2004_cfg,
                                   sizeof adar2004_cfg / sizeof adar2004_cfg[0]);
  if (st != ADAR_OK)
  {
    return st;
  }
  return adar_setup_chip(ADAR_TX_2001, adar2001_cfg,
                         sizeof adar2001_cfg / sizeof adar2001_cfg[0]);
}

ADAR_Status ADAR_CheckStartState(void)
{
  ADAR_Status st;

  /* ADAR2004: Rx state 1 / mode 1, multiplier state 0 / mode 0 */
  st = adar_expect(ADAR_RX_2004, R04_RX_STATUS, 0xFFu, 0x11u, ADAR_ERR_STATE);
  if (st != ADAR_OK) return st;
  st = adar_expect(ADAR_RX_2004, R04_MULT_STATUS, 0xFFu, 0x00u, ADAR_ERR_STATE);
  if (st != ADAR_OK) return st;

  /* ADAR2001: Tx state 1 / mode 1, multiplier state 0 / mode 0 */
  st = adar_expect(ADAR_TX_2001, R01_TX_CURR_STATE, 0x7Fu, 0x01u, ADAR_ERR_STATE);
  if (st != ADAR_OK) return st;
  st = adar_expect(ADAR_TX_2001, R01_TX_CURR_MODE, 0x0Fu, 0x01u, ADAR_ERR_STATE);
  if (st != ADAR_OK) return st;
  return adar_expect(ADAR_TX_2001, R01_MULT_STATUS, 0xFFu, 0x00u, ADAR_ERR_STATE);
}
