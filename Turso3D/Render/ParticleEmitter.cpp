// For conditions of distribution and use, see copyright notice in License.txt

#include "BillboardSet.h"
#include "ParticleEmitter.h"
#include "../Scene/Node.h"

#include <algorithm>
#include <tracy/Tracy.hpp>

static const char* emitterShapeNames[] =
{
    "box",
    "sphere",
    nullptr
};

static const char* sizeModifyModeNames[] =
{
    "add",
    "multiply",
    nullptr
};

static const char* uvAnimationModeNames[] =
{
    "random",
    "loop",
    "oneshot",
    nullptr
};

static const uint32_t DEFAULT_MAX_PARTICLES = 100;
static const float DEFAULT_EMISSION_RATE = 10.0f;
static const float DEFAULT_LIFETIME = 1.0f;
static const float DEFAULT_VELOCITY = 1.0f;

ParticleEmitter::ParticleEmitter() :
    numParticles(0),
    maxParticles(DEFAULT_MAX_PARTICLES),
    emissionTime(0.0f),
    emissionRate(DEFAULT_EMISSION_RATE),
    emitAccumulator(0.0f),
    emitterBits(EB_UPDATEINVISIBLE),
    emitting(true),
    shape(EMITTER_BOX),
    shapeSize(Vector3::ZERO),
    constantForce(Vector3::ZERO),
    damping(0.0f),
    minLifetime(DEFAULT_LIFETIME),
    maxLifetime(DEFAULT_LIFETIME),
    minSize(Vector2::ONE),
    maxSize(Vector2::ONE),
    minVelocity(DEFAULT_VELOCITY),
    maxVelocity(DEFAULT_VELOCITY),
    minDirection(Vector3::ZERO),
    maxDirection(Vector3::ZERO),
    minRotation(0.0f),
    maxRotation(0.0f),
    minRotationSpeed(0.0f),
    maxRotationSpeed(0.0f),
    sizeModifyMode(SIZEMOD_ADD),
    sizeModifier(0.0f),
    uvAnimationMode(UVANIM_RANDOM),
    uvAnimationRate(0.0f),
    randomState(1)
{
    particles.resize(maxParticles);
}

ParticleEmitter::~ParticleEmitter()
{
}

