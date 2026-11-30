// win32/win_voice.cpp: the recording devices voice chat saves, sets and restores (no reference build:
// black-ops-2-decomp's names, the Store build's code).
//
// Voice_Init (Store 14033E7B0) calls Mixer_InitWaveInLineInfo, then sets every saved line's record level to
// winvoice_mic_reclevel (Mixer_SetWaveInRecordLevels, 14033E3B0; 65535, 100%, by default) and its mute state to
// winvoice_mic_mute (Mixer_SetMuteState, 14033E130). The voice frame (14033E9E0) sets the level again whenever the dvar
// changes, and only Voice_Shutdown (14033EA50) puts the saved level and mute state back (Mixer_SetRecordLevel,
// 14033E270). Every one of those loops walks this table, so it decides which devices the game changes (B0006).
#include <string.h>
#include <windows.h>

#include "win32/win_voice.h"

// Reads one control (volume or mute) of a mixer line, or `failed`. Inlined twice into Mixer_InitWaveInLineInfo
// (black-ops-2-decomp's Mixer_GetRecordLevel and Mixer_GetMuteState).
static inline int Mixer_GetLineControl(UINT mixerID, DWORD lineID, DWORD controlType, int failed)
{
	HMIXER mixer;
	if (mixerOpen(&mixer, mixerID, 0, 0, 0) != MMSYSERR_NOERROR)
		return failed;
	MIXERLINEA line;
	line.cbStruct = sizeof(line);
	line.dwLineID = lineID;
	if (mixerGetLineInfoA((HMIXEROBJ)mixer, &line, MIXER_GETLINEINFOF_LINEID) == MMSYSERR_NOERROR)
	{
		MIXERCONTROLA control;
		MIXERLINECONTROLSA lineControls;
		lineControls.cbStruct = sizeof(lineControls);
		lineControls.dwLineID = line.dwLineID;
		lineControls.dwControlType = controlType;
		lineControls.cControls = 1;
		lineControls.cbmxctrl = sizeof(control);
		lineControls.pamxctrl = &control;
		if (mixerGetLineControlsA((HMIXEROBJ)mixer, &lineControls, MIXER_GETLINECONTROLSF_ONEBYTYPE) == MMSYSERR_NOERROR)
		{
			int value;
			MIXERCONTROLDETAILS details;
			details.cbStruct = sizeof(details);
			details.dwControlID = control.dwControlID;
			details.cChannels = 1;
			details.hwndOwner = 0;
			details.cbDetails = sizeof(value);
			details.paDetails = &value;
			if (mixerGetControlDetailsA((HMIXEROBJ)mixer, &details, MIXER_GETCONTROLDETAILSF_VALUE) == MMSYSERR_NOERROR)
			{
				mixerClose(mixer);
				return value;
			}
		}
	}
	mixerClose(mixer);
	return failed;
}

// Store 14033DDB0
// Saves the wave-in destination line of every mixer with its record level and mute state. B0007: nothing stops it at
// MAX_WAVEIN_LINES; a ninth line is written past the table.
void Mixer_InitWaveInLineInfo()
{
	memset(s_waveInLineInfo, 0, sizeof(s_waveInLineInfo));
	UINT mixerDevCount = mixerGetNumDevs();
	if (!mixerDevCount || !waveInGetNumDevs())
		return;
	WaveInLineInfo *info = s_waveInLineInfo;
	for (UINT uMxId = 0; uMxId < mixerDevCount; ++uMxId)
	{
		MIXERCAPSA mixcaps;
		HMIXER phmx;
		if (mixerGetDevCapsA(uMxId, &mixcaps, sizeof(mixcaps)) != MMSYSERR_NOERROR)
			continue;
		if (mixerOpen(&phmx, uMxId, 0, 0, 0) != MMSYSERR_NOERROR)
			continue;
		MIXERLINEA mixerline;
		memset(&mixerline, 0, sizeof(mixerline));
		mixerline.cbStruct = sizeof(mixerline);
		mixerline.dwComponentType = MIXERLINE_COMPONENTTYPE_DST_WAVEIN;
		if (mixerGetLineInfoA((HMIXEROBJ)phmx, &mixerline, MIXER_GETLINEINFOF_COMPONENTTYPE) == MMSYSERR_NOERROR)
		{
			info->mixerID = uMxId;
			info->dstWaveInLineID = mixerline.dwLineID;
			info->oldRecLevel = Mixer_GetLineControl(uMxId, mixerline.dwLineID, MIXERCONTROL_CONTROLTYPE_VOLUME, -1);
			info->oldMuteState = Mixer_GetLineControl(uMxId, mixerline.dwLineID, MIXERCONTROL_CONTROLTYPE_MUTE, 0);
			info->isValid = 1;
			++info;
		}
		mixerClose(phmx);
	}
}
