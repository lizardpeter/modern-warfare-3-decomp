// groupvoice/groupvoice.h: the PC voice chat's codec, as far as the enhanced build needs it (no reference build has it: the
// names are black-ops-2-decomp's, from its server PDB).
#pragma once

struct audioSample_t;

bool Encode_Init(int bandwidth);  // 14020B430; both are called by Voice_Init (14033E7B0)
bool Decode_Init(int bandwidth);  // 14020B260

int Record_QueueAudioDataForEncoding(audioSample_t *sample);

extern float voice_current_scaler;      // 14056BCA8: winvoice_mic_scaler, kept to 0.5 to 1.5 by Voice_GetLocalVoiceData
extern float voice_current_voicelevel;  // 148A8D4F8: the last recorded block's average level, for the options menu's meter