void ParticleEmitter::Register()
{
    RegisterType<ParticleEmitter>();
    CopyBaseAttributes<ParticleEmitter, Logic>();
    RegisterAttribute("maxParticles", &ParticleEmitter::MaxParticles, &ParticleEmitter::SetMaxParticles, DEFAULT_MAX_PARTICLES);
    RegisterAttribute("emissionTime", &ParticleEmitter::EmissionTime, &ParticleEmitter::SetEmissionTime, 0.0f);
    RegisterAttribute("updateInvisible", &ParticleEmitter::UpdateInvisible, &ParticleEmitter::SetUpdateInvisible, true);
    RegisterAttribute("autoRemove", &ParticleEmitter::AutoRemove, &ParticleEmitter::SetAutoRemove, false);
    RegisterAttribute("emitting", &ParticleEmitter::IsEmitting, &ParticleEmitter::SetEmitting, true);
    RegisterAttribute("emissionRate", &ParticleEmitter::EmissionRate, &ParticleEmitter::SetEmissionRate, DEFAULT_EMISSION_RATE);
    RegisterAttribute("shape", &ParticleEmitter::ShapeAttr, &ParticleEmitter::SetShapeAttr, (int)EMITTER_BOX, emitterShapeNames);
    RegisterRefAttribute("shapeSize", &ParticleEmitter::ShapeSize, &ParticleEmitter::SetShapeSize, Vector3::ZERO);
    RegisterAttribute("worldSpace", &ParticleEmitter::IsWorldSpace, &ParticleEmitter::SetWorldSpace, false);
    RegisterAttribute("sortDistance", &ParticleEmitter::SortDistance, &ParticleEmitter::SetSortDistance, false);
    RegisterRefAttribute("constantForce", &ParticleEmitter::ConstantForce, &ParticleEmitter::SetConstantForce, Vector3::ZERO);
    RegisterAttribute("damping", &ParticleEmitter::Damping, &ParticleEmitter::SetDamping, 0.0f);
    RegisterAttribute("minLifetime", &ParticleEmitter::MinLifetime, &ParticleEmitter::SetMinLifetime, DEFAULT_LIFETIME);
    RegisterAttribute("maxLifetime", &ParticleEmitter::MaxLifetime, &ParticleEmitter::SetMaxLifetime, DEFAULT_LIFETIME);
    RegisterRefAttribute("minSize", &ParticleEmitter::MinSize, &ParticleEmitter::SetMinSize, Vector2::ONE);
    RegisterRefAttribute("maxSize", &ParticleEmitter::MaxSize, &ParticleEmitter::SetMaxSize, Vector2::ONE);
    RegisterAttribute("minVelocity", &ParticleEmitter::MinVelocity, &ParticleEmitter::SetMinVelocity, DEFAULT_VELOCITY);
    RegisterAttribute("maxVelocity", &ParticleEmitter::MaxVelocity, &ParticleEmitter::SetMaxVelocity, DEFAULT_VELOCITY);
    RegisterRefAttribute("minDirection", &ParticleEmitter::MinDirection, &ParticleEmitter::SetMinDirection, Vector3::ZERO);
    RegisterRefAttribute("maxDirection", &ParticleEmitter::MaxDirection, &ParticleEmitter::SetMaxDirection, Vector3::ZERO);
    RegisterAttribute("minRotation", &ParticleEmitter::MinRotation, &ParticleEmitter::SetMinRotation, 0.0f);
    RegisterAttribute("maxRotation", &ParticleEmitter::MaxRotation, &ParticleEmitter::SetMaxRotation, 0.0f);
    RegisterAttribute("minRotationSpeed", &ParticleEmitter::MinRotationSpeed, &ParticleEmitter::SetMinRotationSpeed, 0.0f);
    RegisterAttribute("maxRotationSpeed", &ParticleEmitter::MaxRotationSpeed, &ParticleEmitter::SetMaxRotationSpeed, 0.0f);
    RegisterAttribute("sizeModifyMode", &ParticleEmitter::SizeModifyModeAttr, &ParticleEmitter::SetSizeModifyModeAttr, (int)SIZEMOD_ADD, sizeModifyModeNames);
    RegisterAttribute("sizeModifier", &ParticleEmitter::SizeModifier, &ParticleEmitter::SetSizeModifier, 0.0f);
    RegisterMixedRefAttribute("uvs", &ParticleEmitter::UVsAttr, &ParticleEmitter::SetUVsAttr);
    RegisterAttribute("uvAnimationMode", &ParticleEmitter::UVAnimationModeAttr, &ParticleEmitter::SetUVAnimationModeAttr, (int)UVANIM_RANDOM, uvAnimationModeNames);
    RegisterAttribute("uvAnimationRate", &ParticleEmitter::UVAnimationRate, &ParticleEmitter::SetUVAnimationRate, 0.0f);
    RegisterMixedRefAttribute("colorKeys", &ParticleEmitter::ColorKeysAttr, &ParticleEmitter::SetColorKeysAttr);
    RegisterMixedRefAttribute("particles", &ParticleEmitter::ParticlesAttr, &ParticleEmitter::SetParticlesAttr)->SetHidden(true);
}

void ParticleEmitter::SetMaterial(Material* material)
{
    GetOrCreateBillboardSet()->SetMaterial(material);
}

void ParticleEmitter::SetMaxParticles(uint32_t num)
{
    maxParticles = num;
    particles.resize(num);
    if (numParticles > num)
        numParticles = num;

    SyncBillboardSet();
}

void ParticleEmitter::SetEmitting(bool enable)
{
    emitting = enable;
}

void ParticleEmitter::SetUpdateInvisible(bool enable)
{
    SetEmitterBit(EB_UPDATEINVISIBLE, enable);
}

