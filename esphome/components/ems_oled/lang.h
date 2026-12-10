#pragma once

/*
 * lang.h - Lingua del firmware, scelta quando si compila (idf.py menuconfig -> EMS -> Lingua,
 * oppure sdkconfig.en per l'inglese). TR("italiano", "english") diventa una sola stringa:
 * nel firmware finisce solo la lingua scelta. I messaggi del log seriale restano in italiano.
 *
 * Fuori da ESP-IDF (anteprime sul PC) vale l'italiano, salvo -DCONFIG_EMS_LANG_EN=1.
 */

#if __has_include("sdkconfig.h")
#include "sdkconfig.h"
#endif

#if defined(CONFIG_EMS_LANG_EN) && CONFIG_EMS_LANG_EN
#define EMS_LANG_EN 1
#define TR(it, en) en
#else
#define EMS_LANG_EN 0
#define TR(it, en) it
#endif
