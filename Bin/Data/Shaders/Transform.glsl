in vec3 position;
in vec3 normal;
in vec2 texCoord;
in vec2 texCoord1; // Billboard size
in vec4 tangent;

#if defined(SKINNED_INSTANCED)
// Skin matrices of all instanced skinned models are in a texture buffer, 3 texels (rows) per matrix.
// Per-instance data holds the index of the model's first skin matrix
in vec4 texCoord3;
in vec4 blendWeights;
in vec4 blendIndices;
uniform samplerBuffer skinMatrixBuffer13;

mat3x4 GetSkinMatrix(int index)
{
    int texel = index * 3;
    return mat3x4(texelFetch(skinMatrixBuffer13, texel), texelFetch(skinMatrixBuffer13, texel + 1), texelFetch(skinMatrixBuffer13, texel + 2));
}

mat3x4 GetWorldMatrix()
{
    ivec4 indices = ivec4(blendIndices) + ivec4(int(texCoord3.x));
    return GetSkinMatrix(indices.x) * blendWeights.x + GetSkinMatrix(indices.y) * blendWeights.y +
           GetSkinMatrix(indices.z) * blendWeights.z + GetSkinMatrix(indices.w) * blendWeights.w;
}
#elif defined(INSTANCED)
in vec4 texCoord3;
in vec4 texCoord4;
in vec4 texCoord5;

mat3x4 GetWorldMatrix()
{
    return mat3x4(texCoord3, texCoord4, texCoord5);
}
#elif defined(SKINNED)
in vec4 blendWeights;
in vec4 blendIndices;

mat3x4 GetWorldMatrix()
{
    ivec4 indices = ivec4(blendIndices);
    return skinMatrices[indices.x] * blendWeights.x + skinMatrices[indices.y] * blendWeights.y +
           skinMatrices[indices.z] * blendWeights.z + skinMatrices[indices.w] * blendWeights.w;
}
#else
uniform mat3x4 worldMatrix;

mat3x4 GetWorldMatrix()
{
    return worldMatrix;
}
#endif

#ifndef BILLBOARD
vec3 GetWorldPos()
{
    return vec4(position, 1.0) * GetWorldMatrix();
}

vec3 GetWorldNormal()
{
    return normalize(vec4(normal, 0.0) * GetWorldMatrix());
}

vec3 GetWorldTangent()
{
    return normalize(vec4(tangent.xyz, 0.0) * GetWorldMatrix());
}
#else
// Billboard positions are already in world space, so that billboard sets with the same material can be drawn together
vec3 GetWorldPos()
{
    return position + vec4(texCoord1.x, texCoord1.y, 0.0, 0.0) * cameraWorldMatrix;
}

vec3 GetWorldNormal()
{
    return vec3(-cameraWorldMatrix[0][2], -cameraWorldMatrix[1][2], -cameraWorldMatrix[2][2]);
}

vec3 GetWorldTangent()
{
    return vec3(-cameraWorldMatrix[0][1], -cameraWorldMatrix[1][1], -cameraWorldMatrix[2][1]);
}
#endif

// Lighting is calculated in view space
vec3 WorldToViewPos(vec3 worldPos)
{
    return vec4(worldPos, 1.0) * viewMatrix;
}

vec3 WorldToViewDir(vec3 worldDir)
{
    return vec4(worldDir, 0.0) * viewMatrix;
}

float CalculateDepth(vec4 outPos)
{
    return dot(depthParameters.zw, outPos.zw);
}