void ParticleEmitter::SetAutoRemove(bool enable)
{
    SetEmitterBit(EB_AUTOREMOVE, enable);
}

void ParticleEmitter::SetEmissionTime(float time)
{
    emissionTime = Max(time, 0.0f);
}

void ParticleEmitter::RemoveAllParticles()
{
    numParticles = 0;
    emitAccumulator = 0.0f;
}

void ParticleEmitter::SetEmissionRate(float rate)
{
    emissionRate = Max(rate, 0.0f);
}

void ParticleEmitter::SetShape(EmitterShape shape_)
{
    shape = shape_;
}

void ParticleEmitter::SetShapeSize(const Vector3& size)
{
    shapeSize = size;
}

void ParticleEmitter::SetWorldSpace(bool enable)
{
    if (enable == IsWorldSpace())
        return;

    SetEmitterBit(EB_WORLDSPACE, enable);
    RemoveAllParticles();
    SyncBillboardSet();
}

void ParticleEmitter::SetSortDistance(bool enable)
{
    if (enable == SortDistance())
        return;

    SetEmitterBit(EB_SORTDISTANCE, enable);
    SyncBillboardSet();
}

void ParticleEmitter::SetConstantForce(const Vector3& force)
{
    constantForce = force;
}

void ParticleEmitter::SetDamping(float damping_)
{
    damping = Max(damping_, 0.0f);
}

void ParticleEmitter::SetLifetime(float min, float max)
{
    minLifetime = min;
    maxLifetime = max;
}

void ParticleEmitter::SetSize(const Vector2& min, const Vector2& max)
{
    minSize = min;
    maxSize = max;
}

void ParticleEmitter::SetVelocity(float min, float max)
{
    minVelocity = min;
    maxVelocity = max;
}

void ParticleEmitter::SetDirection(const Vector3& min, const Vector3& max)
{
    minDirection = min;
    maxDirection = max;
}

void ParticleEmitter::SetRotation(float min, float max)
{
    minRotation = min;
    maxRotation = max;
}

void ParticleEmitter::SetRotationSpeed(float min, float max)
{
    minRotationSpeed = min;
    maxRotationSpeed = max;
}

void ParticleEmitter::SetSizeModifyMode(SizeModifyMode mode)
{
    sizeModifyMode = mode;
}

void ParticleEmitter::SetSizeModifier(float modifier)
{
    sizeModifier = modifier;
}

void ParticleEmitter::SetUVs(const std::vector<Vector4>& uvs_)
{
    uvs = uvs_;
    // Existing particles may refer to UV indices that no longer exist
    for (uint32_t i = 0; i < numParticles; ++i)
        particles[i].uvIndex = uvs.empty() ? 0 : particles[i].uvIndex % uvs.size();
}

void ParticleEmitter::AddUV(const Vector4& uv)
{
    uvs.push_back(uv);
}

void ParticleEmitter::SetUVAnimationMode(UVAnimationMode mode)
{
    uvAnimationMode = mode;
}

void ParticleEmitter::SetUVAnimationRate(float rate)
{
    uvAnimationRate = Max(rate, 0.0f);
}

void ParticleEmitter::SetColorKeys(const std::vector<ColorKey>& keys)
{
    colorKeys = keys;
    std::stable_sort(colorKeys.begin(), colorKeys.end(), [](const ColorKey& lhs, const ColorKey& rhs) { return lhs.time < rhs.time; });
}

void ParticleEmitter::AddColorKey(float time, const Color& color)
{
    auto it = std::upper_bound(colorKeys.begin(), colorKeys.end(), time, [](float t, const ColorKey& key) { return t < key.time; });
    colorKeys.insert(it, ColorKey(time, color));
}

void ParticleEmitter::Init()
{
    // Seed the per-emitter random generator differently for each emitter
    randomState = (uint32_t)(((size_t)this) >> 4) ^ (id * 2654435761u);
    if (!randomState)
        randomState = 1;

    SyncBillboardSet();
    SetUpdateMode(UPDATE_WORKER_POST);
}

