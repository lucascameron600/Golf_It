#include "golf_render.h"
#include "parseobj.h"
#include <iostream>
#include <cmath>
#include <algorithm>
#include <random>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

// The line every shader starts with. Desktop OpenGL 3.3 and the browser's WebGL 2
// speak nearly the same shader language, but each wants its own #version line
// (WebGL insists it's the very first line) and WebGL also needs a precision.
#ifdef __EMSCRIPTEN__
#define SHADER_VERSION "#version 300 es\nprecision highp float;\n"
#else
#define SHADER_VERSION "#version 330 core\n"
#endif

// Same MVP vertex shader as the sandbox, but it also passes the world position on.
static const char* golfVertexSrc = SHADER_VERSION R"glsl(
layout (location = 0) in vec3 aPos;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
out vec3 worldPos;
void main()
{
    vec4 world = model * vec4(aPos, 1.0);
    worldPos = world.xyz;
    gl_Position = projection * view * world;
}
)glsl";

// Simple lighting without needing normals in the mesh: dFdx/dFdy give how the
// world position changes across neighbouring pixels, and their cross product
// is the surface direction (flat shading, one shade per triangle). This is
// also what makes slopes visible: tilted ground gets a different shade.
// Haze: the farther a pixel is, the more it fades to the sky's horizon color
// (brighter toward the sun), so the land melts into the sky. haze = 0 turns it
// off, and with the default light and tint a round looks just as it always has.
static const char* golfFragmentSrc = SHADER_VERSION R"glsl(
in vec3 worldPos;
out vec4 FragColor;
uniform vec4 inputColor;
uniform vec3 lightDir;
uniform vec3 lightTint;
uniform vec3 eyePos;
uniform vec3 hazeColor;
uniform float haze;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform float clearRadius;
void main()
{
    vec3 normal = normalize(cross(dFdx(worldPos), dFdy(worldPos)));
    vec3 toPixel = worldPos - eyePos;
    float dist = length(toPixel);
    // (trees) nothing this close to the camera, so a tree can't block the view.
    // The last 3 m thin out in a speckle rather than ending in a hard edge
    if (dist < clearRadius) {
        float speckle = fract(sin(dot(floor(gl_FragCoord.xy), vec2(12.9898, 78.233))) * 43758.5453);
        if (speckle < (clearRadius - dist) / 3.0) discard;
    }
    float light = 0.45 + 0.55 * max(dot(normal, lightDir), 0.0);
    vec3 color = inputColor.rgb * light * lightTint;
    float d = dist * haze;
    vec3 hazeHere = hazeColor + sunColor * pow(max(dot(toPixel / max(dist, 0.001), sunDir), 0.0), 6.0) * 0.35;
    color = mix(color, hazeHere, 1.0 - exp(-d * d));
    FragColor = vec4(color, inputColor.a);
}
)glsl";

// The sky. The triangle sits right on the screen; each pixel turns its screen
// position back into a direction in the world (through the inverse camera), so
// the horizon and sun stay put as the camera moves. Below the horizon it's the
// haze color, which is where far-away ground fades to.
static const char* skyVertexSrc = SHADER_VERSION R"glsl(
layout (location = 0) in vec3 aPos;
out vec2 ndc;
void main()
{
    ndc = aPos.xy;
    gl_Position = vec4(aPos.xy, 0.0, 1.0);
}
)glsl";

static const char* skyFragmentSrc = SHADER_VERSION R"glsl(
in vec2 ndc;
out vec4 FragColor;
uniform mat4 invViewProj;
uniform vec3 sunDir;
uniform vec3 zenith;
uniform vec3 horizon;
uniform vec3 sunColor;
void main()
{
    vec4 nearP = invViewProj * vec4(ndc, -1.0, 1.0);
    vec4 farP = invViewProj * vec4(ndc, 1.0, 1.0);
    vec3 dir = normalize(farP.xyz / farP.w - nearP.xyz / nearP.w);
    vec3 sky = mix(horizon, zenith, pow(max(dir.y, 0.0), 0.4));
    float s = max(dot(dir, sunDir), 0.0);
    sky += sunColor * (pow(s, 6.0) * 0.35 + pow(s, 80.0) * 0.6);          // glow around the sun
    sky = mix(sky, vec3(1.0, 0.96, 0.86), smoothstep(0.9986, 0.9991, s));  // the sun itself
    FragColor = vec4(sky, 1.0);
}
)glsl";

