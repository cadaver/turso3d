// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Resource.h"

class Stream;

/// JSON data resource with a root value. Used for scene serialization and materials.
class JSONFile : public Resource
{
    OBJECT(TYPEID_JSONFILE, JSONFile);

public:
    static void Register();

    /// Load from JSON text. Return true on success.
    bool Load(Stream& src) override;
    /// Save as JSON text with two-space indentation.
    bool Save(Stream& dest) override;
    
    JSONValue& Root() { return root; }

private:
    JSONValue root;
};