void ParticleEmitter::PostLoad(const ObjectResolver& /*resolver*/)
{
    SyncBillboardSet();
}

void ParticleEmitter::PostUpdate(uint32_t /*threadIndex*/, float deltaTime)
{
    ZoneScoped;

    BillboardSet* billboardSet = static_cast<BillboardSet*>(scene->drawables[id].Get());
    if (!billboardSet)
        return;

    // Max deltatime is clamped in Scene::Update()

    if (emissionTime > 0.0f)
    {
        emissionTime = Max(emissionTime - deltaTime, 0.0f);
        if (emissionTime == 0.0f)
            emitting = false;
    }

    if (AutoRemove() && !emitting && !numParticles)
    {
        GetNode()->RemoveSelf(); // Safe from worker thread, will be queued and executed in main thread
        return;
    }

    if (!UpdateInvisible() && !billboardSet->IsVisible())
        return;

    // The billboard count can only be changed in the main thread, so clamp to what is available
    uint32_t maxAlive = Min(maxParticles, billboardSet->NumBillboards());
    if (numParticles > maxAlive)
        numParticles = maxAlive;

    if (billboardSet->IsWorldSpace() != IsWorldSpace())
        billboardSet->SetWorldSpace(IsWorldSpace());

    // Update existing particles, remove the dead by swapping the last live particle in place
    float dampingFactor = Max(1.0f - damping * deltaTime, 0.0f);
    float sizeMultiplier = sizeModifyMode == SIZEMOD_MULTIPLY ? deltaTime * (sizeModifier - 1.0f) + 1.0f : 1.0f;
    float sizeAdd = sizeModifyMode == SIZEMOD_ADD ? sizeModifier * deltaTime : 0.0f;

    for (uint32_t i = 0; i < numParticles;)
    {
        Particle& p = particles[i];
        p.time += deltaTime;
        if (p.time >= p.lifetime)
        {
            p = particles[--numParticles];
            continue;
        }

        p.velocity += constantForce * deltaTime;
        p.velocity *= dampingFactor;
        p.position += p.velocity * deltaTime;
        p.rotation += p.rotationSpeed * deltaTime;

        if (sizeModifyMode == SIZEMOD_ADD)
        {
            p.size.x = Max(p.size.x + sizeAdd, 0.0f);
            p.size.y = Max(p.size.y + sizeAdd, 0.0f);
        }
        else
            p.size *= sizeMultiplier;

        ++i;
    }

    // Emit new particles
    if (emitting && emissionRate > 0.0f)
    {
        const Matrix3x4& worldTransform = scene->worldTransforms[id];

        emitAccumulator += emissionRate * deltaTime;
        while (emitAccumulator >= 1.0f)
        {
            emitAccumulator -= 1.0f;
            if (numParticles < maxAlive)
                EmitParticle(worldTransform);
        }
    }
    else
        emitAccumulator = 0.0f;

    // Write billboards
    std::vector<Billboard>& billboards = billboardSet->Billboards();
    bool hasColorKeys = !colorKeys.empty();
    Vector4 defaultUV(0.0f, 0.0f, 1.0f, 1.0f);

    for (uint32_t i = 0; i < numParticles; ++i)
    {
        const Particle& p = particles[i];
        Billboard& bb = billboards[i];

        bb.position = p.position;
        bb.size = p.size;
        bb.rotation = p.rotation;
        bb.color = hasColorKeys ? EvaluateColor(p.time / p.lifetime) : Color::WHITE;
        bb.uv = uvs.empty() ? defaultUV : uvs[EvaluateUVIndex(p)];
        bb.enabled = true;
    }
    for (size_t i = numParticles; i < billboards.size(); ++i)
        billboards[i].enabled = false;

    billboardSet->Update();
}