// ---------- Mesh ----------

void Mesh::upload(const std::vector<GLfloat>& positions) {
    release();
    vertexCount = (int)positions.size() / 3;
    if (vertexCount == 0) return;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, positions.size() * sizeof(GLfloat), positions.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);
}

void Mesh::draw() const {
    if (vertexCount == 0) return;
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
}

void Mesh::release() {
    if (vao) glDeleteVertexArrays(1, &vao);
    if (vbo) glDeleteBuffers(1, &vbo);
    vao = vbo = 0;
    vertexCount = 0;
}

// ---------- geometry helpers ----------

static void pushVertex(std::vector<GLfloat>& v, glm::vec3 p) {
    v.push_back(p.x); v.push_back(p.y); v.push_back(p.z);
}

// two triangles for the quad a-b-c-d
static void pushQuad(std::vector<GLfloat>& v, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
    pushVertex(v, a); pushVertex(v, b); pushVertex(v, c);
    pushVertex(v, a); pushVertex(v, c); pushVertex(v, d);
}

// an axis-aligned box as 12 triangles
static void pushBox(std::vector<GLfloat>& v, glm::vec3 lo, glm::vec3 hi) {
    glm::vec3 p[8];
    for (int i = 0; i < 8; ++i)
        p[i] = glm::vec3((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
    pushQuad(v, p[0], p[1], p[3], p[2]);  // -z face
    pushQuad(v, p[4], p[5], p[7], p[6]);  // +z
    pushQuad(v, p[0], p[4], p[6], p[2]);  // -x
    pushQuad(v, p[1], p[5], p[7], p[3]);  // +x
    pushQuad(v, p[2], p[3], p[7], p[6]);  // top
    pushQuad(v, p[0], p[1], p[5], p[4]);  // bottom
}

// A wall piece along the edge a -> b whose top and bottom follow the ground
// (heights ha, hb at each end), `out` is the direction away from the green.
static void pushSlopedWall(std::vector<GLfloat>& v, glm::vec2 a, glm::vec2 b, float ha, float hb, glm::vec2 out) {
    const float up = 1.0f, down = 0.6f;
    glm::vec3 ib(a.x, ha - down, a.y), it(a.x, ha + up, a.y);          // inner side at a
    glm::vec3 jb(b.x, hb - down, b.y), jt(b.x, hb + up, b.y);          // inner side at b
    glm::vec3 o(out.x, 0.0f, out.y);
    pushQuad(v, ib, jb, jt, it);                    // face toward the green
    pushQuad(v, ib + o, jb + o, jt + o, it + o);    // outside face
    pushQuad(v, it, jt, jt + o, it + o);            // top
    pushQuad(v, ib, it, it + o, ib + o);            // end at a
    pushQuad(v, jb, jt, jt + o, jb + o);            // end at b
}

// A low-poly ball (an icosahedron, each face split in 4 once): with the flat
// shading every face shows, which gives trees and clouds a faceted, stylized look.
static void pushBlob(std::vector<GLfloat>& v, glm::vec3 center, glm::vec3 radii) {
    const float t = 1.6180340f;  // golden ratio
    const glm::vec3 p[12] = { {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
                              {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1} };
    const int f[20][3] = { {0,11,5}, {0,5,1}, {0,1,7}, {0,7,10}, {0,10,11}, {1,5,9}, {5,11,4}, {11,10,2},
                           {10,7,6}, {7,1,8}, {3,9,4}, {3,4,2}, {3,2,6}, {3,6,8}, {3,8,9}, {4,9,5},
                           {2,4,11}, {6,2,10}, {8,6,7}, {9,8,1} };
    auto put = [&](glm::vec3 q) { pushVertex(v, center + glm::normalize(q) * radii); };
    for (const auto& tri : f) {
        glm::vec3 a = p[tri[0]], b = p[tri[1]], c = p[tri[2]];
        glm::vec3 ab = (a + b) * 0.5f, bc = (b + c) * 0.5f, ca = (c + a) * 0.5f;
        put(a); put(ab); put(ca);
        put(ab); put(b); put(bc);
        put(ca); put(bc); put(c);
        put(ab); put(bc); put(ca);
    }
}

// a cone standing on the ground at `base`, with a few flat sides (a pine tree's layers)
static void pushCone(std::vector<GLfloat>& v, glm::vec3 base, float radius, float height, float turn) {
    const int sides = 7;
    glm::vec3 tip = base + glm::vec3(0, height, 0);
    for (int i = 0; i < sides; ++i) {
        float a0 = turn + 6.2831853f * i / sides, a1 = turn + 6.2831853f * (i + 1) / sides;
        glm::vec3 p0 = base + glm::vec3(std::cos(a0), 0, std::sin(a0)) * radius;
        glm::vec3 p1 = base + glm::vec3(std::cos(a1), 0, std::sin(a1)) * radius;
        pushVertex(v, p0); pushVertex(v, p1); pushVertex(v, tip);   // side
        pushVertex(v, p0); pushVertex(v, base); pushVertex(v, p1);  // underside
    }
}

// ---------- setup ----------

bool GolfRenderer::init() {
    auto compile = [](GLenum type, const char* src) {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, NULL);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024];
            glGetShaderInfoLog(s, sizeof(log), NULL, log);
            std::cout << "Golf shader error:\n" << log << std::endl;
        }
        return s;
    };
    auto link = [&](const char* vertexSrc, const char* fragmentSrc) {
        GLuint vs = compile(GL_VERTEX_SHADER, vertexSrc);
        GLuint fs = compile(GL_FRAGMENT_SHADER, fragmentSrc);
        GLuint program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        glDeleteShader(vs);
        glDeleteShader(fs);
        return program;
    };
    shader = link(golfVertexSrc, golfFragmentSrc);
    modelLoc = glGetUniformLocation(shader, "model");
    colorLoc = glGetUniformLocation(shader, "inputColor");
    lightDirLoc = glGetUniformLocation(shader, "lightDir");
    lightTintLoc = glGetUniformLocation(shader, "lightTint");
    eyeLoc = glGetUniformLocation(shader, "eyePos");
    hazeColorLoc = glGetUniformLocation(shader, "hazeColor");
    hazeLoc = glGetUniformLocation(shader, "haze");
    sunDirLoc = glGetUniformLocation(shader, "sunDir");
    sunColorLoc = glGetUniformLocation(shader, "sunColor");
    clearRadiusLoc = glGetUniformLocation(shader, "clearRadius");

    skyShader = link(skyVertexSrc, skyFragmentSrc);
    skyTriangle.upload({ -1.0f, -1.0f, 0.0f,  3.0f, -1.0f, 0.0f,  -1.0f, 3.0f, 0.0f });

    std::vector<GLfloat> sphereVerts = parseOBJForSphereVerticies();
    if (sphereVerts.empty()) return false;
    sphere.upload(sphereVerts);

    std::vector<GLfloat> cubeVerts;
    pushBox(cubeVerts, glm::vec3(0.0f), glm::vec3(1.0f));  // unit cube, scaled when drawn
    cube.upload(cubeVerts);
    return true;
}

