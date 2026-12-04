#include "Common.h"
#include "Themes.h"
#include "Utils.h"

#define BATT_ADC_READS          10  // ADC reads for average calculation
#define BATT_ADC_FACTOR      1.702  // ADC correction factor used for the battery monitor
#define BATT_CHARGE_VOLTS    4.300  // Above this voltage, external USB power / charging is active
#define BATT_POLL_MS          1000  // How often to refresh battery ADC reading from loop()
#define BATT_SOC_LEVEL1      3.680  // Battery SOC voltage for 25%
#define BATT_SOC_LEVEL2      3.780  // Battery SOC voltage for 50%
#define BATT_SOC_LEVEL3      3.880  // Battery SOC voltage for 75%
#define BATT_SOC_HYST_2      0.020  // Battery SOC hyteresis voltage divided by 2

// State machine used for battery state of charge (SOC) detection with
// hysteresis (Default = Illegal state)
static uint8_t batteryState = 255;

// Current battery voltage
static float batteryVolts = 4.0;

extern volatile uint16_t g_latestVbatRaw;

//
// Periodically refresh g_latestVbatRaw from loop() (Core 1, single-threaded)
// and report whether the charging state or displayed level changed.
//
bool batteryTick()
{
  static uint32_t lastPollMs = 0;
  static int8_t lastCharging = -1;
  static int lastDisplayVal = -999;

  uint32_t now = millis();
  if (lastPollMs != 0 && (now - lastPollMs) < BATT_POLL_MS)
    return false;
  lastPollMs = now;

  // On V3S, PIN_VBAT (GPIO4) is on ADC1 while FT8 audio (GPIO11) is on ADC2,
  // so ADC1 is always safe to read directly. On classic ESP32, adcTimerIsr()
  // updates g_latestVbatRaw once per second while it owns ADC1; otherwise read directly.
  if (!ft8AdcOwnsAdc1())
  {
    uint32_t sum = 0;
    for (int i = 0; i < BATT_ADC_READS; i++)
      sum += (uint16_t)analogRead(PIN_VBAT);
    g_latestVbatRaw = (uint16_t)(sum / BATT_ADC_READS);
  }

  float v = batteryMonitor();
  int8_t charging = (v > BATT_CHARGE_VOLTS) ? 1 : 0;
#if defined(BOARD_V3S)
  int displayVal = batteryPercent();
#else
  int displayVal = charging ? -1 : (int)batteryState;
#endif

  bool changed = (lastCharging != -1) && (charging != lastCharging || displayVal != lastDisplayVal);
  lastCharging = charging;
  lastDisplayVal = displayVal;
  return changed;
}

//
// Measure and return battery voltage
//
float batteryMonitor()
{
  uint16_t raw = g_latestVbatRaw;
  if (raw < 500) {
    batteryVolts = 4.65f;
  } else {
    // Calculate average voltage with correction factor
    batteryVolts = ((float)raw) * BATT_ADC_FACTOR / 1000;
  }

  // State machine
  // SOC (%)      batteryState
  //  0 to 25           0
  // 25 to 50           1
  // 50 to 75           2
  // 75 to 100          3
  switch(batteryState)
  {
    case 0:
      if      (batteryVolts > (BATT_SOC_LEVEL1 + BATT_SOC_HYST_2)) batteryState = 1;   // State 0 > 1
      break;
    case 1:
      if      (batteryVolts > (BATT_SOC_LEVEL2 + BATT_SOC_HYST_2)) batteryState = 2;   // State 1 > 2
      else if (batteryVolts < (BATT_SOC_LEVEL1 - BATT_SOC_HYST_2)) batteryState = 0;   // State 1 > 0
      break;
    case 2:
      if      (batteryVolts > (BATT_SOC_LEVEL3 + BATT_SOC_HYST_2)) batteryState = 3;   // State 2 > 3
      else if (batteryVolts < (BATT_SOC_LEVEL2 - BATT_SOC_HYST_2)) batteryState = 1;   // State 2 > 1
      break;
    case 3:
      if      (batteryVolts < (BATT_SOC_LEVEL3 - BATT_SOC_HYST_2)) batteryState = 2;   // State 3 > 2
      break;
    default:
      if      (batteryState > 3) batteryState = 0;                                // State (Illegal) > 0
      break;
  }

  // Return current voltage
  return(batteryVolts);
}

