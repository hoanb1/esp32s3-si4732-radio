#include "Common.h"
#include "Presets.h"
#include "Menu.h"
#include "DigitalFreqs.h"
#include "Layout-FT8.h"
#include "Storage.h"
#include "Utils.h"

const char *const presetCategoryName[PRESET_CATEGORIES] =
{
  "memory", "ft8", "hamcw", "hamdig", "hamssb", "time", "fm", "vov", "swbc", "volmet", "beacon", "coast",
  "wefax"
};

MemoryExtra memoryExtras[MEMORY_COUNT];

// Built-in presets that are not FT8/FT4 dials. Names and notes are ASCII for the LCD fonts.
// An id belongs to its row for good (user overrides are keyed by it): never reuse one.
// Retired: 301, 304, 307 (CHU, off air since June 2026), 603, 608, 612 (merged), 700-716.
// Ham rows follow the IARU Region 3 band plan and common practice; broadcast and utility
// rows are schedules of late 2026 and change with the season
struct FixedPreset { uint16_t id; uint8_t category; uint8_t mode; uint32_t freqHz; const char *name; const char *note; };

static const FixedPreset fixedPresets[] =
{
  {245, PRESET_HAM_CW, USB, 1836000, "160m CW QRP 1.836", "IARU R3 centre of activity"},
  {246, PRESET_HAM_CW, USB, 3560000, "80m CW QRP 3.560", "IARU R3 centre of activity"},
  {247, PRESET_HAM_CW, USB, 7030000, "40m CW QRP 7.030", "IARU R3 centre of activity"},
  {248, PRESET_HAM_CW, USB, 10116000, "30m CW QRP 10.116", "IARU R3 centre of activity"},
  {255, PRESET_HAM_CW, USB, 14055000, "20m CW slow 14.055", "IARU R3 slow CW"},
  {249, PRESET_HAM_CW, USB, 14060000, "20m CW QRP 14.060", "IARU R3 centre of activity"},
  {250, PRESET_HAM_CW, USB, 18086000, "17m CW QRP 18.086", "IARU R3 centre of activity"},
  {256, PRESET_HAM_CW, USB, 21055000, "15m CW slow 21.055", "IARU R3 slow CW"},
  {251, PRESET_HAM_CW, USB, 21060000, "15m CW QRP 21.060", "IARU R3 centre of activity"},
  {252, PRESET_HAM_CW, USB, 24906000, "12m CW QRP 24.906", "IARU R3 centre of activity"},
  {257, PRESET_HAM_CW, USB, 28055000, "10m CW slow 28.055", "IARU R3 slow CW"},
  {200, PRESET_HAM_DIG, USB, 1836600, "160m WSPR 1.8366", NULL},
  {210, PRESET_HAM_DIG, USB, 1842000, "160m JS8 1.842", NULL},
  {201, PRESET_HAM_DIG, USB, 3568600, "80m WSPR 3.5686", NULL},
  {211, PRESET_HAM_DIG, USB, 3578000, "80m JS8 3.578", NULL},
  {202, PRESET_HAM_DIG, USB, 7038600, "40m WSPR 7.0386", NULL},
  {220, PRESET_HAM_DIG, USB, 7040000, "40m PSK31 7.040", NULL},
  {225, PRESET_HAM_DIG, USB, 7042000, "40m RTTY 7.042", NULL},
  {212, PRESET_HAM_DIG, USB, 7078000, "40m JS8 7.078", NULL},
  {213, PRESET_HAM_DIG, USB, 10130000, "30m JS8 10.130", NULL},
  {203, PRESET_HAM_DIG, USB, 10138700, "30m WSPR 10.1387", NULL},
  {221, PRESET_HAM_DIG, USB, 14070000, "20m PSK31 14.070", NULL},
  {214, PRESET_HAM_DIG, USB, 14078000, "20m JS8 14.078", NULL},
  {204, PRESET_HAM_DIG, USB, 14095600, "20m WSPR 14.0956", NULL},
  {215, PRESET_HAM_DIG, USB, 18104000, "17m JS8 18.104", NULL},
  {205, PRESET_HAM_DIG, USB, 18104600, "17m WSPR 18.1046", NULL},
  {216, PRESET_HAM_DIG, USB, 21078000, "15m JS8 21.078", NULL},
  {206, PRESET_HAM_DIG, USB, 21094600, "15m WSPR 21.0946", NULL},
  {207, PRESET_HAM_DIG, USB, 24924600, "12m WSPR 24.9246", NULL},
  {217, PRESET_HAM_DIG, USB, 28078000, "10m JS8 28.078", NULL},
  {208, PRESET_HAM_DIG, USB, 28124600, "10m WSPR 28.1246", NULL},
  {230, PRESET_HAM_SSB, LSB, 1890000, "160m SSTV 1.890", NULL},
  {231, PRESET_HAM_SSB, LSB, 3730000, "80m SSTV 3.730", NULL},
  {260, PRESET_HAM_SSB, LSB, 7100000, "40m LSB 7.100", NULL},
  {232, PRESET_HAM_SSB, LSB, 7171000, "40m SSTV 7.171", NULL},
  {235, PRESET_HAM_SSB, USB, 10132000, "30m SSTV 10.132", NULL},
  {236, PRESET_HAM_SSB, USB, 14230000, "20m SSTV 14.230", NULL},
  {237, PRESET_HAM_SSB, USB, 21340000, "15m SSTV 21.340", NULL},
  {238, PRESET_HAM_SSB, USB, 24975000, "12m SSTV 24.975", NULL},
  {239, PRESET_HAM_SSB, USB, 28680000, "10m SSTV 28.680", NULL},
  {300, PRESET_TIME, AM, 2500000, "BPM/WWV 2.500", "BPM 07:30-01:00 UTC"},
  {302, PRESET_TIME, AM, 4996000, "RWM Moscow 4.996", NULL},
  {303, PRESET_TIME, AM, 5000000, "BPM/WWV/HLA 5.000", NULL},
  {305, PRESET_TIME, AM, 9996000, "RWM Moscow 9.996", NULL},
  {306, PRESET_TIME, AM, 10000000, "BPM/WWV 10.000", NULL},
  {308, PRESET_TIME, AM, 14996000, "RWM Moscow 14.996", NULL},
  {309, PRESET_TIME, AM, 15000000, "BPM/WWV 15.000", "BPM 01:00-09:00 UTC"},
  {310, PRESET_TIME, AM, 20000000, "WWV 20.000", NULL},
  {311, PRESET_TIME, AM, 25000000, "WWV 25.000", "Experimental"},
  {400, PRESET_FM_VN, FM, 87700000, "VOH 87.7", "Ho Chi Minh City"},
  {401, PRESET_FM_VN, FM, 89000000, "VOV FM89", "Hanoi, HCMC, Da Nang, Can Tho"},
  {402, PRESET_FM_VN, FM, 90000000, "Hanoi FM90 / VOV Mekong", "Hanoi, Can Tho"},
  {403, PRESET_FM_VN, FM, 91000000, "VOV Traffic 91", "Hanoi, HCMC; VOV5 Da Nang"},
  {404, PRESET_FM_VN, FM, 92000000, "VOV4 Hanoi", "Hanoi"},
  {405, PRESET_FM_VN, FM, 94000000, "VOV1 HCMC", "Ho Chi Minh City"},
  {406, PRESET_FM_VN, FM, 95000000, "VOV1 Hai Phong", "Hai Phong"},
  {407, PRESET_FM_VN, FM, 95600000, "VOH Traffic 95.6", "Ho Chi Minh City"},
  {408, PRESET_FM_VN, FM, 96000000, "Hanoi Radio FM96", "Hanoi"},
  {409, PRESET_FM_VN, FM, 96500000, "VOV2", "Hanoi, HCMC"},
  {410, PRESET_FM_VN, FM, 99900000, "VOH 99.9", "Ho Chi Minh City"},
  {411, PRESET_FM_VN, FM, 100000000, "VOV1 Hanoi / Da Nang", "Hanoi, Da Nang"},
  {412, PRESET_FM_VN, FM, 102700000, "VOV3", "Hanoi, HCMC"},
  {413, PRESET_FM_VN, FM, 104000000, "VOV English 24/7", "Hanoi, HCMC, Da Nang, Can Tho"},
  {414, PRESET_FM_VN, FM, 105500000, "VOV5 Hanoi", "Hanoi"},
  {415, PRESET_FM_VN, FM, 105700000, "VOV5 HCMC", "HCMC, Quang Ninh"},
  {450, PRESET_VOV, AM, 1071000, "VOV1 MW 1071", "21:45-17:00 UTC"},
  {451, PRESET_VOV, AM, 1242000, "VOV MW 1242", "13:00-16:00 UTC; SE Asia languages"},
  {452, PRESET_VOV, AM, 7220000, "VOV World 7220", "Middle East/China; English 16:00, 20:30 UTC"},
  {453, PRESET_VOV, AM, 7285000, "VOV World SE Asia 7285", "10:30-13:30 UTC"},
  {454, PRESET_VOV, AM, 7435000, "VOV1 SW 7435", "21:45-10:30 UTC"},
  {455, PRESET_VOV, AM, 9635000, "VOV1 SW 9635", "22:00-15:30 UTC"},
  {456, PRESET_VOV, AM, 9835000, "VOV World Europe 9835", "16:00-22:00 UTC"},
  {457, PRESET_VOV, AM, 9840000, "VOV World Asia 9840", "10:00-15:30, 23:30 UTC"},
  {458, PRESET_VOV, AM, 11720000, "VOV relays 11720", "VOV4 21:45, VOV5 10:30, VOV3 13:30 UTC"},
  {459, PRESET_VOV, AM, 11885000, "VOV World Europe 11885", "16:00-22:00 UTC"},
  {460, PRESET_VOV, AM, 12020000, "VOV World Asia 12020", "English 11:30, 13:30 UTC"},
  {500, PRESET_SWBC, AM, 6060000, "CRI English 6060", "14:00-18:00 UTC"},
  {501, PRESET_SWBC, AM, 6090000, "CRI English 6090", "14:00-18:00 UTC"},
  {502, PRESET_SWBC, AM, 7300000, "Vatican Radio VN 7300", "23:15-23:50 UTC"},
  {503, PRESET_SWBC, AM, 7325000, "CRI English 7325", "14:00-18:00 UTC"},
  {504, PRESET_SWBC, AM, 7420000, "CRI English 7420", "14:00-18:00 UTC"},
  {505, PRESET_SWBC, AM, 9405000, "Taiwan RTI English 9405", "16:00-17:00 UTC"},
  {506, PRESET_SWBC, AM, 9550000, "CRI Vietnamese 9550", "11:00-15:00 UTC"},
  {507, PRESET_SWBC, AM, 9570000, "KBS World 9570", "English 13:00-14:00 UTC"},
  {508, PRESET_SWBC, AM, 9580000, "Vatican Radio VN 9580", "23:15-23:50 UTC"},
  {509, PRESET_SWBC, AM, 9640000, "KBS World 9640", "Vietnamese 15:30, English 16:00 UTC"},
  {510, PRESET_SWBC, AM, 9650000, "RFI Vietnamese 9650", "Sunday 13:00-14:00 UTC"},
  {511, PRESET_SWBC, AM, 9670000, "Dap Loi Song Nui 9670", "Vietnamese 12:30-13:00 UTC"},
  {512, PRESET_SWBC, AM, 9695000, "Taiwan RTI VN 9695", "11:00-12:00 UTC"},
  {513, PRESET_SWBC, AM, 9770000, "KBS World 9770", "English 08:00, Vietnamese 10:30 UTC"},
  {514, PRESET_SWBC, AM, 9795000, "FEBC Vietnamese 9795", "11:00-12:00 UTC; SW to end 1 Apr 2027"},
  {515, PRESET_SWBC, AM, 11550000, "TWR Vietnamese 11550", "Weekends 13:30 UTC"},
  {516, PRESET_SWBC, AM, 11815000, "NHK Japanese 11815", "10:00-16:00 UTC"},
  {517, PRESET_SWBC, AM, 11920000, "NHK English 11920", "14:00 UTC"},
  {518, PRESET_SWBC, AM, 13705000, "NHK World 13705", "00:00-00:50, Vietnamese 23:30 UTC"},
  {519, PRESET_SWBC, AM, 13825000, "Taiwan RTI 13825", "Chinese 10:00-11:00 UTC"},
  {520, PRESET_SWBC, AM, 15260000, "All India Radio 15260", "01:30-02:30 UTC"},
  {521, PRESET_SWBC, AM, 15280000, "NHK Japanese 15280", "07:00-09:50 UTC"},
  {522, PRESET_SWBC, AM, 15320000, "Taiwan RTI 15320", "Chinese 04:00-05:00 UTC"},
  {523, PRESET_SWBC, AM, 15410000, "All India Radio 15410", "03:15-04:15 UTC"},
  {524, PRESET_SWBC, AM, 17810000, "NHK Japanese 17810", "02:00-05:00 UTC"},
  {600, PRESET_VOLMET, USB, 2863000, "VOLMET HK/Tokyo 2863", "HK x15,x45; Tokyo x10,x40"},
  {601, PRESET_VOLMET, USB, 2965000, "VOLMET BKK/India 2965", "Bangkok x10,x40; Kolkata x05; Mumbai x25"},
  {602, PRESET_VOLMET, USB, 5673000, "VOLMET China 5673", "Guangzhou x00, x30; Beijing x15, x45"},
  {604, PRESET_VOLMET, USB, 6676000, "VOLMET BKK/SIN 6676", "Bangkok x10,x40; Singapore x20,x50"},
  {605, PRESET_VOLMET, USB, 6679000, "VOLMET Pacific 6679", "HK x15; Tokyo x10; Auckland x20"},
  {606, PRESET_VOLMET, USB, 8828000, "VOLMET Pacific 8828", "HK x15; Tokyo x10; Auckland x20"},
  {607, PRESET_VOLMET, USB, 8849000, "VOLMET China 8849", "Guangzhou x00, x30; Beijing x15, x45"},
  {609, PRESET_VOLMET, USB, 11387000, "VOLMET BKK/SIN 11387", "Bangkok x10,x40; Singapore x20,x50"},
  {610, PRESET_VOLMET, USB, 13282000, "VOLMET Pacific 13282", "HK x15; Tokyo x10; Auckland x20"},
  {611, PRESET_VOLMET, USB, 13285000, "VOLMET China 13285", "Guangzhou x00, x30; Beijing x15, x45"},
  {650, PRESET_BEACON, USB, 14100000, "NCDXF beacons 14.100", "CW; 18 beacons, 10 s each, 3 min cycle"},
  {651, PRESET_BEACON, USB, 18110000, "NCDXF beacons 18.110", "CW; 18 beacons, 10 s each, 3 min cycle"},
  {652, PRESET_BEACON, USB, 21150000, "NCDXF beacons 21.150", "CW; 18 beacons, 10 s each, 3 min cycle"},
  {653, PRESET_BEACON, USB, 24930000, "NCDXF beacons 24.930", "CW; 18 beacons, 10 s each, 3 min cycle"},
  {654, PRESET_BEACON, USB, 28200000, "NCDXF beacons 28.200", "CW; 18 beacons, 10 s each, 3 min cycle"},
  // NAVTEX: USB dial 1 kHz below the assigned frequency, the tones sit at 1000 Hz
  {750, PRESET_COAST, USB, 517000, "NAVTEX 518 kHz", "International, English; dial 517.0"},
  {751, PRESET_COAST, USB, 489000, "NAVTEX 490 kHz", "National languages; dial 489.0"},
  {752, PRESET_COAST, USB, 4208500, "NAVTEX 4209.5 kHz", "Tropical HF NAVTEX; dial 4208.5"},
  {740, PRESET_COAST, USB, 2182000, "Distress 2182", "Listen only"},
  {741, PRESET_COAST, USB, 4125000, "Distress 4125", "Listen only"},
  {730, PRESET_COAST, USB, 4384000, "XSQ Guangzhou 4384", "24 h"},
  {742, PRESET_COAST, USB, 6215000, "Distress 6215", "Listen only"},
  {731, PRESET_COAST, USB, 6510000, "XSQ Guangzhou 6510", "24 h"},
  {735, PRESET_COAST, USB, 6765100, "Bangkok Meteo 6765.1", "2 h on, 1 h off"},
  {720, PRESET_COAST, USB, 7903000, "Vishipel urgent 7903", "Storm warnings, any station slot"},
  {717, PRESET_COAST, USB, 7906000, "VN Coast Radio 7906",
   "Weather UTC, again 12 h later: 00:05 Hai Phong, 00:20 Vung Tau, 00:35 Da Nang, 00:50 Ben Thuy, 01:05 Ho Chi Minh, 01:20 Mong Cai, 01:35 Phan Rang, 01:50 Phan Thiet, 02:05 Can Tho, 04:05 Thanh Hoa, 10:20 Kien Giang, 10:35 Quy Nhon, 10:50 Hue, 11:05 Hon Gai, 11:20 Phu Yen, 11:35 Ca Mau, 11:50 Nha Trang"},
  {743, PRESET_COAST, USB, 8291000, "Distress 8291", "Listen only"},
  {721, PRESET_COAST, USB, 8294000, "Vishipel weather 8294", "Hai Phong, Da Nang, HCMC"},
  {736, PRESET_COAST, USB, 8743000, "Bangkok Meteo 8743", "2 h on, 1 h off"},
  {722, PRESET_COAST, USB, 8812000, "HCMC Radio 8812", "12:36, 20:30 UTC"},
  {744, PRESET_COAST, USB, 12290000, "Distress 12290", "Listen only"},
  {723, PRESET_COAST, USB, 12359000, "Vishipel weather 12359", "Hai Phong, Da Nang, HCMC"},
  {745, PRESET_COAST, USB, 16420000, "Distress 16420", "Listen only"},
  // Weather fax: the USB dial, 1.9 kHz below the assigned frequency of the NWS list
  // "Worldwide Marine Radiofacsimile Broadcast Schedules" (docs/source/manual.md)
  {800, PRESET_WEFAX, USB, 3620600, "JMH Tokyo 3620.6", "Fax; listed 3622.5"},
  {806, PRESET_WEFAX, USB, 4197850, "XSQ Guangzhou 4197.85", "Fax; listed 4199.75"},
  {803, PRESET_WEFAX, USB, 5855600, "HLL2 Seoul 5855.6", "Fax; listed 5857.5"},
  {809, PRESET_WEFAX, USB, 7393100, "HSW64 Bangkok 7393.1", "Fax; listed 7395, may be carrier"},
  {804, PRESET_WEFAX, USB, 7431600, "HLL2 Seoul 7431.6", "Fax; listed 7433.5"},
  {801, PRESET_WEFAX, USB, 7793100, "JMH Tokyo 7793.1", "Fax; listed 7795"},
  {815, PRESET_WEFAX, USB, 7878100, "DDK3 Hamburg 7878.1", "Fax; listed 7880, 850 Hz shift"},
  {807, PRESET_WEFAX, USB, 8410600, "XSQ Guangzhou 8410.6", "Fax; listed 8412.5"},
  {812, PRESET_WEFAX, USB, 8680100, "NMC Pt Reyes 8680.1", "Fax; listed 8682"},
  {805, PRESET_WEFAX, USB, 9163100, "HLL2 Seoul 9163.1", "Fax; listed 9165"},
  {814, PRESET_WEFAX, USB, 9980600, "KVM70 Honolulu 9980.6", "Fax; listed 9982.5"},
  {810, PRESET_WEFAX, USB, 11028100, "VMC Australia 11028.1", "Fax; listed 11030"},
  {808, PRESET_WEFAX, USB, 12627350, "XSQ Guangzhou 12627.35", "Fax; listed 12629.25"},
  {813, PRESET_WEFAX, USB, 12784100, "NMC Pt Reyes 12784.1", "Fax; listed 12786"},
  {811, PRESET_WEFAX, USB, 13918100, "VMC Australia 13918.1", "Fax; listed 13920"},
  {802, PRESET_WEFAX, USB, 13986600, "JMH Tokyo 13986.6", "Fax; listed 13988.5"},
};