// Build the ground and walls for the current hole (runs once per hole).
void GolfRenderer::buildHole(const GolfGame& game) {
    const Hole& h = game.hole();
    auto H = [&](float x, float z) { return game.groundHeight(x, z); };

    // bounding box of all the greens
    glm::vec2 lo(1e9f), hi(-1e9f);
    for (const Rect& r : h.greens) { lo = glm::min(lo, r.min); hi = glm::max(hi, r.max); }
    // ...plus the band of rough around them, which is in play too
    glm::vec2 playLo = lo - glm::vec2(h.roughWidth), playHi = hi + glm::vec2(h.roughWidth);

    // greens: a grid of 1x1 cells that follows the height function.
    // A checkerboard of two shades (like mowing stripes) makes slopes easy to read.
    // Cells off the fairway but still in play are rough.
    std::vector<GLfloat> light, dark, roughCells;
    for (int ix = (int)std::floor(playLo.x); ix < (int)std::ceil(playHi.x); ++ix)
        for (int iz = (int)std::floor(playLo.y); iz < (int)std::ceil(playHi.y); ++iz) {
            float x0 = (float)ix, z0 = (float)iz, x1 = x0 + 1, z1 = z0 + 1;
            glm::vec3 a(x0, H(x0, z0), z0), b(x1, H(x1, z0), z0), c(x1, H(x1, z1), z1), d(x0, H(x0, z1), z1);
            if (!game.onGreen(x0 + 0.5f, z0 + 0.5f)) {
                if (game.surfaceAt(x0 + 0.5f, z0 + 0.5f) != Surface::OutOfBounds) pushQuad(roughCells, a, b, c, d);
                continue;
            }
            // with a putting green (greenRadius > 0): plain fairway, the green goes on top below
            bool stripe = h.greenRadius == 0.0f &&
                          ((int)std::floor(x0 / 4.0f) + (int)std::floor(z0 / 4.0f)) % 2 == 0;
            pushQuad(stripe ? light : dark, a, b, c, d);
        }
    greenLight.upload(light);
    greenDark.upload(dark);
    roughInPlay.upload(roughCells);

    // a smooth round patch on the ground, made of 1 m wide rings cut into 64
    // slices so it follows any hills under it
    auto pushDisc = [&](std::vector<GLfloat>& v, glm::vec2 center, float radius) {
        const int slices = 64;
        for (float r0 = 0.0f; r0 < radius; r0 += 1.0f) {
            float r1 = std::min(r0 + 1.0f, radius);
            for (int i = 0; i < slices; ++i) {
                float a0 = 6.2831853f * i / slices, a1 = 6.2831853f * (i + 1) / slices;
                auto at = [&](float r, float a) {
                    float x = center.x + r * std::cos(a), z = center.y + r * std::sin(a);
                    return glm::vec3(x, H(x, z), z);
                };
                pushQuad(v, at(r0, a0), at(r1, a0), at(r1, a1), at(r0, a1));
            }
        }
    };
    // putting green around the cup, and the bunkers
    std::vector<GLfloat> putting, sandVerts;
    pushDisc(putting, glm::vec2(h.cup.x, h.cup.z), h.greenRadius);
    for (const Bunker& bk : h.bunkers) pushDisc(sandVerts, bk.center, bk.radius);
    puttingGreen.upload(putting);
    sand.upload(sandVerts);

    // rough: a coarser grid around the course, a bit below the greens.
    // Outside the course it keeps the height of the nearest edge, so steep
    // shapes don't shoot off into the sky. This outer part is out of bounds.
    std::vector<GLfloat> roughVerts;
    auto roughH = [&](float x, float z) {
        return H(std::clamp(x, playLo.x, playHi.x), std::clamp(z, playLo.y, playHi.y)) - 0.6f;
    };
    const float margin = 60.0f, cell = 2.0f;
    for (float x0 = playLo.x - margin; x0 < playHi.x + margin; x0 += cell)
        for (float z0 = playLo.y - margin; z0 < playHi.y + margin; z0 += cell) {
            float x1 = x0 + cell, z1 = z0 + cell;
            pushQuad(roughVerts,
                     glm::vec3(x0, roughH(x0, z0), z0), glm::vec3(x1, roughH(x1, z0), z0),
                     glm::vec3(x1, roughH(x1, z1), z1), glm::vec3(x0, roughH(x0, z1), z1));
        }
    rough.upload(roughVerts);

    // walls
    std::vector<GLfloat> wallVerts;
    // explicit walls/blocks: stretch them from below the ground to 1 unit above it
    for (const Box& w : h.walls) {
        float minH = 1e9f, maxH = -1e9f;
        for (float x : { w.min.x, w.max.x, (w.min.x + w.max.x) * 0.5f })
            for (float z : { w.min.z, w.max.z, (w.min.z + w.max.z) * 0.5f }) {
                minH = std::min(minH, H(x, z));
                maxH = std::max(maxH, H(x, z));
            }
        pushBox(wallVerts, glm::vec3(w.min.x, minH - 0.6f, w.min.z),
                           glm::vec3(w.max.x, maxH + (w.max.y - w.min.y), w.max.z));
    }
    // automatic walls: a short wall piece on every edge where green meets non-green
    if (h.autoWalls) {
        const float t = 0.5f; // wall thickness
        for (int ix = (int)std::floor(lo.x); ix < (int)std::ceil(hi.x); ++ix)
            for (int iz = (int)std::floor(lo.y); iz < (int)std::ceil(hi.y); ++iz) {
                float x0 = (float)ix, z0 = (float)iz, x1 = x0 + 1, z1 = z0 + 1;
                float cx = x0 + 0.5f, cz = z0 + 0.5f;
                if (!game.onGreen(cx, cz)) continue;
                auto edge = [&](glm::vec2 a, glm::vec2 b, glm::vec2 out) {
                    pushSlopedWall(wallVerts, a, b, H(a.x, a.y), H(b.x, b.y), out * t);
                };
                bool e = !game.onGreen(cx + 1, cz), w = !game.onGreen(cx - 1, cz);
                bool s2 = !game.onGreen(cx, cz + 1), n = !game.onGreen(cx, cz - 1);
                if (e)  edge({x1, z0}, {x1, z1}, { 1, 0});
                if (w)  edge({x0, z0}, {x0, z1}, {-1, 0});
                if (s2) edge({x0, z1}, {x1, z1}, { 0, 1});
                if (n)  edge({x0, z0}, {x1, z0}, { 0, -1});
                // small posts to close the gaps at outside corners
                auto post = [&](float px, float pz, float sx, float sz) {
                    float hc = H(px, pz);
                    glm::vec3 a(px, hc - 0.6f, pz), b(px + sx * t, hc + 1.0f, pz + sz * t);
                    pushBox(wallVerts, glm::min(a, b), glm::max(a, b));
                };
                if (e && s2) post(x1, z1, 1, 1);
                if (e && n)  post(x1, z0, 1, -1);
                if (w && s2) post(x0, z1, -1, 1);
                if (w && n)  post(x0, z0, -1, -1);
            }
    }
    walls.upload(wallVerts);
    builtVersion = game.holeVersion();
}

