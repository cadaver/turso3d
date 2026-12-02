#ifdef COMPILEVS

// xy = scale, zw = offset from UI coordinates to clip space
uniform vec4 uiTransform;

in vec2 position;
in vec2 texCoord;
in vec4 color;

out vec2 vTexCoord;
out vec4 vColor;

#else

uniform sampler2D uiTex0;

in vec2 vTexCoord;
in vec4 vColor;
out vec4 fragColor;

#endif

void vert()
{
    vTexCoord = texCoord;
    vColor = color;
    gl_Position = vec4(position * uiTransform.xy + uiTransform.zw, 0.0, 1.0);
}

void frag()
{
    fragColor = vColor * texture(uiTex0, vTexCoord);
}
