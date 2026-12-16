#ifndef GL_ES
uniform sampler2DShadow dirShadowTex8;
uniform sampler2DShadow shadowTex9;
uniform samplerCube faceSelectionTex10;
uniform samplerCube faceSelectionTex11;
uniform usampler3D clusterTex12;
#else
uniform highp sampler2DShadow dirShadowTex8;
uniform highp sampler2DShadow shadowTex9;
uniform highp samplerCube faceSelectionTex10;
uniform highp samplerCube faceSelectionTex11;
uniform highp usampler3D clusterTex12;
#endif

// Return the light cluster texel for the current fragment. X & Y are derived from the fragment's position in the viewport,
// and X is multiplied by the max. number of lights per cluster, as the lights of a cluster are stored sequentially along X
ivec3 CalculateClusterPos(float depth)
{
    ivec2 clusterXY = ivec2(gl_FragCoord.xy * clusterScreenParams.xy + clusterScreenParams.zw);
    return ivec3(
        clusterXY.x * 16,
        clusterXY.y,
        int(sqrt(depth) * 8.0)
    );
}

#ifndef GL_ES
float SampleShadowMap(sampler2DShadow shadowTex, vec4 shadowPos, vec4 parameters)
#else
float SampleShadowMap(highp sampler2DShadow shadowTex, vec4 shadowPos, vec4 parameters)
#endif
{
#ifdef HQSHADOW
    vec4 offsets1 = vec4(2.0 * parameters.xy * shadowPos.w, 0.0, 0.0);
    vec4 offsets2 = vec4(2.0 * parameters.x * shadowPos.w, -2.0 * parameters.y * shadowPos.w, 0.0, 0.0);
    vec4 offsets3 = vec4(2.0 * parameters.x * shadowPos.w, 0.0, 0.0, 0.0);
    vec4 offsets4 = vec4(0.0, 2.0 * parameters.y * shadowPos.w, 0.0, 0.0);

    return smoothstep(0.0, 1.0, (
        textureProjLod(shadowTex, shadowPos, 0.0) +
        textureProjLod(shadowTex, shadowPos + offsets1, 0.0) +
        textureProjLod(shadowTex, shadowPos - offsets1, 0.0) +
        textureProjLod(shadowTex, shadowPos + offsets2, 0.0) +
        textureProjLod(shadowTex, shadowPos - offsets2, 0.0) +
        textureProjLod(shadowTex, shadowPos + offsets3, 0.0) +
        textureProjLod(shadowTex, shadowPos - offsets3, 0.0) +
        textureProjLod(shadowTex, shadowPos + offsets4, 0.0) +
        textureProjLod(shadowTex, shadowPos - offsets4, 0.0)
    ) * 0.1111);
#else
    vec4 offsets1 = vec4(parameters.xy * shadowPos.w, 0.0, 0.0);
    vec4 offsets2 = vec4(parameters.x * shadowPos.w, -parameters.y * shadowPos.w, 0.0, 0.0);

    return (
        textureProjLod(shadowTex, shadowPos + offsets1, 0.0) +
        textureProjLod(shadowTex, shadowPos - offsets1, 0.0) +
        textureProjLod(shadowTex, shadowPos + offsets2, 0.0) +
        textureProjLod(shadowTex, shadowPos - offsets2, 0.0)
    ) * 0.25;
#endif
}

bool IsInsideShadowRect(vec4 shadowPos, vec4 rect)
{
    // Positions beyond the shadow camera's far clip may have shadowcasters in front of them that were not rendered
    return all(greaterThanEqual(shadowPos.xy, rect.xy)) && all(lessThanEqual(shadowPos.xy, rect.zw)) && shadowPos.z <= 1.0;
}

// Return the directional light shadow factor for a view space position (w = depth)
float GetDirLightShadow(vec4 viewPos)
{
    vec4 shadowFade = dirLightShadowFade;
    vec4 shadowParameters = dirLightShadowParameters;

    if (shadowParameters.z < 1.0 && viewPos.w < shadowFade.x)
    {
        // Select the cascade by whether the position is inside its valid UV rect, preferring the near cascade.
        vec4 shadowPos = vec4(viewPos.xyz, 1.0) * dirLightShadowMatrices[0];
        bool inside = IsInsideShadowRect(shadowPos, dirLightShadowRects[0]);
        if (!inside)
            shadowPos = vec4(viewPos.xyz, 1.0) * dirLightShadowMatrices[1];

        float fade = shadowParameters.z + clamp((viewPos.w - shadowFade.y) * shadowFade.z, 0.0, 1.0);
        return clamp(fade + SampleShadowMap(dirShadowTex8, shadowPos, shadowParameters), 0.0, 1.0);
    }

    return 1.0;
}

