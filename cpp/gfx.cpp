#include "gfx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "rlgl.h"
#include "rng.hpp"

Gfx gfx;

namespace {

// ---------------------------------------------------------------------------
// Shaders
// ---------------------------------------------------------------------------
const char* kLitVS = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;
uniform mat4 mvp; uniform mat4 matModel; uniform mat4 matNormal;
out vec3 fragPos; out vec2 fragUV; out vec3 fragNormal; out vec4 fragColor;
void main() {
    fragPos = vec3(matModel * vec4(vertexPosition, 1.0));
    fragUV = vertexTexCoord;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    fragColor = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
})";

const char* kLitFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0; uniform vec4 colDiffuse;
uniform vec3 sunDir; uniform vec3 sunColor; uniform vec3 ambient;
uniform vec3 fogColor; uniform float fogDensity; uniform vec3 viewPos;
uniform float emissive; uniform float specular;
out vec4 finalColor;
void main() {
    vec4 tex = texture(texture0, fragUV) * colDiffuse * fragColor;
    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 L = normalize(-sunDir);
    vec3 V = normalize(viewPos - fragPos);
    float diff = max(dot(n, L), 0.0);
    float spec = pow(max(dot(n, normalize(L + V)), 0.0), 48.0) * specular;
    vec3 amb = ambient * (0.7 + 0.3 * n.y);
    vec3 col = tex.rgb * (amb + sunColor * diff) + sunColor * spec;
    col = mix(col, tex.rgb, emissive);
    float f = 1.0 - exp(-length(viewPos - fragPos) * fogDensity);
    col = mix(col, fogColor, clamp(f, 0.0, 1.0) * (1.0 - emissive * 0.7));
    finalColor = vec4(col, tex.a);
})";

const char* kSkyFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0;
uniform vec3 viewPos; uniform vec3 skyTop; uniform vec3 skyHorizon; uniform vec3 sunDirSky;
uniform float night; uniform float space;
out vec4 finalColor;
const float PI = 3.14159265;
float hash(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
vec3 stars(vec3 d) {
    vec3 p = d * 350.0, c = floor(p);
    float h = hash(c);
    if (h < 0.965) return vec3(0.0);
    vec3 o = vec3(hash(c + 1.7), hash(c + 3.1), hash(c + 5.3));
    float r = length(p - (c + 0.2 + o * 0.6));
    float b = smoothstep(0.35, 0.0, r) * (h - 0.965) * 28.0;
    return b * mix(vec3(0.75, 0.85, 1.0), vec3(1.0, 0.85, 0.7), o.x);
}
vec3 nebula(vec3 d) {
    float u = atan(d.z, d.x) / (2.0 * PI) + 0.5;
    u = abs(fract(u) * 2.0 - 1.0);             // mirrored, so there is no seam
    float v = 0.5 - asin(clamp(d.y, -1.0, 1.0)) / PI;
    vec3 c = texture(texture0, vec2(u, clamp((v - 0.12) / 0.76, 0.0, 1.0))).rgb;
    float pole = smoothstep(0.0, 0.3, 1.0 - abs(d.y));
    return mix(vec3(0.015, 0.02, 0.045), c, pole);
}
void main() {
    vec3 d = normalize(fragPos - viewPos);
    vec3 toSun = normalize(-sunDirSky);
    float sd = max(dot(d, toSun), 0.0);
    vec3 col;
    if (space > 0.5) {
        col = nebula(d) * 0.7 + stars(d);
        col += vec3(1.0, 0.9, 0.75) * (pow(sd, 900.0) * 3.0 + pow(sd, 40.0) * 0.25);
    } else {
        float t = clamp(d.y * 2.2, 0.0, 1.0);
        col = mix(skyHorizon, skyTop, pow(t, 0.7));
        // Martian sunsets glow blue around the sun
        col += vec3(0.35, 0.45, 0.7) * pow(sd, 12.0) * 0.6 * (1.0 - night);
        col += vec3(1.0, 0.97, 0.9) * smoothstep(0.9993, 0.9997, sd) * (1.0 - night * 0.8);
        vec3 nightSky = nebula(d) * 0.6 + stars(d);
        col = mix(col, nightSky * smoothstep(-0.05, 0.15, d.y) + col * 0.15, night);
        if (d.y < 0.0) col = mix(col, skyHorizon * 0.8, clamp(-d.y * 6.0, 0.0, 1.0));
    }
    finalColor = vec4(col, 1.0);
})";

