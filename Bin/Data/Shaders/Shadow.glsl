#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

#else

out vec4 fragColor;

#endif

void vert()
{
    vec3 worldPos = GetWorldPos();
    gl_Position = vec4(worldPos, 1.0) * viewProjMatrix;
}

void frag()
{
    fragColor = vec4(1.0, 1.0, 1.0, 1.0);
}