#define DIAL_ROWS   ((int)ITEM_COUNT(DIGITAL_FREQS))
// 160M has one dial for FT8 and FT4: its FT4 row is left out
#define DIAL_COUNT  (2 * DIAL_ROWS - 1)
#define DIAL_ID     100     // Ids 100 + 2 * row + ft4
#define BUILTINS    (DIAL_COUNT + (int)ITEM_COUNT(fixedPresets))

// The user layer. An entry is allocated on the first edit and never freed, because
// the web server task reads it while the main loop changes it
static PresetOverride *overrides[BUILTINS];

int builtinPresetCount() { return(BUILTINS); }

// Amateur rows go to their ham band, the others to a broadcast band when one fits
uint8_t presetBand(uint32_t freqHz, uint8_t mode, uint8_t category)
{
  if(mode == FM) return(0);
  uint16_t khz = freqHz / 1000;
  if(category == PRESET_FT8 || (category >= PRESET_HAM_CW && category <= PRESET_HAM_SSB) ||
     category == PRESET_BEACON)
    return(findBandForKhz(khz));
  for(int i = 2; i < FT8_FIRST_BAND; i++)
    if(bands[i].bandMode != FM && isFreqInBand(&bands[i], khz)) return(i);
  return(1);
}

static void defaultPreset(int idx, Preset *p)
{
  p->bwIdx = -1;
  p->flags = 0;
  p->note = NULL;

  if(idx < DIAL_COUNT)
  {
    // FT8 and FT4 of each band, from the dial table
    int n = idx ? idx + 1 : 0;
    int row = n / 2;
    bool ft4 = (n & 1) != 0;
    const DigitalFreq &d = DIGITAL_FREQS[row];
    // 40M has FT4 below FT8: keep the frequency order
    if(d.ft4Khz < d.ft8Khz) ft4 = !ft4;
    p->id       = DIAL_ID + 2 * row + ft4;
    p->freqHz   = ft4 ? d.ft4Khz * 1000UL + d.ft4Bfo : d.ft8Khz * 1000UL;
    p->band     = FT8_FIRST_BAND + row;
    p->mode     = USB;
    p->dig      = ft4 ? FT8_DIG_FT4 : FT8_DIG_FT8;
    p->category = PRESET_FT8;
    presetFormatName(p->name, sizeof(p->name), p->freqHz, p->mode, p->band, p->dig);
    return;
  }

  const FixedPreset &f = fixedPresets[idx - DIAL_COUNT];
  p->id       = f.id;
  p->freqHz   = f.freqHz;
  p->mode     = f.mode;
  p->dig      = FT8_DIG_OFF;
  p->category = f.category;
  p->note     = f.note;
  // The CW rows are USB with the narrowest filter, as the CW mode sets it
  if(f.mode == USB && (f.category == PRESET_BEACON || strstr(f.name, " CW "))) p->bwIdx = 0;
  presetCopyName(p->name, sizeof(p->name), f.name);
#if defined(BOARD_V3S)
  if(strstr(f.name, " RTTY ")) p->dig = FT8_DIG_RTTY;   // The text decoder starts with it
  if(!strncmp(f.name, "NAVTEX ", 7)) p->dig = FT8_DIG_NAVTEX;
  if(f.category == PRESET_WEFAX) p->dig = FT8_DIG_WEFAX;
#endif
}

