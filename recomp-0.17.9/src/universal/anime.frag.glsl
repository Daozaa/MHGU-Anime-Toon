layout(std140, set = 1, binding = 24) uniform AnimeToonOptions { vec4 animeOptions[5]; };
#define TOON_CUTOFF animeOptions[0][0]
#define TOON_TRANSITION animeOptions[0][1]
#define TOON_LIGHT_LEVEL animeOptions[0][2]
#define TOON_DARK_LEVEL animeOptions[0][3]
#define TOON_RAMP animeOptions[1][0]
#define TOON_LIGHT_YAW animeOptions[1][1]
#define TOON_LIGHT_PITCH animeOptions[1][2]
#define TOON_WARMTH animeOptions[1][3]
#define TOON_RIM animeOptions[2][0]
#define TOON_RIM_WIDTH animeOptions[2][1]
#define TOON_RIM_WARMTH animeOptions[2][2]
#define TOON_SATIN animeOptions[2][3]
#define TOON_SATIN_WIDTH animeOptions[3][0]
#define TOON_BOUNCE animeOptions[3][1]
#define TOON_SATURATION animeOptions[3][2]
#define TOON_ENABLED animeOptions[3][3]
layout(location = 14) in vec3 animeViewPosition;
layout(location = 15) in vec3 animeNormal;

const vec3 lumaCoefficients = vec3(0.2126, 0.7152, 0.0722);

vec3 animeRampColor(float t, int palette) {
    const int samples = animeRamp.length() / 3;
    float position = clamp(t, 0.0, 1.0) * float(samples - 1);
    int left = min(int(position), samples - 2);
    int offset = palette * samples;
    return mix(animeRamp[offset + left], animeRamp[offset + left + 1], position - float(left));
}

vec3 animeTint(vec3 color, float band) {
    int palette = int(round(animeOptions[4].x * 100.0));
    if (palette < 0 || palette >= 3 || TOON_RAMP <= 0.0) return color;
    vec3 sampleColor = animeRampColor(band, palette);
    float sampleLuma = dot(sampleColor, lumaCoefficients);
    if (sampleLuma < 0.02) return color;
    // Keep exposure in the light/shadow controls. The ramp supplies chroma.
    vec3 hue = clamp(sampleColor / sampleLuma, 0.30, 1.65);
    float weight = TOON_RAMP * mix(0.58, 1.0, 4.0 * band * (1.0 - band));
    float inputLuma = dot(color, lumaCoefficients);
    vec3 tinted = color * hue;
    float tintedLuma = dot(tinted, lumaCoefficients);
    if (tintedLuma > 1e-5) tinted *= inputLuma / tintedLuma;
    return mix(color, tinted, weight);
}

vec3 animeShade(vec3 base, vec3 smoothNormal, vec3 viewPosition, vec3 face) {
    if (TOON_ENABLED < 0.005) return base;
    float faceLength = dot(face, face);
    float smoothLength = dot(smoothNormal, smoothNormal);
    float viewLength = dot(viewPosition, viewPosition);
    if (!(viewLength > 1e-8) || !(max(smoothLength, faceLength) > 1e-16)) return base;

    bool smoothSurface = smoothLength > 0.04;
    vec3 normal = smoothSurface ? smoothNormal * inversesqrt(smoothLength)
                               : face * inversesqrt(faceLength);
    vec3 view = -viewPosition * inversesqrt(viewLength);
    if (dot(normal, view) < 0.0) normal = -normal;
    float yaw = radians(TOON_LIGHT_YAW * 100.0);
    float pitch = radians(TOON_LIGHT_PITCH * 100.0);
    vec3 key = vec3(sin(yaw) * cos(pitch), sin(pitch), -cos(yaw) * cos(pitch));
    const vec3 fill = vec3(0.66, -0.38, -0.65);
    const vec3 back = vec3(0.72, 0.58, 0.37);
    float nl = dot(normal, key);
    float fresnel = 1.0 - clamp(dot(normal, view), 0.0, 1.0);

    float cutoff = mix(-0.78, 0.78, TOON_CUTOFF);
    float width = mix(0.008, 0.51, TOON_TRANSITION);
    float band = smoothstep(cutoff - width, cutoff + width, nl);
    // Broad diffuse fill prevents camera-facing skin and light fabrics from falling into a flat dark band.
    float diffuse = clamp(nl * 0.5 + 0.5, 0.0, 1.0);
    float lightMix = mix(band, diffuse, 0.32 * TOON_TRANSITION);
    float bounce = smoothstep(0.02, 0.91, dot(normal, fill)) * (1.0 - band) * TOON_BOUNCE;
    vec3 darkTint = mix(vec3(1.0), vec3(0.97, 0.89, 0.96), TOON_WARMTH);
    vec3 grade = mix(TOON_DARK_LEVEL * darkTint, vec3(TOON_LIGHT_LEVEL), lightMix);
    grade += bounce * vec3(0.22, 0.22, 0.23);
    grade = mix(vec3(1.0), grade, smoothSurface ? 1.0 : 0.72);
    vec3 color = animeTint(base * grade, band);
    vec3 luminance = vec3(dot(color, lumaCoefficients));
    color = mix(luminance, color, TOON_SATURATION);

    float start = mix(0.80, 0.32, TOON_RIM_WIDTH);
    float rimBand = smoothstep(start, min(start + 0.25, 0.98), fresnel);
    float backlight = 0.32 + 0.68 * smoothstep(-0.36, 0.65, dot(normal, back));
    float rim = rimBand * backlight * TOON_RIM * (smoothSurface ? 1.0 : 0.48);
    vec3 rimTint = mix(vec3(0.54, 0.75, 1.0), vec3(1.0, 0.82, 0.62), TOON_RIM_WARMTH);
    vec3 halfVector = key + view;
    halfVector *= inversesqrt(max(dot(halfVector, halfVector), 1e-8));
    float satin = smoothstep(mix(0.98, 0.60, TOON_SATIN_WIDTH), 0.995, dot(normal, halfVector))
                * band * TOON_SATIN;
    vec3 highlights = rimTint * (0.17 * rim) + vec3(1.0, 0.93, 0.82) * (0.06 * satin);
    vec3 headroom = (1.0 - 0.82 * clamp(color, 0.0, 1.0)) * clamp(2.5 * luminance, 0.0, 1.0);
    return max(vec3(0.0), color + highlights * headroom);
}
