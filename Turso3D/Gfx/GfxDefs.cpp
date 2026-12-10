// For conditions of distribution and use, see copyright notice in License.txt

#include "Gfx.h"
#include "../Math/Matrix3x4.h"

const uint32_t elementSizes[] =
{
    sizeof(int),
    sizeof(float),
    sizeof(Vector2),
    sizeof(Vector3),
    sizeof(Vector4),
    sizeof(uint32_t),
};

const char* elementSemanticNames[] =
{
    "POSITION",
    "NORMAL",
    "TANGENT",
    "COLOR",
    "TEXCOORD",
    "BLENDWEIGHT",
    "BLENDINDICES",
    nullptr
};

const char* presetUniformNames[] = 
{
    "worldMatrix",
    nullptr
};

const char* blendModeNames[] =
{
    "replace",
    "add",
    "multiply",
    "alpha",
    "addAlpha",
    "preMulAlpha",
    "invDestAlpha",
    "subtract",
    "subtractAlpha",
    nullptr
};

const char* cullModeNames[] =
{
    "none",
    "front",
    "back",
    nullptr
};

const char* compareModeNames[] =
{
    "never",
    "less",
    "equal",
    "lessEqual",
    "greater",
    "notEqual",
    "greaterEqual",
    "always",
    nullptr
};

uint32_t uniformOffsetAlignment = 0;

GfxDataTarget::GfxDataTarget() :
    numPendingData(0)
{
}

GfxDataTarget::~GfxDataTarget()
{
    if (numPendingData.load())
        Gfx::RemoveQueuedData(this);
}

void GfxDataTarget::QueueData(QueuedGfxData& data)
{
    data.target = this;
    Gfx::QueueData(data);
}