// Scenery for the main screen: flat land out to the horizon, trees around the
// hole and clouds overhead. Only for looks: the ball never touches any of it,
// and trees only go in the out of bounds, never where a ball can be played.
// The same hole always gets the same trees (the random numbers are seeded by the hole).
void GolfRenderer::buildScenery(const GolfGame& game) {
    const Hole& h = game.hole();
    auto H = [&](float x, float z) { return game.groundHeight(x, z); };
    glm::vec2 lo(1e9f), hi(-1e9f);
    for (const Rect& r : h.greens) { lo = glm::min(lo, r.min); hi = glm::max(hi, r.max); }
    glm::vec2 playLo = lo - glm::vec2(h.roughWidth), playHi = hi + glm::vec2(h.roughWidth);
    // the outer rough's height, as buildHole makes it: the nearest edge's, a bit lower
    auto roughH = [&](float x, float z) {
        return H(std::clamp(x, playLo.x, playHi.x), std::clamp(z, playLo.y, playHi.y)) - 0.6f;
    };
    // how far a point is past the area a ball can be in (the greens and the band of rough)
    auto pastPlay = [&](float x, float z) {
        float best = 1e9f;
        for (const Rect& r : h.greens) {
            float dx = std::max({ r.min.x - x, 0.0f, x - r.max.x });
            float dz = std::max({ r.min.y - z, 0.0f, z - r.max.y });
            best = std::min(best, std::sqrt(dx * dx + dz * dz));
        }
        return best - h.roughWidth;
    };

    // the land past the rough: one big flat sheet just under it, out to where the haze hides it
    float lowest = 1e9f;
    for (float x = playLo.x; x <= playHi.x; x += 4.0f)
        for (float z = playLo.y; z <= playHi.y; z += 4.0f) lowest = std::min(lowest, roughH(x, z));
    glm::vec2 mid = (playLo + playHi) * 0.5f;
    const float reachOut = 3000.0f, landY = lowest - 0.3f;
    std::vector<GLfloat> land;
    pushQuad(land, glm::vec3(mid.x - reachOut, landY, mid.y - reachOut), glm::vec3(mid.x + reachOut, landY, mid.y - reachOut),
                   glm::vec3(mid.x + reachOut, landY, mid.y + reachOut), glm::vec3(mid.x - reachOut, landY, mid.y + reachOut));
    farGround.upload(land);

    std::mt19937 rng(1234u + 7919u * (unsigned)game.holeNumber());
    std::uniform_real_distribution<float> uni(0.0f, 1.0f);

    // trees: a thick line along the rough that thins out behind it, in clumps.
    // Broadleaf trees are a trunk and one or two blobs; pines are stacked cones.
    std::vector<GLfloat> trunkVerts, leafVerts[3];
    const float spacing = 7.0f, reach = 48.0f;  // reach: how far out past the rough trees go
    for (float x = playLo.x - reach; x <= playHi.x + reach; x += spacing)
        for (float z = playLo.y - reach; z <= playHi.y + reach; z += spacing) {
            float tx = x + (uni(rng) - 0.5f) * spacing * 0.9f;
            float tz = z + (uni(rng) - 0.5f) * spacing * 0.9f;
            float roll = uni(rng), size = 0.8f + 0.5f * uni(rng), kind = uni(rng), extra = uni(rng), turn = uni(rng) * 6.28f;
            int shade = std::min(2, (int)(uni(rng) * 3.0f));
            float d = pastPlay(tx, tz);
            if (d < 3.0f || d > reach || game.surfaceAt(tx, tz) != Surface::OutOfBounds) continue;
            float keep = (d < 16.0f ? 0.85f : 0.4f) * (0.65f + 0.35f * std::sin(tx * 0.045f) * std::cos(tz * 0.06f));
            if (roll > keep) continue;
            glm::vec3 base(tx, roughH(tx, tz), tz);
            if (kind < 0.6f) {
                float trunk = 4.0f * size, r = 4.2f * size;
                pushBox(trunkVerts, base + glm::vec3(-0.35f, 0.0f, -0.35f), base + glm::vec3(0.35f, trunk + r * 0.5f, 0.35f));
                pushBlob(leafVerts[shade], base + glm::vec3(0.0f, trunk + r * 0.7f, 0.0f), glm::vec3(r, r * 1.1f, r));
                if (extra < 0.5f)
                    pushBlob(leafVerts[shade], base + glm::vec3(r * 0.55f, trunk + r * 0.35f, r * 0.3f), glm::vec3(r * 0.65f));
            } else {
                float tall = 11.0f * size, r = 3.6f * size;
                pushBox(trunkVerts, base + glm::vec3(-0.3f, 0.0f, -0.3f), base + glm::vec3(0.3f, 2.5f, 0.3f));
                pushCone(leafVerts[0], base + glm::vec3(0.0f, 2.0f, 0.0f), r, tall * 0.65f, turn);
                pushCone(leafVerts[0], base + glm::vec3(0.0f, 2.0f + tall * 0.4f, 0.0f), r * 0.7f, tall * 0.6f, turn + 0.4f);
            }
        }
    trunks.upload(trunkVerts);
    for (int i = 0; i < 3; ++i) leaves[i].upload(leafVerts[i]);

    // clouds: a ring of puffy clusters well off in the distance, high up
    std::vector<GLfloat> cloudVerts;
    float holeSize = std::max(playHi.x - playLo.x, playHi.y - playLo.y);
    for (int c = 0; c < 16; ++c) {
        float a = uni(rng) * 6.2831853f, dist = holeSize * 0.5f + 450.0f + uni(rng) * 700.0f;
        glm::vec3 center(mid.x + std::cos(a) * dist, lowest + 140.0f + uni(rng) * 120.0f, mid.y + std::sin(a) * dist);
        int puffs = 3 + (int)(uni(rng) * 4.0f);
        float size = 18.0f + uni(rng) * 22.0f;
        for (int p = 0; p < puffs; ++p) {
            glm::vec3 off((uni(rng) - 0.5f) * size * 2.6f, uni(rng) * size * 0.3f, (uni(rng) - 0.5f) * size * 1.2f);
            float r = size * (0.6f + 0.5f * uni(rng));
            pushBlob(cloudVerts, center + off, glm::vec3(r * 1.3f, r * 0.55f, r));
        }
    }
    clouds.upload(cloudVerts);
    sceneryVersion = game.holeVersion();
}

