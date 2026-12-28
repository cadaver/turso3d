#ifdef COMPILEVS

in vec3 position;
out vec2 vUv;

#else

uniform vec2 noiseInvSize;
uniform vec2 screenInvSize;
uniform vec4 frustumSize;
uniform vec4 aoParameters;
uniform vec2 depthReconstruct;

uniform sampler2D depthTex0;
uniform sampler2D normalTex1;
uniform sampler2D noiseTex2;

in vec2 vUv;
out vec4 fragColor;

// Full-resolution size of the depth & normal buffers
ivec2 screenSize;

float GetLinearDepth(float hwDepth)
{
#ifndef ORTHOGRAPHIC
    return depthReconstruct.y / (hwDepth - depthReconstruct.x);
#else
    return hwDepth;
#endif
}

// Depth and normals are fetched from exact texels instead of using the (bilinear) samplers: interpolating hardware depth
// or normals across a silhouette would reconstruct a position floating between the foreground and background surfaces,
// which leads to wrong occlusion (bright or dark halos) on the edges
ivec2 UvToTexel(vec2 uv)
{
    return clamp(ivec2(uv * vec2(screenSize)), ivec2(0), screenSize - 1);
}

vec2 TexelToUv(ivec2 texel)
{
    return (vec2(texel) + 0.5) * screenInvSize;
}

float FetchDepth(ivec2 texel)
{
    return GetLinearDepth(texelFetch(depthTex0, texel, 0).r);
}

vec3 FetchNormal(ivec2 texel)
{
    return texelFetch(normalTex1, texel, 0).rgb * 2.0 - 1.0;
}

float SampleDepth(vec2 uv)
{
    return GetLinearDepth(texture(depthTex0, uv).r);
}

vec3 GetPosition(float depth, vec2 uv)
{
#ifndef ORTHOGRAPHIC
    vec3 pos = vec3((uv * 2.0 - 1.0) * frustumSize.xy, frustumSize.z) * depth;
#else
    vec3 pos = vec3((uv * 2.0 - 1.0) * frustumSize.xy, frustumSize.z * depth);
#endif
    return pos;
}

vec3 GetPosition(ivec2 texel)
{
    return GetPosition(FetchDepth(texel), TexelToUv(texel));
}

vec3 GetPositionSmoothDepth(vec2 uv)
{
    return GetPosition(SampleDepth(uv), uv);
}

float DoAmbientOcclusion(vec2 uv, vec2 offs, vec3 pos, vec3 n)
{
    offs.x *= frustumSize.w;
    vec3 diff = GetPositionSmoothDepth(uv + offs) - pos;
    vec3 v = normalize(diff);
    return dot(v, n) * clamp(1.0 - abs(diff.z) * aoParameters.y, 0.0, 1.0);
}

#endif

void vert()
{
    gl_Position = vec4(position, 1.0);
    vUv = vec2(position.xy) * 0.5 + 0.5;
}

void frag()
{
    screenSize = textureSize(depthTex0, 0);

    // Pick one exact full-resolution texel for this half-resolution pixel, and use its center as the sampling origin
    ivec2 centerTexel = UvToTexel(vUv);
    vec2 uv = TexelToUv(centerTexel);

    float depth = FetchDepth(centerTexel);
    vec3 pos = GetPosition(depth, uv);

#ifndef ORTHOGRAPHIC
    float rad = min(aoParameters.x / pos.z, aoParameters.w);
#else
    float rad = min(aoParameters.x / frustumSize.x, aoParameters.w);
#endif

    float ao = 0.0;
    float radThreshold = 6.0 * screenInvSize.x;

    if (rad > radThreshold)
    {
        vec2 rand = texture(noiseTex2, vUv * noiseInvSize).rg * 2.0 - 1.0;
        vec3 normal = FetchNormal(centerTexel);

        vec2 vec[4] = vec2[](
            vec2(1,0),
            vec2(-1,0),
            vec2(0,1),
            vec2(0,-1)
        );

        int iterations = 4;

        for (int i = 0; i < iterations; ++i)
        {
            vec2 coord1 = reflect(vec[i], rand) * rad;
            vec2 coord2 = vec2(coord1.x * 0.707 - coord1.y * 0.707, coord1.x * 0.707 + coord1.y * 0.707);

            ao += DoAmbientOcclusion(uv, coord1 * 0.5, pos, normal);
            ao += DoAmbientOcclusion(uv, coord2, pos, normal);
        }

        // Distance fade to prevent low resolution flicker artifacts
        float mul = clamp((rad / radThreshold) - 1.0, 0.0, 1.0);
        ao *= mul;
    }

    // Store also the linear depth the occlusion was calculated for, so that the blur / upsample can be depth-aware
    fragColor = vec4(clamp(ao * aoParameters.z, 0.0, 1.0), depth, 0.0, 1.0);
}
