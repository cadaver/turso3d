#ifdef COMPILEVS

in vec3 position;
in vec2 texCoord;

out vec2 vTexCoord;

#else

in vec2 vTexCoord;
out vec4 fragColor;

uniform sampler2D diffuseTex0;
uniform vec4 depthParameters; // q, near, far, orthographic

#endif

void vert()
{
    vTexCoord = texCoord;
    gl_Position = vec4(position, 1.0);
}

void frag()
{
    float depth = texture(diffuseTex0, vTexCoord).r;

    // Uncovered pixels
    if (depth > 1.0)
    {
        fragColor = vec4(0.0, 0.0, 0.25, 1.0);
        return;
    }

    float linearDepth;
    if (depthParameters.w > 0.0)
        linearDepth = depth;
    else
    {
        float q = depthParameters.x;
        float viewZ = q * depthParameters.y / max(q - depth, 0.000001);
        linearDepth = viewZ / depthParameters.z;
    }

    float intensity = 1.0 - sqrt(clamp(linearDepth, 0.0, 1.0));
    fragColor = vec4(intensity, intensity, intensity, 1.0);
}
