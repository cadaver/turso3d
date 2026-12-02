// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/Color.h"
#include "../Math/Vector2.h"
#include "../Math/Vector4.h"
#include "../Scene/Logic.h"

#include <vector>

class BillboardSet;

enum EmitterShape
{
    EMITTER_BOX = 0,
    EMITTER_SPHERE
};

enum SizeModifyMode
{
    SIZEMOD_ADD = 0,
    SIZEMOD_MULTIPLY
};

enum UVAnimationMode
{
    UVANIM_RANDOM = 0,
    UVANIM_LOOP,
    UVANIM_ONESHOT
};

/// %Color animation keyframe for a particle.
struct ColorKey
{
    ColorKey() :
        time(0.0f),
        color(Color::WHITE)
    {
    }

    ColorKey(float time_, const Color& color_) :
        time(time_),
        color(color_)
    {
    }

    float time;
    Color color;
};

/// State of one particle in a particle effect.
struct Particle
{
    Vector3 position;
    Vector3 velocity;
    Vector2 size;
    float rotation;
    float rotationSpeed;
    float time;
    float lifetime;
    uint32_t uvIndex;
};

static const uint16_t EB_UPDATEINVISIBLE = 0x1;
static const uint16_t EB_AUTOREMOVE = 0x2;
static const uint16_t EB_WORLDSPACE = 0x4;
static const uint16_t EB_SORTDISTANCE = 0x8;

/// %Particle effect logic component. Spawns particles either indefinitely or for a specified time. Creates a BillboardSet automatically into its scene node.
class ParticleEmitter : public Logic
{
    OBJECT(TYPEID_PARTICLEEMITTER, ParticleEmitter);

public:
    ParticleEmitter();
    ~ParticleEmitter() override;

    static void Register();

    /// Convenience, sets material on the billboardset.
    void SetMaterial(Material* material);
    /// Default 0 emits indefinitely.
    void SetEmissionTime(float seconds);
    void SetEmitting(bool enable);
    void SetUpdateInvisible(bool enable);
    /// If nonzero emission time defined, removes self when emission time and all particles have expired.
    void SetAutoRemove(bool enable); 
    void RemoveAllParticles();

    void SetMaxParticles(uint32_t num);
    void SetEmissionRate(float rate);
    void SetShape(EmitterShape shape);
    void SetShapeSize(const Vector3& size);
    void SetWorldSpace(bool enable);
    void SetSortDistance(bool enable);
    void SetConstantForce(const Vector3& force);
    void SetDamping(float damping);
    void SetLifetime(float min, float max);
    void SetSize(const Vector2& min, const Vector2& max);
    void SetVelocity(float min, float max);
    void SetDirection(const Vector3& min, const Vector3& max);
    void SetRotation(float min, float max);
    void SetRotationSpeed(float min, float max);
    void SetSizeModifyMode(SizeModifyMode mode);
    void SetSizeModifier(float modifier);
    void SetUVs(const std::vector<Vector4>& uvs);
    void AddUV(const Vector4& uv);
    void SetUVAnimationMode(UVAnimationMode mode);
    void SetUVAnimationRate(float rate);
    void SetColorKeys(const std::vector<ColorKey>& keys);
    void AddColorKey(float time, const Color& color);

    float EmissionTime() const { return emissionTime; }
    uint32_t MaxParticles() const { return maxParticles; }
    uint32_t NumParticles() const { return numParticles; }
    bool UpdateInvisible() const { return emitterBits & EB_UPDATEINVISIBLE; }
    bool AutoRemove() const { return emitterBits & EB_AUTOREMOVE; }
    bool IsEmitting() const { return emitting; }
    float EmissionRate() const { return emissionRate; }
    EmitterShape Shape() const { return shape; }
    const Vector3& ShapeSize() const { return shapeSize; }
    bool IsWorldSpace() const { return emitterBits & EB_WORLDSPACE; }
    bool SortDistance() const { return emitterBits & EB_SORTDISTANCE; }
    const Vector3& ConstantForce() const { return constantForce; }
    float Damping() const { return damping; }
    float MinLifetime() const { return minLifetime; }
    float MaxLifetime() const { return maxLifetime; }
    const Vector2& MinSize() const { return minSize; }
    const Vector2& MaxSize() const { return maxSize; }
    float MinVelocity() const { return minVelocity; }
    float MaxVelocity() const { return maxVelocity; }
    const Vector3& MinDirection() const { return minDirection; }
    const Vector3& MaxDirection() const { return maxDirection; }
    float MinRotation() const { return minRotation; }
    float MaxRotation() const { return maxRotation; }
    float MinRotationSpeed() const { return minRotationSpeed; }
    float MaxRotationSpeed() const { return maxRotationSpeed; }
    SizeModifyMode GetSizeModifyMode() const { return sizeModifyMode; }
    float SizeModifier() const { return sizeModifier; }
    const std::vector<Vector4>& UVs() const { return uvs; }
    UVAnimationMode GetUVAnimationMode() const { return uvAnimationMode; }
    float UVAnimationRate() const { return uvAnimationRate; }
    const std::vector<ColorKey>& ColorKeys() const { return colorKeys; }

