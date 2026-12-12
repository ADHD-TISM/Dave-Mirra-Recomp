#version 450
// FXAA (antialias = fxaa): fast approximate anti-aliasing after Timothy Lottes' FXAA, one pass at the picture's own
// size. The same shader for OpenGL is in runtime/gfx_gl.c (fxaa_src). The edge's direction comes from the four
// diagonal neighbours' brightness; two or four samples along it are blended, and the wider blend is kept only if it
// stays inside the neighbours' range. The sampler filters linearly; the target is the picture's size, top-left origin.
layout(set = 0, binding = 0) uniform sampler2D tex;
layout(push_constant) uniform Push { vec2 inSize; vec2 outSize; vec2 origin; float con; } pc;
layout(location = 0) out vec4 fragColor;
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
void main() {
  vec2 px = 1.0 / pc.inSize;
  vec2 uv = gl_FragCoord.xy * px;
  vec3 cNW = texture(tex, uv + vec2(-1.0, -1.0) * px).rgb, cNE = texture(tex, uv + vec2(1.0, -1.0) * px).rgb;
  vec3 cSW = texture(tex, uv + vec2(-1.0, 1.0) * px).rgb, cSE = texture(tex, uv + vec2(1.0, 1.0) * px).rgb;
  vec3 cM = texture(tex, uv).rgb;
  float lNW = luma(cNW), lNE = luma(cNE), lSW = luma(cSW), lSE = luma(cSE), lM = luma(cM);
  float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE))), lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
  vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
  float reduce = max((lNW + lNE + lSW + lSE) * (0.25 / 8.0), 1.0 / 128.0);
  float rcpMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
  dir = clamp(dir * rcpMin, vec2(-8.0), vec2(8.0)) * px;
  vec3 a = 0.5 * (texture(tex, uv + dir * (1.0 / 3.0 - 0.5)).rgb + texture(tex, uv + dir * (2.0 / 3.0 - 0.5)).rgb);
  vec3 b = a * 0.5 + 0.25 * (texture(tex, uv - dir * 0.5).rgb + texture(tex, uv + dir * 0.5).rgb);
  float lB = luma(b);
  fragColor = vec4((lB < lMin || lB > lMax) ? a : b, 1.0);
}
