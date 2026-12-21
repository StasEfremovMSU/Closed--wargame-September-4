#pragma once

#include "Math/MathFwd.h"

class UPrimitiveComponent;
struct FRegimentFieldScenery;

namespace UE::Geometry
{
class FDynamicMesh3;
}

namespace RegimentMireStone
{
// Material slots are dressed limestone, ashlar reveals, and charcoal backs.
UE::Geometry::FDynamicMesh3 BuildStonework(const FRegimentFieldScenery& Layout);
void Apply(UPrimitiveComponent& Component, const FVector& BoardOrigin);
}
