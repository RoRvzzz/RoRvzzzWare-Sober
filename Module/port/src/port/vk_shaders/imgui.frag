#version 450 core
layout(location = 0) out vec4 fColor;
layout(set = 0, binding = 0) uniform sampler2D sTexture;
layout(location = 0) in struct { vec4 Color; vec2 UV; } In;
// Specialization constant 0: the swapchain is sRGB, so convert ImGui's sRGB-authored colors to linear.
layout(constant_id = 0) const bool kSrgbTarget = false;
vec3 toLinear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
void main()
{
    vec4 c = In.Color * texture(sTexture, In.UV.st);
    fColor = kSrgbTarget ? vec4(toLinear(c.rgb), c.a) : c;
}
