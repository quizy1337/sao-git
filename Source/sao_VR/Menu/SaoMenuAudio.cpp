// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaoMenuAudio.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundWaveProcedural.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoMenuAudio, Log, All);

namespace
{
	TMap<FString, SaoMenuAudio::FSaoPcm>& GetPcmCache()
	{
		static TMap<FString, SaoMenuAudio::FSaoPcm> Cache;
		return Cache;
	}

	uint16 ReadU16(const uint8* P) { return static_cast<uint16>(P[0] | (P[1] << 8)); }
	uint32 ReadU32(const uint8* P)
	{
		return static_cast<uint32>(P[0] | (P[1] << 8) | (P[2] << 16) | (static_cast<uint32>(P[3]) << 24));
	}

	bool IsFourCC(const uint8* P, const char* Id)
	{
		return P[0] == Id[0] && P[1] == Id[1] && P[2] == Id[2] && P[3] == Id[3];
	}
}

FString SaoMenuAudio::ContentWavPath(const TCHAR* RelativePath)
{
	return FPaths::Combine(FPaths::ProjectContentDir(), RelativePath);
}

bool SaoMenuAudio::LoadWav(const FString& AbsolutePath, FSaoPcm& OutPcm)
{
	if (const FSaoPcm* Cached = GetPcmCache().Find(AbsolutePath))
	{
		OutPcm = *Cached;
		return OutPcm.IsValid();
	}

	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File, *AbsolutePath))
	{
		UE_LOG(LogSaoMenuAudio, Warning, TEXT("menu sound not found: %s"), *AbsolutePath);
		return false;
	}
	if (File.Num() < 12 || !IsFourCC(File.GetData(), "RIFF") || !IsFourCC(File.GetData() + 8, "WAVE"))
	{
		UE_LOG(LogSaoMenuAudio, Warning, TEXT("menu sound is not a RIFF/WAVE file: %s"), *AbsolutePath);
		return false;
	}

	FSaoPcm Parsed;
	int32 Offset = 12;
	while (Offset + 8 <= File.Num())
	{
		const uint8* ChunkId = File.GetData() + Offset;
		const uint32 ChunkSize = ReadU32(File.GetData() + Offset + 4);
		const int32 DataOffset = Offset + 8;
		if (ChunkSize > static_cast<uint32>(File.Num() - DataOffset))
		{
			break;
		}

		if (IsFourCC(ChunkId, "fmt ") && ChunkSize >= 16)
		{
			const uint8* Fmt = File.GetData() + DataOffset;
			uint16 Format = ReadU16(Fmt);
			if (Format == 0xFFFE && ChunkSize >= 26)
			{
				// WAVE_FORMAT_EXTENSIBLE: the real code is the first two bytes of the GUID
				Format = ReadU16(Fmt + 24);
			}
			Parsed.NumChannels = ReadU16(Fmt + 2);
			Parsed.SampleRate = static_cast<int32>(ReadU32(Fmt + 4));
			const uint16 BitsPerSample = ReadU16(Fmt + 14);
			if (Format != 1 || BitsPerSample != 16)
			{
				UE_LOG(LogSaoMenuAudio, Warning,
					TEXT("menu sound must be 16-bit PCM (format=%u bits=%u): %s"),
					Format, BitsPerSample, *AbsolutePath);
				return false;
			}
		}
		else if (IsFourCC(ChunkId, "data"))
		{
			Parsed.Pcm.Append(File.GetData() + DataOffset, ChunkSize);
		}

		Offset = DataOffset + static_cast<int32>(ChunkSize) + (ChunkSize & 1u);
	}

	if (!Parsed.IsValid())
	{
		UE_LOG(LogSaoMenuAudio, Warning, TEXT("menu sound has no PCM data: %s"), *AbsolutePath);
		return false;
	}

	GetPcmCache().Add(AbsolutePath, Parsed);
	OutPcm = Parsed;
	return true;
}

USoundWaveProcedural* SaoMenuAudio::CreateWave(UObject* Outer, const FString& AbsolutePath)
{
	FSaoPcm Pcm;
	if (!LoadWav(AbsolutePath, Pcm))
	{
		return nullptr;
	}

	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(Outer ? Outer : GetTransientPackage());
	Wave->SetSampleRate(static_cast<uint32>(Pcm.SampleRate));
	Wave->NumChannels = Pcm.NumChannels;
	Wave->Duration = Pcm.GetDurationSeconds();
	Wave->SoundGroup = SOUNDGROUP_Default;
	Wave->bLooping = false;
	Wave->QueueAudio(Pcm.Pcm.GetData(), Pcm.Pcm.Num());

	UE_LOG(LogSaoMenuAudio, Log, TEXT("menu sound ready: %s (%.2fs, %d Hz, %d ch)"),
		*FPaths::GetCleanFilename(AbsolutePath), Wave->Duration, Pcm.SampleRate, Pcm.NumChannels);
	return Wave;
}