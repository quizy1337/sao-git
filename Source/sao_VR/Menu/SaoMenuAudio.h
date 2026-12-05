// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class USoundWaveProcedural;

/**
 * Minimal runtime WAV player.
 *
 * The project ships no .uasset for audio: the two menu cues live in
 * Content/Menu/Sounds/*.wav and are turned into a USoundWaveProcedural on
 * demand. That keeps the feature asset-free (project style: runtime-built
 * input mappings, runtime-built widgets) and works identically in PIE, in a
 * standalone build and on a headset.
 */
namespace SaoMenuAudio
{
	/** Parsed 16-bit PCM wav, cached per absolute path. */
	struct FSaoPcm
	{
		int32 SampleRate = 0;
		int32 NumChannels = 0;
		TArray<uint8> Pcm;

		bool IsValid() const { return SampleRate > 0 && NumChannels > 0 && Pcm.Num() > 0; }
		float GetDurationSeconds() const
		{
			return (SampleRate > 0 && NumChannels > 0)
				? static_cast<float>(Pcm.Num()) / (SampleRate * NumChannels * sizeof(int16))
				: 0.0f;
		}
	};

	/** Loads (and caches) a wav from disk. Returns false and logs on failure. */
	SAO_VR_API bool LoadWav(const FString& AbsolutePath, FSaoPcm& OutPcm);

	/**
	 * Builds a ready-to-play procedural wave from a cached wav.
	 * Returns nullptr when the file cannot be parsed.
	 */
	SAO_VR_API USoundWaveProcedural* CreateWave(UObject* Outer, const FString& AbsolutePath);

	/** Absolute path of a wav that lives inside the project's Content folder. */
	SAO_VR_API FString ContentWavPath(const TCHAR* RelativePath);
}