const char* kPlanetFS = R"(#version 330
in vec3 fragPos; in vec2 fragUV; in vec3 fragNormal; in vec4 fragColor;
uniform sampler2D texture0; uniform vec4 colDiffuse;
uniform vec3 sunDir; uniform vec3 viewPos; uniform float atmo; uniform vec3 atmoColor; uniform float emissive;
out vec4 finalColor;
void main() {
    vec3 n = normalize(fragNormal);
    vec4 tex = texture(texture0, fragUV) * colDiffuse;
    vec3 L = normalize(-sunDir), V = normalize(viewPos - fragPos);
    float nl = dot(n, L);
    float light = smoothstep(-0.12, 0.35, nl);
    vec3 col = tex.rgb * (0.025 + 1.05 * light);
    float rim = pow(1.0 - max(dot(n, V), 0.0), 3.0);
    col += atmoColor * rim * atmo * smoothstep(-0.3, 0.4, nl);
    col = mix(col, tex.rgb, emissive);
    finalColor = vec4(col, 1.0);
})";

void litLocations(Shader& s) {
    s.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s, "mvp");
    s.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(s, "matModel");
    s.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s, "matNormal");
    s.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s, "colDiffuse");
    s.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(s, "texture0");
}

void set3(Shader s, int loc, Vector3 v) { SetShaderValue(s, loc, &v, SHADER_UNIFORM_VEC3); }
void set1(Shader s, int loc, float v) { SetShaderValue(s, loc, &v, SHADER_UNIFORM_FLOAT); }

// ---------------------------------------------------------------------------
// Procedural textures
// ---------------------------------------------------------------------------
// Tileable fBm (wraps every `period` units).
float tileNoise(float x, float y, int period, int oct) {
    float v = 0, a = 0.5f;
    int p = period;
    for (int i = 0; i < oct; ++i) {
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float fx = x - ix, fy = y - iy;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        auto h = [&](int X, int Y) { return hash2(((X % p) + p) % p + i * 1000, ((Y % p) + p) % p); };
        float n = (h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx) * (1 - fy) + (h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx) * fy;
        v += a * n;
        x *= 2; y *= 2; p *= 2; a *= 0.5f;
    }
    return v;
}

Image makeImage(int w, int h, Color (*fn)(float u, float v)) {
    Image img = GenImageColor(w, h, BLACK);
    Color* px = (Color*)img.data;
    // Big textures: share the rows out between all the CPU cores.
    int n = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    std::vector<std::thread> pool;
    for (int t = 0; t < n; ++t)
        pool.emplace_back([=] {
            for (int y = t; y < h; y += n)
                for (int x = 0; x < w; ++x) px[y * w + x] = fn((x + 0.5f) / w, (y + 0.5f) / h);
        });
    for (auto& th : pool) th.join();
    return img;
}