void CalculateDirLight(vec4 viewPos, vec3 normal, vec3 viewDir, vec4 matDiffColor, vec4 matSpecColor, inout vec3 diffuseLight, inout vec3 specularLight)
{
    vec3 lightDir = dirLightDirection;
    vec4 lightColor = dirLightColor;

    float NdotL = dot(normal, lightDir);
    if (NdotL <= 0.0)
        return;

    NdotL *= GetDirLightShadow(viewPos);

    diffuseLight += NdotL * lightColor.rgb * matDiffColor.rgb;

    if (lightColor.a > 0.0)
    {
        vec3 halfVec = normalize(viewDir + lightDir);
        float NdotH = dot(normal, halfVec);
        specularLight += NdotL * lightColor.a * matSpecColor.rgb * clamp(pow(NdotH, matSpecColor.a), 0.0, 1.0) * lightColor.rgb;
    }
}

// The point light shadow faces are aligned to world axes, so the light vector must be in world space
vec4 GetPointShadowPos(uint index, vec3 lightVec)
{
    vec4 pointParameters = lights[index].shadowMatrix[0];
    vec4 pointParameters2 = lights[index].shadowMatrix[1];
    float zoom = pointParameters2.x;
    float q = pointParameters2.y;
    float r = pointParameters2.z;

    vec3 axis = textureLod(faceSelectionTex10, lightVec, 0.0).xyz;
    vec4 adjust = textureLod(faceSelectionTex11, lightVec, 0.0);
    float depth = abs(dot(lightVec, axis));
    vec3 normLightVec = (lightVec / depth) * zoom;
    vec2 coords = vec2(dot(normLightVec.zxx, axis), dot(normLightVec.yzy, axis)) * adjust.xy + adjust.zw;
    return vec4(coords * pointParameters.xy + pointParameters.zw, q + r / depth, 1.0);
}

// Return the attenuation of a point or spot light, including spot cone and shadow, and the direction to the light. Zero if the light does not reach or faces away
float GetLightAttenuation(uint index, vec4 viewPos, vec3 normal, out vec3 lightDir)
{
    vec3 lightPosition = lights[index].position.xyz;
    vec4 lightAttenuation = lights[index].attenuation;

    vec3 lightVec = lightPosition - viewPos.xyz;
    vec3 scaledLightVec = lightVec * lightAttenuation.x;
    lightDir = normalize(lightVec);
    float atten = 1.0 - dot(scaledLightVec, scaledLightVec);

    if (atten <= 0.0 || dot(normal, lightDir) <= 0.0)
        return 0.0;

    vec4 shadowParameters = lights[index].shadowParameters;

    if (lightAttenuation.y > 0.0)
    {
        vec3 lightSpotDirection = lights[index].direction.xyz;
        float spotEffect = dot(lightDir, lightSpotDirection);
        float spotAtten = (spotEffect - lightAttenuation.y) * lightAttenuation.z;
        if (spotAtten <= 0.0)
            return 0.0;

        atten *= spotAtten;

        if (shadowParameters.z < 1.0)
            atten *= clamp(shadowParameters.z + SampleShadowMap(shadowTex9, vec4(viewPos.xyz, 1.0) * lights[index].shadowMatrix, shadowParameters), 0.0, 1.0);
    }
    else if (shadowParameters.z < 1.0)
    {
        vec3 worldLightVec = vec4(lightVec, 0.0) * cameraWorldMatrix;
        atten *= clamp(shadowParameters.z + SampleShadowMap(shadowTex9, GetPointShadowPos(index, worldLightVec), shadowParameters), 0.0, 1.0);
    }

    return atten;
}

void CalculateLight(uint index, vec4 viewPos, vec3 normal, vec3 viewDir, vec4 matDiffColor, vec4 matSpecColor, inout vec3 diffuseLight, inout vec3 specularLight)
{
    vec3 lightDir;
    float atten = GetLightAttenuation(index, viewPos, normal, lightDir);
    if (atten <= 0.0)
        return;

    vec4 lightColor = lights[index].color;
    float NdotL = dot(normal, lightDir);

    diffuseLight += atten * NdotL * lightColor.rgb * matDiffColor.rgb;

    if (lightColor.a > 0.0)
    {
        vec3 halfVec = normalize(viewDir + lightDir);
        float NdotH = dot(normal, halfVec);
        specularLight += atten * NdotL * lightColor.a * matSpecColor.rgb * clamp(pow(NdotH, matSpecColor.a), 0.0, 1.0) * lightColor.rgb;
    }
}

// Calculate lighting for a view space position (w = depth) and normal
void CalculateLighting(vec4 viewPos, vec3 normal, vec4 matDiffColor, vec4 matSpecColor, out vec3 diffuseLight, out vec3 specularLight)
{
    diffuseLight = vec3(matDiffColor.rgb * ambientColor.rgb);
    specularLight = vec3(0.0, 0.0, 0.0);

    // The camera is at the view space origin
    vec3 viewDir = normalize(-viewPos.xyz);

    CalculateDirLight(viewPos, normal, viewDir, matDiffColor, matSpecColor, diffuseLight, specularLight);

    ivec3 clusterPos = CalculateClusterPos(viewPos.w);
    for (int i = 0; i < 16; ++i)
    {
        uint lightIndex = texelFetch(clusterTex12, clusterPos, 0).r;
        if (lightIndex > 0U)
        {
            CalculateLight(lightIndex, viewPos, normal, viewDir, matDiffColor, matSpecColor, diffuseLight, specularLight);
            ++clusterPos.x;
        }
        else
            break;
    }
}
