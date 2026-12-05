#include "Inventory/SaoInventorySurfaceData.h"

#include "Engine/StaticMesh.h"
#include "HAL/PlatformProperties.h"
#include "Math/RandomStream.h"
#include "RawIndexBuffer.h"
#include "Rendering/PositionVertexBuffer.h"
#include "StaticMeshResources.h"

const TArray<FVector>* USaoInventorySurfaceData::FindPoints(const UStaticMesh* Mesh) const
{
	if (!IsValid(Mesh))
	{
		return nullptr;
	}
	const FSoftObjectPath Path(Mesh);
	for (const FSaoInventoryMeshSurface& Surface : Surfaces)
	{
		if (Surface.Mesh.ToSoftObjectPath() == Path && !Surface.Points.IsEmpty())
		{
			return &Surface.Points;
		}
	}
	return nullptr;
}

bool USaoInventorySurfaceData::BuildSurfacePoints(UStaticMesh* Mesh, int32 Count, TArray<FVector>& OutPoints)
{
	OutPoints.Reset();
	if (!IsValid(Mesh) || Count <= 0
		|| (FPlatformProperties::RequiresCookedData() && !Mesh->bAllowCPUAccess))
	{
		return false;
	}
	const FStaticMeshRenderData* RenderData = Mesh->GetRenderData();
	if (!RenderData || RenderData->LODResources.IsEmpty())
	{
		return false;
	}
	const FStaticMeshLODResources& LOD = RenderData->LODResources[0];
	const FPositionVertexBuffer& Vertices = LOD.VertexBuffers.PositionVertexBuffer;
	if (!Vertices.GetVertexData() || Vertices.GetNumVertices() < 3 || LOD.IndexBuffer.GetIndexDataSize() == 0)
	{
		return false;
	}
	const FIndexArrayView Indices = LOD.IndexBuffer.GetArrayView();
	struct FSurfaceTriangle
	{
		FVector A;
		FVector B;
		FVector C;
		double CumulativeArea = 0.0;
	};
	TArray<FSurfaceTriangle> Triangles;
	Triangles.Reserve(Indices.Num() / 3);
	double TotalArea = 0.0;
	for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
	{
		const uint32 A = Indices[Index];
		const uint32 B = Indices[Index + 1];
		const uint32 C = Indices[Index + 2];
		if (A >= Vertices.GetNumVertices() || B >= Vertices.GetNumVertices() || C >= Vertices.GetNumVertices())
		{
			continue;
		}
		FSurfaceTriangle Triangle;
		Triangle.A = FVector(Vertices.VertexPosition(A));
		Triangle.B = FVector(Vertices.VertexPosition(B));
		Triangle.C = FVector(Vertices.VertexPosition(C));
		const double Area = FVector::CrossProduct(Triangle.B - Triangle.A, Triangle.C - Triangle.A).Size() * 0.5;
		if (!FMath::IsFinite(Area) || Area <= UE_DOUBLE_SMALL_NUMBER)
		{
			continue;
		}
		TotalArea += Area;
		Triangle.CumulativeArea = TotalArea;
		Triangles.Add(Triangle);
	}
	if (Triangles.IsEmpty())
	{
		return false;
	}

	// Выбор треугольника по площади не сгущает частицы на мелкой топологии рукояти.
	const int32 SampleCount = FMath::Clamp(Count, 1, 4096);
	OutPoints.Reserve(SampleCount);
	FRandomStream Random(0x5A019E);
	for (int32 Index = 0; Index < SampleCount; ++Index)
	{
		const double SelectedArea = Random.GetFraction() * TotalArea;
		int32 Low = 0;
		int32 High = Triangles.Num() - 1;
		while (Low < High)
		{
			const int32 Mid = Low + (High - Low) / 2;
			if (Triangles[Mid].CumulativeArea < SelectedArea)
			{
				Low = Mid + 1;
			}
			else
			{
				High = Mid;
			}
		}
		const FSurfaceTriangle& Triangle = Triangles[Low];
		const double RootU = FMath::Sqrt(static_cast<double>(Random.GetFraction()));
		const double V = Random.GetFraction();
		OutPoints.Add(Triangle.A * (1.0 - RootU) + Triangle.B * (RootU * (1.0 - V)) + Triangle.C * (RootU * V));
	}
	return true;
}
