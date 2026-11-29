#ifndef LIMITS_H
#define LIMITS_H

// Tuning ranges in kHz
#define HF_MIN_KHZ        150
#define HF_MAX_KHZ        30000
#define FM_MIN_KHZ        64000
#define FM_MAX_KHZ        108000

// Receiver setting ranges
#define FM_AGC_MAX        27
#define AM_AGC_MAX        37
#define SSB_AGC_MAX       1
#define AVC_MIN           12
#define AVC_MAX           90
#define SOFTMUTE_MAX      32
#define SQUELCH_MAX       127
#define BRT_MIN           10
#define BRT_MAX           255
#define SSB_PPM_MAX       1500   // crystal correction, +/- ppm

// Memory slots used by web bookmarks (the first ones of MEMORY_COUNT)
#define WEB_BOOKMARK_SLOTS 24

#endif // LIMITS_H