void GolfRenderer::drawSky(const glm::mat4& view, const glm::mat4& projection) {
    const Atmosphere& a = atmosphere;
    glUseProgram(skyShader);
    glm::mat4 inv = glm::inverse(projection * view);
    glUniformMatrix4fv(glGetUniformLocation(skyShader, "invViewProj"), 1, GL_FALSE, glm::value_ptr(inv));
    glm::vec3 sun = glm::normalize(a.sunDir);
    glUniform3fv(glGetUniformLocation(skyShader, "sunDir"), 1, glm::value_ptr(sun));
    glUniform3fv(glGetUniformLocation(skyShader, "zenith"), 1, glm::value_ptr(a.zenith));
    glUniform3fv(glGetUniformLocation(skyShader, "horizon"), 1, glm::value_ptr(a.horizon));
    glUniform3fv(glGetUniformLocation(skyShader, "sunColor"), 1, glm::value_ptr(a.sunColor));
    // behind everything: no depth test, and it leaves the depth buffer alone
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    skyTriangle.draw();
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

// ---------- drawing ----------

void GolfRenderer::drawMesh(const Mesh& mesh, glm::vec4 color, glm::vec3 offset) {
    glm::mat4 model = glm::translate(glm::mat4(1.0f), offset);
    glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(model));
    glUniform4fv(colorLoc, 1, glm::value_ptr(color));
    mesh.draw();
}