void ParticleEmitter::EmitParticle(const Matrix3x4& worldTransform)
{
    Vector3 localPos;
    Vector3 outward;

    if (shape == EMITTER_SPHERE)
    {
        // Uniform random point inside unit sphere by rejection sampling
        Vector3 unit;
        float lengthSquared;
        do
        {
            unit = Vector3(RandomRange(-1.0f, 1.0f), RandomRange(-1.0f, 1.0f), RandomRange(-1.0f, 1.0f));
            lengthSquared = unit.LengthSquared();
        } while (lengthSquared > 1.0f);

        localPos = unit * shapeSize * 0.5f;
        outward = unit;
    }
    else
    {
        localPos = Vector3(RandomRange(-0.5f, 0.5f), RandomRange(-0.5f, 0.5f), RandomRange(-0.5f, 0.5f)) * shapeSize;
        outward = localPos;
    }

    Vector3 direction;

    // If direction not specified, use outward dir
    if (minDirection == Vector3::ZERO && maxDirection == Vector3::ZERO)
        direction = outward;
    else
    {
        direction.x = RandomRange(minDirection.x, maxDirection.x);
        direction.y = RandomRange(minDirection.y, maxDirection.y);
        direction.z = RandomRange(minDirection.z, maxDirection.z);
    }

    if (direction.LengthSquared() < M_EPSILON * M_EPSILON)
    {
        float fallbackAngle = RandomFloat() * 360.0f;
        float fallbackAngle2 = RandomFloat() * 360.0f;
        direction = Vector3(Cos(fallbackAngle), -Sin(fallbackAngle), Sin(fallbackAngle2));
    }
    
    direction.Normalize();

    Particle& p = particles[numParticles++];

    if (IsWorldSpace())
    {
        p.position = worldTransform * localPos;
        // Transform direction without translation, renormalize to discard the node scale
        Vector3 worldDir = worldTransform * Vector4(direction, 0.0f);
        direction = worldDir.LengthSquared() > M_EPSILON * M_EPSILON ? worldDir.Normalized() : direction;
    }
    else
        p.position = localPos;

    p.velocity = direction * RandomRange(minVelocity, maxVelocity);
    p.size = minSize.Lerp(maxSize, RandomFloat());
    p.rotation = RandomRange(minRotation, maxRotation);
    p.rotationSpeed = RandomRange(minRotationSpeed, maxRotationSpeed);
    p.time = 0.0f;
    p.lifetime = Max(RandomRange(minLifetime, maxLifetime), M_EPSILON);
    p.uvIndex = (uvAnimationMode == UVANIM_RANDOM && uvs.size() > 1) ? Min((uint32_t)(RandomFloat() * uvs.size()), (uint32_t)uvs.size() - 1) : 0;
}

BillboardSet* ParticleEmitter::GetOrCreateBillboardSet() const
{
    if (!scene)
        return nullptr;

    Node* node = GetNode();
    BillboardSet* ret = node->GetComponent<BillboardSet>();
    if (!ret)
        ret = node->CreateComponent<BillboardSet>();

    return ret;
}

void ParticleEmitter::SyncBillboardSet()
{
    BillboardSet* billboardSet = GetOrCreateBillboardSet();
    billboardSet->SetNumBillboards(maxParticles);
    billboardSet->SetWorldSpace(IsWorldSpace());
    billboardSet->SetSortDistance(SortDistance());
    billboardSet->SetBillboardsTemporary(true);
}

Color ParticleEmitter::EvaluateColor(float t) const
{
    if (t <= colorKeys.front().time)
        return colorKeys.front().color;
    if (t >= colorKeys.back().time)
        return colorKeys.back().color;

    for (size_t i = 1; i < colorKeys.size(); ++i)
    {
        const ColorKey& next = colorKeys[i];
        if (t < next.time)
        {
            const ColorKey& prev = colorKeys[i - 1];
            float span = next.time - prev.time;
            return span > 0.0f ? prev.color.Lerp(next.color, (t - prev.time) / span) : next.color;
        }
    }

    return colorKeys.back().color;
}

