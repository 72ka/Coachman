/* Coachman - SPDX-License-Identifier: GPL-3.0-or-later
 * Flite's library mentions playing sound itself; Coachman takes the samples instead. */
#include "flite.h"

CST_VAL_REGISTER_TYPE(audio_streaming_info, cst_audio_streaming_info)

int play_wave(cst_wave *w)
{
    (void)w;
    return -1;
}

void delete_audio_streaming_info(cst_audio_streaming_info *asi)
{
    cst_free(asi);
}