void GolfRenderer::drawSphere(glm::vec3 center, glm::vec3 scale, glm::vec4 color) {
    glm::mat4 model = glm::scale(glm::translate(glm::mat4(1.0f), center), scale);
    glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(model));
    glUniform4fv(colorLoc, 1, glm::value_ptr(color));
    sphere.draw();
}

void GolfRenderer::drawBox(glm::vec3 min, glm::vec3 max, glm::vec4 color) {
    glm::mat4 model = glm::scale(glm::translate(glm::mat4(1.0f), min), max - min);
    glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(model));
    glUniform4fv(colorLoc, 1, glm::value_ptr(color));
    cube.draw();
}

void GolfRenderer::draw(const GolfGame& game, const glm::mat4& view, const glm::mat4& projection,
                        float aimAngle, float power, bool showAim) {
    if (builtVersion != game.holeVersion()) buildHole(game);
    const Atmosphere& a = atmosphere;
    if (a.on && sceneryVersion != game.holeVersion()) buildScenery(game);
    if (a.on) drawSky(view, projection);

    glUseProgram(shader);
    glUniformMatrix4fv(glGetUniformLocation(shader, "view"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(shader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
    // light and haze: the atmosphere's, or a round's usual look (no haze, plain white light)
    glm::vec3 eye(glm::inverse(view)[3]);
    glm::vec3 lightDir = glm::normalize(a.on ? a.lightDir : glm::vec3(0.4f, 1.0f, 0.3f));
    glm::vec3 sunDir = glm::normalize(a.sunDir);
    glm::vec3 tint = a.on ? a.lightTint : glm::vec3(1.0f);
    glUniform3fv(lightDirLoc, 1, glm::value_ptr(lightDir));
    glUniform3fv(lightTintLoc, 1, glm::value_ptr(tint));
    glUniform3fv(eyeLoc, 1, glm::value_ptr(eye));
    glUniform3fv(hazeColorLoc, 1, glm::value_ptr(a.horizon));
    glUniform1f(hazeLoc, a.on ? a.haze : 0.0f);
    glUniform3fv(sunDirLoc, 1, glm::value_ptr(sunDir));
    glUniform3fv(sunColorLoc, 1, glm::value_ptr(a.sunColor));
    glUniform1f(clearRadiusLoc, 0.0f);

    const Hole& h = game.hole();
    if (a.on) {
        // the land out to the horizon sits under everything else, so it doesn't
        // write depth: then it can never flicker through the rough far away
        glDepthMask(GL_FALSE);
        drawMesh(farGround, glm::vec4(0.20f, 0.45f, 0.18f, 1.0f));
        glDepthMask(GL_TRUE);
    }
    drawMesh(rough,      glm::vec4(0.20f, 0.45f, 0.18f, 1.0f));
    drawMesh(roughInPlay, glm::vec4(0.25f, 0.55f, 0.21f, 1.0f));  // between the out of bounds and the fairway
    drawMesh(greenLight, glm::vec4(0.38f, 0.78f, 0.32f, 1.0f));
    drawMesh(greenDark,  glm::vec4(0.31f, 0.68f, 0.27f, 1.0f));
    // the putting green and bunkers sit on the same ground as the fairway; the
    // polygon offset makes them win the depth test so the two don't flicker
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f);
    drawMesh(puttingGreen, glm::vec4(0.40f, 0.80f, 0.34f, 1.0f));
    drawMesh(sand,         glm::vec4(0.91f, 0.84f, 0.62f, 1.0f));
    glDisable(GL_POLYGON_OFFSET_FILL);
    drawMesh(walls,      glm::vec4(0.55f, 0.36f, 0.20f, 1.0f));
    for (const Bumper& b : h.bumpers)
        drawSphere(b.center, glm::vec3(b.radius, 1.0f, b.radius), glm::vec4(0.90f, 0.25f, 0.20f, 1.0f));

    // the cup: a flattened black sphere is a disk on the ground
    drawSphere(h.cup + glm::vec3(0, 0.04f, 0), glm::vec3(h.cupRadius, 0.02f, h.cupRadius),
               glm::vec4(0.05f, 0.05f, 0.05f, 1.0f));
    // flag: white pole and a red flag
    glm::vec3 c = h.cup;
    drawBox(c + glm::vec3(-0.06f, 0, -0.06f), c + glm::vec3(0.06f, 4.0f, 0.06f), glm::vec4(0.95f, 0.95f, 0.95f, 1));
    drawBox(c + glm::vec3(0.06f, 3.2f, -0.03f), c + glm::vec3(1.6f, 4.0f, 0.03f), glm::vec4(0.9f, 0.1f, 0.1f, 1));

    if (a.on) {
        glUniform1f(clearRadiusLoc, a.clearRadius);
        drawMesh(trunks,    glm::vec4(0.33f, 0.22f, 0.14f, 1.0f));
        drawMesh(leaves[0], glm::vec4(0.10f, 0.27f, 0.14f, 1.0f));  // pines, and the darkest broadleaf
        drawMesh(leaves[1], glm::vec4(0.16f, 0.36f, 0.15f, 1.0f));
        drawMesh(leaves[2], glm::vec4(0.24f, 0.43f, 0.16f, 1.0f));
        glUniform1f(clearRadiusLoc, 0.0f);
        // clouds are far away, so they get less haze or they'd vanish into the sky.
        // Brighter than white so even their shaded sides stay a soft peach, not grey
        glUniform1f(hazeLoc, a.haze * 0.35f);
        drawMesh(clouds, glm::vec4(1.65f, 1.45f, 1.40f, 1.0f), glm::vec3(a.cloudDrift, 0.0f, 0.0f));
        glUniform1f(hazeLoc, a.haze);
    }

    // ball
    float r = game.ballRadius();
    if (a.on) {
        // the low sun would light the ball from behind and leave it a dull grey,
        // so the ball (and anything drawn after draw(), like the tee peg and the
        // other player's ball) is lit from the camera's side and stays bright
        glm::vec3 front = glm::normalize(eye - game.ballPosition() + glm::vec3(0.0f, 2.0f, 0.0f));
        glUniform3fv(lightDirLoc, 1, glm::value_ptr(front));
        glUniform3fv(lightTintLoc, 1, glm::value_ptr(glm::vec3(1.0f)));
    }
    drawSphere(game.ballPosition(), glm::vec3(r), ballColor);

    // aim line: dots along the ground in the shot direction, longer and redder with more power
    if (showAim && game.state() == BallState::Ready) {
        glm::vec3 dir(std::sin(aimAngle), 0.0f, -std::cos(aimAngle));
        float spacing = 0.6f + power * 1.4f;
        glm::vec4 color(1.0f, 1.0f - 0.8f * power, 0.2f, 1.0f);
        for (int i = 1; i <= 8; ++i) {
            glm::vec3 p = game.ballPosition() + dir * (r + i * spacing);
            drawSphere(glm::vec3(p.x, game.groundHeight(p.x, p.z) + 0.15f, p.z), glm::vec3(0.12f), color);
        }
    }
    glBindVertexArray(0);
}

void GolfRenderer::cleanup() {
    for (Mesh* m : { &sphere, &cube, &greenLight, &greenDark, &puttingGreen, &rough, &walls, &roughInPlay, &sand,
                     &skyTriangle, &farGround, &trunks, &leaves[0], &leaves[1], &leaves[2], &clouds })
        m->release();
    if (shader) glDeleteProgram(shader);
    if (skyShader) glDeleteProgram(skyShader);
    shader = skyShader = 0;
    builtVersion = sceneryVersion = -1;
}