void builtinPreset(int idx, Preset *p)
{
  defaultPreset(idx, p);
  if(p->category != PRESET_FT8) p->band = presetBand(p->freqHz, p->mode, p->category);

  const PresetOverride *o = overrides[idx];
  if(!o || !o->flags) return;
  p->flags = o->flags;
  if(!(o->flags & PRESET_EDITED)) return;
  bool moved = o->freqHz != p->freqHz || o->mode != p->mode;
  presetCopyName(p->name, sizeof(p->name), o->name);
  p->freqHz  = o->freqHz;
  p->mode    = o->mode;
  p->bwIdx   = o->bwIdx;
  if(moved)
  {
    p->dig  = FT8_DIG_OFF;
    p->note = NULL;      // It described the old frequency
    p->band = presetBand(p->freqHz, p->mode, p->category);
  }
}

int builtinPresetFind(uint16_t id)
{
  Preset p;
  for(int i = 0; i < BUILTINS; i++)
  {
    defaultPreset(i, &p);
    if(p.id == id) return(i);
  }
  return(-1);
}

static bool overrideStore(int idx, const PresetOverride &o)
{
  if(!overrides[idx])
  {
    if(!o.flags) return(true);
    PresetOverride *n = (PresetOverride *)calloc(1, sizeof(PresetOverride));
    if(!n) return(false);
    *n = o;
    n->name[PRESET_NAME_LEN - 1] = '\0';
    overrides[idx] = n;
  }
  else
  {
    *overrides[idx] = o;
    overrides[idx]->name[PRESET_NAME_LEN - 1] = '\0';
  }
  return(true);
}