#if defined(BOARD_V3S)
//
// Battery charge in percent from its voltage, -1 while on external power
//
int batteryPercent()
{
  static const struct { float volts; int percent; } curve[] =
  {
    { 3.40, 0 }, { BATT_SOC_LEVEL1, 25 }, { BATT_SOC_LEVEL2, 50 }, { BATT_SOC_LEVEL3, 75 }, { 4.10, 100 }
  };

  batteryMonitor();
  if(switchThemeEditor()) batteryVolts = 4.0;
  if(batteryVolts > BATT_CHARGE_VOLTS) return -1;

  if(batteryVolts <= curve[0].volts) return 0;
  for(int i = 1 ; i < 5 ; i++)
    if(batteryVolts <= curve[i].volts)
      return curve[i - 1].percent + (int)((batteryVolts - curve[i - 1].volts) * (curve[i].percent - curve[i - 1].percent)
                                          / (curve[i].volts - curve[i - 1].volts) + 0.5);
  return 100;
}
#endif

//
// Show last measured battery voltage and status at given screen
// coordinates. Return true if voltage was drawn.
//
bool drawBattery(int x, int y)
{
  if(screenDark()) return false;

  // Measure battery voltage and status
  batteryMonitor();

  // Set display information
  spr.drawRoundRect(x, y + 1, 28, 14, 3, TH.batt_border);
  spr.drawLine(x + 29, y + 5, x + 29, y + 10, TH.batt_border);
  spr.drawLine(x + 30, y + 6, x + 30, y + 9, TH.batt_border);

  spr.setTextDatum(TR_DATUM);
  spr.setTextColor(TH.batt_voltage);

  if(switchThemeEditor())
  {
    // Alternate between five battery states every 10 seconds
    batteryState = (millis() % 50000u) / 10000u;
    batteryVolts = batteryState >= 4 ? 4.5 : 4.0;
  }

  // The hardware has a load sharing circuit to allow simultaneous charge and power
  // With USB(5V) connected the voltage reading will be approx. VBUS - Diode Drop = 4.65V
  // If the average voltage is greater than BATT_CHARGE_VOLTS (4.3V), show lightning on the display
  if(batteryVolts > BATT_CHARGE_VOLTS)
  {
    spr.fillRoundRect(x + 2, y + 3, 24, 10, 2, TH.batt_charge);
    spr.drawLine(x + 9 + 8, y + 1, x + 9 + 6, y + 1 + 5, TH.bg);
    spr.drawLine(x + 9 + 6, y + 1 + 5, x + 9 + 10, y + 1 + 5, TH.bg);
    spr.drawLine(x + 9 + 11, y + 1 + 6, x + 9 + 4, y + 1 + 13, TH.bg);
    spr.drawLine(x + 9 + 2, y + 1 + 13, x + 9 + 4, y + 1 + 8, TH.bg);
    spr.drawLine(x + 9 + 4, y + 1 + 8, x + 9 + 0, y + 1 + 8, TH.bg);
    spr.drawLine(x + 9 - 1, y + 1 + 7, x + 9 + 6, y + 1 + 0, TH.bg);
    spr.fillTriangle(x + 9 + 7, y + 1, x + 9 + 4, y + 1 + 6, x + 9, y + 1 + 7, TH.batt_icon);
    spr.fillTriangle(x + 9 + 5, y + 1 + 6, x + 9 + 10, y + 1 + 6, x + 9 + 3, y + 1 + 13, TH.batt_icon);
    spr.fillRect(x + 9 + 1, y + 1 + 6, 9, 2, TH.batt_icon);
    spr.drawPixel(x + 9 + 3, y + 1 + 12, TH.batt_icon);
    return false;
  }
  else
  {
    char voltage[8];
    uint16_t color;
    int level;

    // Text representation of the voltage
    sprintf(voltage, "%.02fV", batteryVolts);

    // Battery bar color and width
    switch(batteryState)
    {
      case 0:
        color = TH.batt_low;
        level = 6;
        break;
      case 1:
        color = TH.batt_full;
        level = 12;
        break;
      case 2:
        color = TH.batt_full;
        level = 18;
        break;
      case 3:
      default:
        color = TH.batt_full;
        level = 24;
        break;
    }

    spr.fillRoundRect(x + 2, y + 3, level, 10, 2, color);
    spr.drawString(voltage, x - 3, y, 2);
    return true;
  }
}
