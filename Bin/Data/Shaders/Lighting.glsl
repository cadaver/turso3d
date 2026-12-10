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

vec3 GetCameraWorldPos()
{
    return vec3(cameraWorldMatrix[0][3], cameraWorldMatrix[1][3], cameraWorldMatrix[2][3]);
}

ivec3 CalculateClusterPos(vec2 screenPos, float depth)
{
    return ivec3(
        int(screenPos.x * 16.0) * 16,
        int(screenPos.y * 8.0),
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

// Return the directional light shadow factor for a world position (w = depth)
float GetDirLightShadow(vec4 worldPos)
{
    vec4 shadowFade = dirLightShadowFade;
    vec4 shadowParameters = dirLightShadowParameters;

    if (shadowParameters.z < 1.0 && worldPos.w < shadowFade.x)
    {
        // Select the cascade by whether the position is inside its valid UV rect, preferring the near cascade.
        // Outside both, the position is not covered by any shadowcaster
        vec4 shadowPos = vec4(worldPos.xyz, 1.0) * dirLightShadowMatrices[0];
        bool inside = IsInsideShadowRect(shadowPos, dirLightShadowRects[0]);
        if (!inside)
        {
            shadowPos = vec4(worldPos.xyz, 1.0) * dirLightShadowMatrices[1];
            inside = IsInsideShadowRect(shadowPos, dirLightShadowRects[1]);
        }

        if (inside)
        {
            float fade = shadowParameters.z + clamp((worldPos.w - shadowFade.y) * shadowFade.z, 0.0, 1.0);
            return clamp(fade + SampleShadowMap(dirShadowTex8, shadowPos, shadowParameters), 0.0, 1.0);
        }
    }

    return 1.0;
}

void CalculateDirLight(vec4 worldPos, vec3 normal, vec4 matDiffColor, vec4 matSpecColor, inout vec3 diffuseLight, inout vec3 specularLight)
{
    vec3 lightDir = dirLightDirection;
    vec4 lightColor = dirLightColor;

    float NdotL = dot(normal, lightDir);
    if (NdotL <= 0.0)
        return;

    NdotL *= GetDirLightShadow(worldPos);

    diffuseLight += NdotL * lightColor.rgb * matDiffColor.rgb;

    if (lightColor.a > 0.0)
    {
        vec3 eyeVec = GetCameraWorldPos() - worldPos.xyz;
        vec3 halfVec = normalize(normalize(eyeVec) + lightDir);
        float NdotH = dot(normal, halfVec);
        specularLight += NdotL * lightColor.a * matSpecColor.rgb * clamp(pow(NdotH, matSpecColor.a), 0.0, 1.0) * lightColor.rgb;
    }
}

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
float GetLightAttenuation(uint index, vec4 worldPos, vec3 normal, out vec3 lightDir)
{
    vec3 lightPosition = lights[index].position.xyz;
    vec4 lightAttenuation = lights[index].attenuation;

    vec3 lightVec = lightPosition - worldPos.xyz;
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
            atten *= clamp(shadowParameters.z + SampleShadowMap(shadowTex9, vec4(worldPos.xyz, 1.0) * lights[index].shadowMatrix, shadowParameters), 0.0, 1.0);
    }
    else if (shadowParameters.z < 1.0)
        atten *= clamp(shadowParameters.z + SampleShadowMap(shadowTex9, GetPointShadowPos(index, lightVec), shadowParameters), 0.0, 1.0);

    return atten;
}

void CalculateLight(uint index, vec4 worldPos, vec3 normal, vec4 matDiffColor, vec4 matSpecColor, inout vec3 diffuseLight, inout vec3 specularLight)
{
    vec3 lightDir;
    float atten = GetLightAttenuation(index, worldPos, normal, lightDir);
    if (atten <= 0.0)
        return;

    vec4 lightColor = lights[index].color;
    float NdotL = dot(normal, lightDir);

    diffuseLight += atten * NdotL * lightColor.rgb * matDiffColor.rgb;

    if (lightColor.a > 0.0)
    {
        vec3 eyeVec = GetCameraWorldPos() - worldPos.xyz;
        vec3 halfVec = normalize(normalize(eyeVec) + lightDir);
        float NdotH = dot(normal, halfVec);
        specularLight += atten * NdotL * lightColor.a * matSpecColor.rgb * clamp(pow(NdotH, matSpecColor.a), 0.0, 1.0) * lightColor.rgb;
    }
}

void CalculateLighting(vec4 worldPos, vec3 normal, vec2 screenPos, vec4 matDiffColor, vec4 matSpecColor, out vec3 diffuseLight, out vec3 specularLight)
{
    diffuseLight = vec3(matDiffColor.rgb * ambientColor.rgb);
    specularLight = vec3(0.0, 0.0, 0.0);

    CalculateDirLight(worldPos, normal, matDiffColor, matSpecColor, diffuseLight, specularLight);

    ivec3 clusterPos = CalculateClusterPos(screenPos, worldPos.w);
    for (int i = 0; i < 16; ++i)
    {
        uint lightIndex = texelFetch(clusterTex12, clusterPos, 0).r;
        if (lightIndex > 0U)
        {
            CalculateLight(lightIndex, worldPos, normal, matDiffColor, matSpecColor, diffuseLight, specularLight);
            ++clusterPos.x;
        }
        else
            break;
    }
}