uint32_t ParticleEmitter::EvaluateUVIndex(const Particle& p) const
{
    uint32_t numUVs = (uint32_t)uvs.size();
    if (numUVs <= 1)
        return 0;

    switch (uvAnimationMode)
    {
    case UVANIM_LOOP:
        return (uint32_t)(p.time * uvAnimationRate) % numUVs;

    case UVANIM_ONESHOT:
        {
            // With zero rate, stretch the animation over the particle's lifetime
            float frame = uvAnimationRate > 0.0f ? p.time * uvAnimationRate : p.time / p.lifetime * numUVs;
            return Min((uint32_t)frame, numUVs - 1);
        }

    default:
        return Min(p.uvIndex, numUVs - 1);
    }
}

float ParticleEmitter::RandomFloat()
{
    // Xorshift32
    uint32_t x = randomState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    randomState = x;
    // Use the upper 24 bits for a float in [0, 1)
    return (x >> 8) * (1.0f / 16777216.0f);
}

void ParticleEmitter::SetUVsAttr(const JSONValue& value)
{
    std::vector<Vector4> newUVs;
    for (size_t i = 0; i < value.Size(); ++i)
        newUVs.push_back(Vector4(value[i].GetString()));
    SetUVs(newUVs);
}

JSONValue ParticleEmitter::UVsAttr() const
{
    JSONValue ret;
    ret.SetEmptyArray();
    for (auto it = uvs.begin(); it != uvs.end(); ++it)
        ret.Push(it->ToString());
    return ret;
}

void ParticleEmitter::SetColorKeysAttr(const JSONValue& value)
{
    std::vector<ColorKey> newKeys;

    for (size_t i = 0; i < value.Size(); ++i)
    {
        const JSONValue& src = value[i];
        if (src.Size() < 2)
            continue;
        newKeys.push_back(ColorKey((float)src[0].GetNumber(), Color(src[1].GetString())));
    }

    SetColorKeys(newKeys);
}

JSONValue ParticleEmitter::ColorKeysAttr() const
{
    JSONValue ret;
    ret.SetEmptyArray();

    for (auto it = colorKeys.begin(); it != colorKeys.end(); ++it)
    {
        JSONValue key;
        key.Push(it->time);
        key.Push(it->color.ToString());
        ret.Push(key);
    }

    return ret;
}

void ParticleEmitter::SetParticlesAttr(const JSONValue& value)
{
    particles.clear();

    for (size_t i = 0; i < value.Size(); ++i)
    {
        const JSONValue& src = value[i];
        if (src.Size() < 13)
            continue;
        if ((uint32_t)particles.size() >= maxParticles)
            break;

        Particle newParticle;
        newParticle.position = Vector3((float)src[0].GetNumber(), (float)src[1].GetNumber(), (float)src[2].GetNumber());
        newParticle.velocity = Vector3((float)src[3].GetNumber(), (float)src[4].GetNumber(), (float)src[5].GetNumber());
        newParticle.size = Vector2((float)src[6].GetNumber(), (float)src[7].GetNumber());
        newParticle.rotation = (float)src[8].GetNumber();
        newParticle.rotationSpeed = (float)src[9].GetNumber();
        newParticle.time = (float)src[10].GetNumber();
        newParticle.lifetime = (float)src[11].GetNumber();
        newParticle.uvIndex = (uint32_t)src[12].GetNumber();
        particles.push_back(newParticle);
    }

    numParticles = (uint32_t)particles.size();
}

JSONValue ParticleEmitter::ParticlesAttr() const
{
    JSONValue ret;
    ret.SetEmptyArray();
    for (auto it = particles.begin(); it != particles.end(); ++it)
    {
        JSONValue particle;
        particle.Push(it->position.x);
        particle.Push(it->position.y);
        particle.Push(it->position.z);
        particle.Push(it->velocity.x);
        particle.Push(it->velocity.y);
        particle.Push(it->velocity.z);
        particle.Push(it->size.x);
        particle.Push(it->size.y);
        particle.Push(it->rotation);
        particle.Push(it->rotationSpeed);
        particle.Push(it->time);
        particle.Push(it->lifetime);
        particle.Push(it->uvIndex);
        ret.Push(particle);
    }
    return ret;
}
