// For conditions of distribution and use, see copyright notice in License.txt

#include "Resource.h"
#include "../IO/Log.h"

bool Resource::Load(Stream&)
{
    LOGERROR("Load not implemented for " + TypeName());
    return false;
}

bool Resource::Save(Stream&)
{
    LOGERROR("Save not supported for " + TypeName());
    return false;
}

void Resource::SetName(const std::string& name_)
{
    name = name_;
}
