#ifndef GOLF_RENDER_H
#define GOLF_RENDER_H
#include <vector>
#include <glad/gl.h>
#include <glm/glm.hpp>
#include "golf.h"

// A list of triangles stored on the GPU.
struct Mesh {
    GLuint vao = 0, vbo = 0;
    int vertexCount = 0;
    void upload(const std::vector<GLfloat>& positions);  // xyz per vertex
    void draw() const;
    void release();
};

// The sunset look: a sky with the sun in it, haze that fades the distance into
// the horizon, warm light, and trees and clouds around the hole. Off by default
// (the level editor keeps the plain look); the main screen and rounds turn it on.
struct Atmosphere {
    bool on = false;
    glm::vec3 sunDir{0.0f, 0.2f, -1.0f};       // where the sun sits in the sky (normalized when drawn)
    glm::vec3 lightDir{0.0f, 1.0f, -1.0f};     // where the ground's light comes from (higher than the sun, so it isn't dark)
    glm::vec3 zenith{0.08f, 0.17f, 0.42f};     // sky straight up
    glm::vec3 horizon{0.99f, 0.70f, 0.47f};    // sky at the horizon, and the color of the haze
    glm::vec3 sunColor{1.0f, 0.78f, 0.50f};    // the sun and its glow
    glm::vec3 lightTint{1.0f, 0.92f, 0.80f};   // golden light on the ground
    float haze = 0.0016f;                      // bigger = the distance fades sooner
    float cloudDrift = 0.0f;                   // meters the clouds have blown sideways
    float clearRadius = 0.0f;                  // trees closer than this to the camera aren't drawn,
                                               // so one can never hide the ball (0 = draw them all)
};

// Draws the golf course, ball and aim line. The ground of each hole is built
// into meshes once when the hole loads (it can have hills, so it's a grid of
// triangles following the hole's height function). The ball, bumpers and cup
// reuse the sphere from sphere2.obj, moved and scaled with the model matrix.
class GolfRenderer {
public:
    bool init();   // needs an OpenGL context and sphere2.obj in the working folder
    void draw(const GolfGame& game, const glm::mat4& view, const glm::mat4& projection,
              float aimAngle, float power, bool showAim);
    void cleanup();

    glm::vec4 ballColor{1.0f, 1.0f, 1.0f, 1.0f};  // two player gives each player their own
    Atmosphere atmosphere;                         // sky, haze and scenery

    // extra shapes (used by the level editor for handles); call after draw()
    void drawSphere(glm::vec3 center, glm::vec3 scale, glm::vec4 color);
    void drawBox(glm::vec3 min, glm::vec3 max, glm::vec4 color);

private:
    void buildHole(const GolfGame& game);
    void buildScenery(const GolfGame& game);
    void drawSky(const glm::mat4& view, const glm::mat4& projection);
    void drawMesh(const Mesh& mesh, glm::vec4 color, glm::vec3 offset = glm::vec3(0.0f));

    GLuint shader = 0;
    GLint modelLoc = -1, colorLoc = -1;
    GLint lightDirLoc = -1, lightTintLoc = -1, eyeLoc = -1, hazeColorLoc = -1, hazeLoc = -1, sunDirLoc = -1, sunColorLoc = -1;
    GLint clearRadiusLoc = -1;
    Mesh sphere, cube;
    Mesh greenLight, greenDark, puttingGreen, rough, walls;  // rebuilt for each hole
    Mesh roughInPlay, sand;  // the playable band of rough, and the bunkers
    int builtVersion = -1;  // which version of the hole the meshes were built for

    // sky: one triangle that covers the screen, colored per pixel by which way it looks
    GLuint skyShader = 0;
    Mesh skyTriangle;
    // scenery (only drawn with the atmosphere on): flat land out to the horizon,
    // low-poly trees in the out of bounds, and clouds. Rebuilt for each hole.
    // Only for looks: the ball goes straight through all of it.
    Mesh farGround, trunks, leaves[3], clouds;
    int sceneryVersion = -1;
};

#endif