Color sandFn(float u, float v) {
    float n = tileNoise(u * 8, v * 8, 8, 5), d = tileNoise(u * 32, v * 32, 32, 3);
    float ripple = 0.5f + 0.5f * std::sin((u + tileNoise(u * 4, v * 4, 4, 2) * 0.3f) * 2 * PI * 14);
    float k = 0.72f + n * 0.4f + d * 0.12f + ripple * 0.05f;
    if (tileNoise(u * 64, v * 64, 64, 1) > 0.86f) k *= 0.72f;  // pebbles
    return rgba(int(std::min(255.f, 172 * k)), int(std::min(255.f, 92 * k)), int(std::min(255.f, 56 * k)));
}
Color rockFn(float u, float v) {
    float n = tileNoise(u * 6, v * 6, 6, 6), c = tileNoise(u * 20, v * 20, 20, 2);
    float k = 0.55f + n * 0.6f;
    if (c > 0.78f) k *= 0.7f;
    return rgba(int(std::min(255.f, 150 * k)), int(std::min(255.f, 74 * k)), int(std::min(255.f, 48 * k)));
}
Color cliffFn(float u, float v) {
    float strata = 0.5f + 0.5f * std::sin(v * 2 * PI * 7 + tileNoise(u * 4, v * 4, 4, 3) * 4);
    float n = tileNoise(u * 10, v * 10, 10, 4);
    float k = (0.6f + n * 0.5f) * (0.82f + strata * 0.25f);
    return rgba(int(std::min(255.f, 165 * k)), int(std::min(255.f, 80 * k)), int(std::min(255.f, 50 * k)));
}
Color metalFn(float u, float v) {
    float k = 0.8f + tileNoise(u * 16, v * 16, 16, 2) * 0.15f;
    Color c = rgba(int(168 * k), int(170 * k), int(178 * k));
    float pu = std::fmod(u * 4, 1.0f), pv = std::fmod(v * 2, 1.0f);
    if (pu < 0.02f || pv < 0.02f) c = rgba(70, 72, 78);                                  // panel seams
    if (std::fabs(pu - 0.06f) < 0.012f && std::fabs(pv - 0.08f) < 0.025f) c = rgba(210, 212, 220);  // rivets
    if (v > 0.12f && v < 0.17f) c = rgba(214, 110, 38);                                  // orange stripe
    return c;
}
Color glassFn(float u, float v) {
    Color c = rgba(120, 200, 225, 150);
    if (std::fabs(u - v * 0.6f - 0.25f) < 0.03f) c = rgba(230, 250, 255, 200);
    if (u < 0.04f || u > 0.96f || v < 0.04f || v > 0.96f) c = rgba(130, 132, 140, 255);
    return c;
}
Color glowFn(float u, float v) {
    float d = std::hypot(u - 0.5f, v - 0.5f) * 2;
    float a = std::pow(std::max(0.0f, 1 - d), 2.2f);
    return rgba(255, 255, 255, int(a * 255));
}

}  // namespace

