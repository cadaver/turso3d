#ifdef COMPILEVS

in vec3 position;
out vec2 vUv;

#else

uniform vec2 depthReconstruct;

uniform sampler2D ssaoTex0;
uniform sampler2D depthTex1;

in vec2 vUv;
out vec4 fragColor;

float GetLinearDepth(float hwDepth)
{
#ifndef ORTHOGRAPHIC
    return depthReconstruct.y / (hwDepth - depthReconstruct.x);
#else
    return hwDepth;
#endif
}

#endif

void vert()
{
    gl_Position = vec4(position, 1.0);
    vUv = vec2(position.xy) * 0.5 + 0.5;
}

void frag()
{
    // Relative depth difference at which a sample's weight has fallen to 1/e
    const float depthTolerance = 0.05;
    const float threshold = 1.0 / 1024.0;

    ivec2 ssaoSize = textureSize(ssaoTex0, 0);
    ivec2 depthSize = textureSize(depthTex1, 0);

    // Depth of this full-resolution pixel
    ivec2 fullTexel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), depthSize - 1);
    float centerDepth = GetLinearDepth(texelFetch(depthTex1, fullTexel, 0).r);
    float invTolerance = 1.0 / (depthTolerance * centerDepth);

    // Position of this pixel in the half-resolution SSAO texture, in texels (texel centers at integer coordinates)
    vec2 halfPos = gl_FragCoord.xy * (vec2(ssaoSize) / vec2(depthSize)) - 0.5;
    ivec2 base = ivec2(floor(halfPos));

    // Bilateral 4x4 blur & upsample: only accept occlusion calculated for surfaces at a similar depth, so that occlusion
    // does not leak across depth discontinuities (e.g. from the background onto a foreground object or vice versa).
    // Spatial weights are uniform so that the 4x4 noise pattern averages out
    float occ = 0.0;
    float totalWeight = 0.0;

    for (int y = -1; y <= 2; ++y)
    {
        for (int x = -1; x <= 2; ++x)
        {
            ivec2 tap = clamp(base + ivec2(x, y), ivec2(0), ssaoSize - 1);
            vec2 aoAndDepth = texelFetch(ssaoTex0, tap, 0).rg;
            float w = exp(-abs(aoAndDepth.g - centerDepth) * invTolerance);
            occ += aoAndDepth.r * w;
            totalWeight += w;
        }
    }

    // If no samples at a matching depth (very thin object), apply no occlusion
    occ = totalWeight > 1.0e-4 ? occ / totalWeight : 0.0;

    if (occ < threshold)
        discard;

    // Final effect is multiplicative
    occ = 1.0 - occ;
    fragColor = vec4(occ, occ, occ, 1.0);
}