void presetOverrideSet(uint16_t id, const PresetOverride &o)
{
  int idx = builtinPresetFind(id);
  if(idx >= 0 && overrideStore(idx, o)) prefsSavePresetOverride(id, o);
}

void presetOverrideReset(uint16_t id)
{
  int idx = builtinPresetFind(id);
  if(idx < 0) return;
  if(overrides[idx]) overrides[idx]->flags = 0;
  prefsRemovePresetOverride(id);
}

void presetOverrideResetAll()
{
  for(int i = 0; i < BUILTINS; i++)
    if(overrides[i]) overrides[i]->flags = 0;
  prefsClearPresetOverrides();
}

void presetOverridesLoad()
{
  Preset p;
  PresetOverride o;
  for(int i = 0; i < BUILTINS; i++)
  {
    defaultPreset(i, &p);
    if(prefsLoadPresetOverride(p.id, &o) && o.mode < getTotalModes()) overrideStore(i, o);
  }
}

uint32_t presetOverridesHash(uint32_t h)
{
  for(int i = 0; i < BUILTINS; i++)
  {
    const PresetOverride *o = overrides[i];
    if(!o || !o->flags) continue;
    h = (h ^ (uint32_t)i) * 16777619u;
    const uint8_t *p = (const uint8_t *)o;
    for(size_t j = 0; j < sizeof(*o); j++) h = (h ^ p[j]) * 16777619u;
  }
  return(h);
}