// ---------------------------------------------------------------------------
// Meshes
// ---------------------------------------------------------------------------
Mesh buildSphere(int rings, int slices, float (*bump)(Vector3 n, unsigned seed), unsigned seed) {
    Mesh m{};
    int vc = (rings + 1) * (slices + 1);
    m.vertexCount = vc;
    m.triangleCount = rings * slices * 2;
    m.vertices = (float*)MemAlloc(vc * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(vc * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(vc * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    std::vector<Vector3> pos(vc);
    for (int r = 0; r <= rings; ++r) {
        float v = float(r) / rings, theta = v * PI;
        for (int s = 0; s <= slices; ++s) {
            float u = float(s) / slices, phi = u * 2 * PI;
            Vector3 n{std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
            float rad = bump ? bump(n, seed) : 1.0f;
            int i = r * (slices + 1) + s;
            pos[i] = Vector3Scale(n, rad);
            m.texcoords[i * 2] = 1 - u;
            m.texcoords[i * 2 + 1] = v;
        }
    }
    int t = 0;
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < slices; ++s) {
            unsigned short a = r * (slices + 1) + s, b = a + slices + 1;
            m.indices[t++] = a; m.indices[t++] = a + 1; m.indices[t++] = b;
            m.indices[t++] = b; m.indices[t++] = a + 1; m.indices[t++] = b + 1;
        }
    // normals from the (possibly bumpy) surface
    std::vector<Vector3> nrm(vc, Vector3{0, 0, 0});
    for (int i = 0; i < m.triangleCount; ++i) {
        int a = m.indices[i * 3], b = m.indices[i * 3 + 1], c = m.indices[i * 3 + 2];
        Vector3 fn = Vector3CrossProduct(Vector3Subtract(pos[b], pos[a]), Vector3Subtract(pos[c], pos[a]));
        nrm[a] = Vector3Add(nrm[a], fn); nrm[b] = Vector3Add(nrm[b], fn); nrm[c] = Vector3Add(nrm[c], fn);
    }
    for (int i = 0; i < vc; ++i) {
        Vector3 n = Vector3Normalize(nrm[i]);
        if (Vector3Length(nrm[i]) < 1e-6f) n = Vector3Normalize(pos[i]);
        if (Vector3DotProduct(n, pos[i]) < 0) n = Vector3Negate(n);
        m.vertices[i * 3] = pos[i].x; m.vertices[i * 3 + 1] = pos[i].y; m.vertices[i * 3 + 2] = pos[i].z;
        m.normals[i * 3] = n.x; m.normals[i * 3 + 1] = n.y; m.normals[i * 3 + 2] = n.z;
    }
    UploadMesh(&m, false);
    return m;
}

Mesh buildRing(float inner, float outer, int segments) {
    Mesh m{};
    m.vertexCount = (segments + 1) * 2;
    m.triangleCount = segments * 2;
    m.vertices = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    for (int s = 0; s <= segments; ++s) {
        float a = float(s) / segments * 2 * PI;
        for (int k = 0; k < 2; ++k) {
            int i = s * 2 + k;
            float r = k ? outer : inner;
            m.vertices[i * 3] = std::cos(a) * r; m.vertices[i * 3 + 1] = 0; m.vertices[i * 3 + 2] = std::sin(a) * r;
            m.normals[i * 3] = 0; m.normals[i * 3 + 1] = 1; m.normals[i * 3 + 2] = 0;
            m.texcoords[i * 2] = float(k); m.texcoords[i * 2 + 1] = 0.5f;
        }
    }
    int t = 0;
    for (int s = 0; s < segments; ++s) {
        unsigned short a = s * 2;
        m.indices[t++] = a; m.indices[t++] = a + 1; m.indices[t++] = a + 2;
        m.indices[t++] = a + 2; m.indices[t++] = a + 1; m.indices[t++] = a + 3;
    }
    UploadMesh(&m, false);
    return m;
}

Mesh buildRoundCube(float r, int n) {
    // Six subdivided faces; every point is pulled onto a rounded box.
    const Vector3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const Vector3 U[6] = {{0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    const Vector3 V[6] = {{0, 0, 1}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {1, 0, 0}};
    int side = n + 1;
    Mesh m{};
    m.vertexCount = 6 * side * side;
    m.triangleCount = 6 * n * n * 2;
    m.vertices = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals = (float*)MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = (float*)MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    float inner = 0.5f - r;
    int t = 0;
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i) {
                // spread the grid so more rows sit on the rounded edges
                auto warp = [](float s) { float k = s * 2 - 1; return 0.5f * (std::sin(k * PI / 2)); };
                float su = warp(float(i) / n), sv = warp(float(j) / n);
                Vector3 p = Vector3Add(Vector3Add(Vector3Scale(N[f], 0.5f), Vector3Scale(U[f], su)), Vector3Scale(V[f], sv));
                Vector3 c{std::clamp(p.x, -inner, inner), std::clamp(p.y, -inner, inner), std::clamp(p.z, -inner, inner)};
                Vector3 d = Vector3Subtract(p, c);
                Vector3 nn = Vector3Length(d) > 1e-6f ? Vector3Normalize(d) : N[f];
                p = Vector3Add(c, Vector3Scale(nn, r));
                int k = f * side * side + j * side + i;
                m.vertices[k * 3] = p.x; m.vertices[k * 3 + 1] = p.y; m.vertices[k * 3 + 2] = p.z;
                m.normals[k * 3] = nn.x; m.normals[k * 3 + 1] = nn.y; m.normals[k * 3 + 2] = nn.z;
                m.texcoords[k * 2] = float(i) / n; m.texcoords[k * 2 + 1] = float(j) / n;
            }
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                unsigned short a = f * side * side + j * side + i, b = a + 1, c = a + side, d = c + 1;
                m.indices[t++] = a; m.indices[t++] = b; m.indices[t++] = d;
                m.indices[t++] = a; m.indices[t++] = d; m.indices[t++] = c;
            }
    UploadMesh(&m, false);
    return m;
}

Texture2D finishTexture(Image img, bool repeat) {
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_16X);
    SetTextureWrap(t, repeat ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP);
    return t;
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
static bool fileExists(const std::string& p) { return FileExists(p.c_str()); }

bool Gfx::init() {
    // Find the assets folder: next to the program, one level up, or the source tree.
    std::string app = GetApplicationDirectory();
    const char* env = std::getenv("MARTIAN_SEAS_ASSETS");
    std::vector<std::string> tries = {env ? env : "", app + "assets", app + "../assets", app + "../../assets", "assets", "../assets"};
#ifdef MARTIAN_SEAS_SOURCE_ASSETS
    tries.push_back(MARTIAN_SEAS_SOURCE_ASSETS);
#endif
    for (auto& t : tries)
        if (!t.empty() && fileExists(t + "/textures/mars.jpg")) { assets = t; break; }
    if (assets.empty()) {
        TraceLog(LOG_ERROR, "Martian Seas: cannot find the assets folder (set MARTIAN_SEAS_ASSETS)");
        return false;
    }

    lit = LoadShaderFromMemory(kLitVS, kLitFS);
    sky = LoadShaderFromMemory(kLitVS, kSkyFS);
    planet = LoadShaderFromMemory(kLitVS, kPlanetFS);
    litLocations(lit); litLocations(sky); litLocations(planet);
    litSun = GetShaderLocation(lit, "sunDir"); litSunColor = GetShaderLocation(lit, "sunColor");
    litAmbient = GetShaderLocation(lit, "ambient"); litFogColor = GetShaderLocation(lit, "fogColor");
    litFogDensity = GetShaderLocation(lit, "fogDensity"); litViewPos = GetShaderLocation(lit, "viewPos");
    litEmissive = GetShaderLocation(lit, "emissive"); litSpecular = GetShaderLocation(lit, "specular");
    skyViewPos = GetShaderLocation(sky, "viewPos"); skyTop = GetShaderLocation(sky, "skyTop");
    skyHorizon = GetShaderLocation(sky, "skyHorizon"); skySunDir = GetShaderLocation(sky, "sunDirSky");
    skyNight = GetShaderLocation(sky, "night"); skySpace = GetShaderLocation(sky, "space");
    plSunDir = GetShaderLocation(planet, "sunDir"); plViewPos = GetShaderLocation(planet, "viewPos");
    plAtmo = GetShaderLocation(planet, "atmo"); plAtmoColor = GetShaderLocation(planet, "atmoColor");
    plEmissive = GetShaderLocation(planet, "emissive");

    // Your textures
    mars = finishTexture(LoadImage(assetPath("textures/mars.jpg").c_str()), true);
    nebula = finishTexture(LoadImage(assetPath("textures/nebula.jpg").c_str()), false);
    // Generated textures
    sand = finishTexture(makeImage(2048, 2048, sandFn), true);
    rock = finishTexture(makeImage(1024, 1024, rockFn), true);
    cliff = finishTexture(makeImage(1024, 1024, cliffFn), true);
    metal = finishTexture(makeImage(1024, 1024, metalFn), true);
    glass = finishTexture(makeImage(512, 512, glassFn), true);
    glow = finishTexture(makeImage(256, 256, glowFn), false);
    white = finishTexture(GenImageColor(4, 4, WHITE), true);

    cube = buildRoundCube(0.12f, 14);
    cubeSoft = buildRoundCube(0.3f, 16);
    limb = buildRoundCube(0.48f, 18);
    sharpCube = GenMeshCube(1, 1, 1);
    cylinder = GenMeshCylinder(1, 1, 64);
    sphere = buildSphere(96, 192);
    sphereLow = buildSphere(32, 56);

    mat = LoadMaterialDefault();
    mat.shader = lit;
    skyMat = LoadMaterialDefault();
    skyMat.shader = sky;
    skyMat.maps[MATERIAL_MAP_DIFFUSE].texture = nebula;
    planetMat = LoadMaterialDefault();
    planetMat.shader = planet;

    // Fonts are loaded big and drawn smaller, so text stays sharp at any size.
    font = LoadFontEx(assetPath("fonts/DejaVuSans.ttf").c_str(), 96, nullptr, 0);
    bold = LoadFontEx(assetPath("fonts/DejaVuSans-Bold.ttf").c_str(), 96, nullptr, 0);
    GenTextureMipmaps(&font.texture);
    GenTextureMipmaps(&bold.texture);
    SetTextureFilter(font.texture, TEXTURE_FILTER_TRILINEAR);
    SetTextureFilter(bold.texture, TEXTURE_FILTER_TRILINEAR);
    ensureTarget();
    return true;
}

void Gfx::unload() {
    UnloadRenderTexture(target);
    for (Texture2D* t : {&mars, &nebula, &sand, &rock, &cliff, &metal, &glass, &glow, &white}) UnloadTexture(*t);
    UnloadMesh(cube); UnloadMesh(cubeSoft); UnloadMesh(limb); UnloadMesh(sharpCube); UnloadMesh(cylinder); UnloadMesh(sphere); UnloadMesh(sphereLow);
    UnloadShader(lit); UnloadShader(sky); UnloadShader(planet);
    UnloadFont(font); UnloadFont(bold);
}

// ---------------------------------------------------------------------------
// Supersampled frame
// ---------------------------------------------------------------------------
void Gfx::ensureTarget() {
    int w = std::max(1, int(GetScreenWidth() * ssaa)), h = std::max(1, int(GetScreenHeight() * ssaa));
    // Never above 4K-class sizes, so huge windows stay fast.
    float cap = std::min(1.0f, 4096.0f / std::max(w, h));
    w = int(w * cap); h = int(h * cap);
    if (w == targetW && h == targetH && target.id) return;
    if (target.id) UnloadRenderTexture(target);
    target = LoadRenderTexture(w, h);
    SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
    targetW = w; targetH = h;
}

void Gfx::beginScene(Color clear) {
    ensureTarget();  // follows window resizes
    BeginTextureMode(target);
    ClearBackground(clear);
}

void Gfx::endScene() { EndTextureMode(); }

void Gfx::present() {
    Rectangle src{0, 0, float(target.texture.width), -float(target.texture.height)};
    Rectangle dst{0, 0, float(GetScreenWidth()), float(GetScreenHeight())};
    DrawTexturePro(target.texture, src, dst, {0, 0}, 0, WHITE);
}

void Gfx::adaptQuality(float dt) {
    // If frames take too long for a few seconds, draw fewer pixels.
    if (dt > 1.0f / 40) slowTime += dt;
    else slowTime = std::max(0.0f, slowTime - dt * 0.5f);
    if (slowTime > 3 && ssaa > 1.0f) {
        ssaa = std::max(1.0f, ssaa - 0.5f);
        slowTime = 0;
    }
}

void Gfx::applyLight(const SceneLight& L, Vector3 viewPos) {
    set3(lit, litSun, Vector3Normalize(L.sunDir));
    set3(lit, litSunColor, L.sunColor);
    set3(lit, litAmbient, L.ambient);
    set3(lit, litFogColor, L.fogColor);
    set1(lit, litFogDensity, L.fogDensity);
    set3(lit, litViewPos, viewPos);
    set3(planet, plSunDir, Vector3Normalize(L.sunDir));
    set3(planet, plViewPos, viewPos);
}

void Gfx::draw(const Mesh& m, Matrix t, Color c, float emissive, float specular) {
    set1(lit, litEmissive, emissive);
    set1(lit, litSpecular, specular);
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = white;
    mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    DrawMesh(m, mat, t);
}

void Gfx::drawTextured(const Mesh& m, Matrix t, Texture2D tex, Color c, float emissive) {
    set1(lit, litEmissive, emissive);
    set1(lit, litSpecular, 0.08f);
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    DrawMesh(m, mat, t);
}

void Gfx::drawSky(Vector3 cam, const SceneLight& L) {
    set3(sky, skyViewPos, cam);
    set3(sky, skyTop, L.skyTop);
    set3(sky, skyHorizon, L.skyHorizon);
    set3(sky, skySunDir, Vector3Normalize(Vector3Length(L.skySun) > 0 ? L.skySun : L.sunDir));
    set1(sky, skyNight, L.night);
    set1(sky, skySpace, L.space ? 1.0f : 0.0f);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    float r = L.space ? 5000.0f : 400.0f;
    DrawMesh(sphere, skyMat, MatrixMultiply(MatrixScale(r, r, r), MatrixTranslate(cam.x, cam.y, cam.z)));
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------
void Gfx::text(const std::string& s, float x, float y, float size, Color c, bool isBold) const {
    float k = ui();
    DrawTextEx(isBold ? bold : font, s.c_str(), {x * k, y * k}, size * k, size * k * 0.02f, c);
}
float Gfx::textWidth(const std::string& s, float size, bool isBold) const {
    float k = ui();
    return MeasureTextEx(isBold ? bold : font, s.c_str(), size * k, size * k * 0.02f).x / k;
}
void Gfx::textCentered(const std::string& s, float cx, float y, float size, Color c, bool isBold) const {
    text(s, cx - textWidth(s, size, isBold) / 2, y, size, c, isBold);
}
void Gfx::panel(float x, float y, float w, float h, Color c) const {
    float k = ui();
    DrawRectangleRounded({x * k, y * k, w * k, h * k}, 0.18f, 8, c);
}
