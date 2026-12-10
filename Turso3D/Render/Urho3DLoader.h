// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

class Animation;
class Model;
class Stream;

/// Fill model data from stream in UMDL format. Return true on success.
bool LoadUrho3DModel(Model& dest, Stream& src);
/// Fill animation data from stream in UANI format. Return true on success.
bool LoadUrho3DAnimation(Animation& dest, Stream& src);