void presetFormatName(char *buf, size_t len, uint32_t freqHz, uint8_t mode, uint8_t band, uint8_t dig)
{
  const char *modeName = dig == FT8_DIG_FT8 ? "FT8" : dig == FT8_DIG_FT4 ? "FT4" : dig == FT8_DIG_SSTV ? "SSTV" :
#if defined(BOARD_V3S)
                         dig == FT8_DIG_CW ? "CW" : dig == FT8_DIG_RTTY ? "RTTY" :
                         dig == FT8_DIG_NAVTEX ? "NAVTEX" : dig == FT8_DIG_WEFAX ? "WEFAX" :
#endif
                         mode < getTotalModes() ? bandModeDesc[mode] : "?";

  if(mode == FM)
  {
    snprintf(buf, len, "FM %lu.%lu", (unsigned long)(freqHz / 1000000), (unsigned long)(freqHz % 1000000 / 100000));
    return;
  }

  // MHz with three decimals, four when the frequency has a half kHz or finer
  char mhz[16];
  unsigned long khz = freqHz / 1000, frac = freqHz % 1000;
  if(frac >= 100) snprintf(mhz, sizeof(mhz), "%lu.%03lu%lu", khz / 1000, khz % 1000, frac / 100);
  else snprintf(mhz, sizeof(mhz), "%lu.%03lu", khz / 1000, khz % 1000);

  // Amateur bands in lower case ("40m"); broadcast bands have no useful short name
  if(band >= FT8_FIRST_BAND && band < FT8_FIRST_BAND + DIAL_ROWS && band < getTotalBands())
  {
    char bandName[8];
    snprintf(bandName, sizeof(bandName), "%s", bands[band].bandName);
    for(char *c = bandName; *c; c++) *c = tolower((unsigned char)*c);
    snprintf(buf, len, "%s %s %s", bandName, modeName, mhz);
  }
  else snprintf(buf, len, "%s %s", modeName, mhz);
}

