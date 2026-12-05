// Copyright Epic Games, Inc. All Rights Reserved.

#include "Avatar/SaoAvatarDumpSkeletonCommandlet.h"

#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Logging/SaoLogMacros.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SaoVRLog.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

USaoAvatarDumpSkeletonCommandlet::USaoAvatarDumpSkeletonCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 USaoAvatarDumpSkeletonCommandlet::Main(const FString& Params)
{
	FString SkeletonPath = TEXT("/Game/XRMannequins/Meshes/SK_MannequinsXR.SK_MannequinsXR");
	FParse::Value(*Params, TEXT("Skeleton="), SkeletonPath);

	FString OutPath = FPaths::Combine(FPaths::ProjectDir(),
		TEXT("Tools/avatar_pipeline/out/skeleton_SK_MannequinsXR.json"));
	FParse::Value(*Params, TEXT("Out="), OutPath);
	OutPath = FPaths::ConvertRelativePathToFull(OutPath);

	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, *SkeletonPath);
	if (!Skeleton)
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoAvatarDump] skeleton not found: %s"), *SkeletonPath);
		return 1;
	}

	const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& RestPose = Ref.GetRefBonePose();

	TArray<TSharedPtr<FJsonValue>> Bones;
	Bones.Reserve(Ref.GetNum());

	for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
	{
		const FTransform& Local = RestPose[Index];
		const FQuat Rotation = Local.GetRotation();
		const FVector Translation = Local.GetTranslation();
		const FVector Scale = Local.GetScale3D();

		TSharedPtr<FJsonObject> Bone = MakeShared<FJsonObject>();
		Bone->SetStringField(TEXT("name"), Ref.GetBoneName(Index).ToString());
		Bone->SetNumberField(TEXT("parent"), Ref.GetParentIndex(Index));
		Bone->SetBoolField(TEXT("deform"), true);

		TSharedPtr<FJsonObject> Transform = MakeShared<FJsonObject>();
		Transform->SetNumberField(TEXT("tx"), Translation.X);
		Transform->SetNumberField(TEXT("ty"), Translation.Y);
		Transform->SetNumberField(TEXT("tz"), Translation.Z);
		Transform->SetNumberField(TEXT("qx"), Rotation.X);
		Transform->SetNumberField(TEXT("qy"), Rotation.Y);
		Transform->SetNumberField(TEXT("qz"), Rotation.Z);
		Transform->SetNumberField(TEXT("qw"), Rotation.W);
		Transform->SetNumberField(TEXT("sx"), Scale.X);
		Transform->SetNumberField(TEXT("sy"), Scale.Y);
		Transform->SetNumberField(TEXT("sz"), Scale.Z);
		Bone->SetObjectField(TEXT("rest_local"), Transform);

		Bones.Add(MakeShared<FJsonValueObject>(Bone));
	}

	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("skeleton"), SkeletonPath);
	Root->SetNumberField(TEXT("bone_count"), Ref.GetNum());
	Root->SetArrayField(TEXT("bones"), Bones);

	FString Output;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPath), true);
	if (!FFileHelper::SaveStringToFile(Output, *OutPath))
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoAvatarDump] не удалось записать %s"), *OutPath);
		return 1;
	}

	UE_LOG(LogSaoVR, Display, TEXT("[SaoAvatarDump] %d костей -> %s"), Ref.GetNum(), *OutPath);
	return 0;
}