    BillboardSet* GetOrCreateBillboardSet() const;

    void Init() override;
    void PostLoad(const ObjectResolver& resolver) override;
    void PostUpdate(uint32_t threadIndex, float deltaTime) override;

    void SetEmitterBit(uint16_t bit, bool set)
    {
        if (set)
            emitterBits |= bit;
        else
            emitterBits &= ~bit;
    }

private:
    void SyncBillboardSet();
    void EmitParticle(const Matrix3x4& worldTransform);
    Color EvaluateColor(float t) const;
    uint32_t EvaluateUVIndex(const Particle& particle) const;
    float RandomFloat();
    float RandomRange(float min, float max) { return min + (max - min) * RandomFloat(); }
    void SetMinLifetime(float value) { minLifetime = value; }
    void SetMaxLifetime(float value) { maxLifetime = value; }
    void SetMinSize(const Vector2& value) { minSize = value; }
    void SetMaxSize(const Vector2& value) { maxSize = value; }
    void SetMinVelocity(float value) { minVelocity = value; }
    void SetMaxVelocity(float value) { maxVelocity = value; }
    void SetMinDirection(const Vector3& value) { minDirection = value; }
    void SetMaxDirection(const Vector3& value) { maxDirection = value; }
    void SetMinRotation(float value) { minRotation = value; }
    void SetMaxRotation(float value) { maxRotation = value; }
    void SetMinRotationSpeed(float value) { minRotationSpeed = value; }
    void SetMaxRotationSpeed(float value) { maxRotationSpeed = value; }
    void SetShapeAttr(int value) { SetShape((EmitterShape)value); }
    int ShapeAttr() const { return (int)shape; }
    void SetSizeModifyModeAttr(int value) { SetSizeModifyMode((SizeModifyMode)value); }
    int SizeModifyModeAttr() const { return (int)sizeModifyMode; }
    void SetUVAnimationModeAttr(int value) { SetUVAnimationMode((UVAnimationMode)value); }
    int UVAnimationModeAttr() const { return (int)uvAnimationMode; }
    void SetUVsAttr(const JSONValue& value);
    JSONValue UVsAttr() const;
    void SetColorKeysAttr(const JSONValue& value);
    JSONValue ColorKeysAttr() const;
    void SetParticlesAttr(const JSONValue& value);
    JSONValue ParticlesAttr() const;

    std::vector<Particle> particles;
    uint32_t numParticles;
    uint32_t maxParticles;
    float emissionTime;
    float emissionRate;
    float emitAccumulator;
    uint16_t emitterBits;
    bool emitting;
    EmitterShape shape;
    Vector3 shapeSize;
    Vector3 constantForce;
    float damping;
    float minLifetime;
    float maxLifetime;
    Vector2 minSize;
    Vector2 maxSize;
    float minVelocity;
    float maxVelocity;
    Vector3 minDirection;
    Vector3 maxDirection;
    float minRotation;
    float maxRotation;
    float minRotationSpeed;
    float maxRotationSpeed;
    SizeModifyMode sizeModifyMode;
    float sizeModifier;
    std::vector<Vector4> uvs;
    UVAnimationMode uvAnimationMode;
    float uvAnimationRate;
    std::vector<ColorKey> colorKeys;
    uint32_t randomState;
};