void presetCopyName(char *dst, size_t len, const char *src)
{
  size_t n = strlen(src);
  if(n >= len)
  {
    n = len - 1;
    while(n && ((uint8_t)src[n] & 0xC0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

// FNV-1a over the whole record
static uint32_t memoryStamp(const Memory &m)
{
  uint32_t h = 2166136261u;
  const uint8_t *p = (const uint8_t *)&m;
  for(size_t i = 0; i < sizeof(m); i++) h = (h ^ p[i]) * 16777619u;
  return(h);
}

void memorySetExtra(int slot, const char *name, int8_t bwIdx, int dig)
{
  if(slot < 0 || slot >= MEMORY_COUNT) return;
  MemoryExtra &x = memoryExtras[slot];
  memset(&x, 0, sizeof(x));
  x.stamp   = memoryStamp(memories[slot]);
  x.bwIdx   = bwIdx;
  x.dig     = dig < 0 ? 0 : dig + 1;
  presetCopyName(x.name, sizeof(x.name), name);
}

void memoryClearExtra(int slot)
{
  if(slot >= 0 && slot < MEMORY_COUNT) memset(&memoryExtras[slot], 0, sizeof(MemoryExtra));
}

const MemoryExtra *memoryExtra(int slot)
{
  if(slot < 0 || slot >= MEMORY_COUNT || !memories[slot].freq) return(NULL);
  return(memoryExtras[slot].stamp == memoryStamp(memories[slot]) ? &memoryExtras[slot] : NULL);
}

void memoryName(int slot, char *buf, size_t len)
{
  if(slot < 0 || slot >= MEMORY_COUNT) { buf[0] = '\0'; return; }
  const MemoryExtra *x = memoryExtra(slot);
  const Memory &m = memories[slot];

  if(x && x->name[0])
    snprintf(buf, len, "%.*s", PRESET_NAME_LEN - 1, x->name);
  else if(m.name[0])
    snprintf(buf, len, "%.*s", (int)sizeof(m.name) - 1, m.name);
  else
    presetFormatName(buf, len, m.freq, m.mode, m.band, FT8_DIG_OFF);
}
