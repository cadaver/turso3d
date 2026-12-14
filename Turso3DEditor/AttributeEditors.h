// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

class Inspector;

/// Register editors for those attributes of the engine's own types that need more than a single value field.
void RegisterAttributeEditors(Inspector& inspector);
