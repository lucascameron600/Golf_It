// Golf built on the physics sandbox.
// Starts on a main screen (a sunset flyover of the course behind the menu):
// Solo, or Two Player, where two people take turns
// shot by shot. Two player is online in the browser version (one makes a room,
// the other joins with its code; see online.h), or both at one computer.
// Controls: A/D or Left/Right = aim, right-drag = aim,
//           click and drag down, then push back up = swing
//           (how far you pull down = power; aim for 3 beats back, 1 beat through),
//           scroll = zoom,
//           F = free view (WASD fly, drag to look) and back,
//           Q / E = longer / shorter club (the game suggests one before each shot),
//           hold C = overview camera, R = restart hole (solo), Enter = next hole,
//           Esc = back to the main screen (Esc there quits)
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <algorithm>
#include <random>
#include <string>
#include <cstring>
#include <cfloat>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "render.h"
#include "golf.h"
#include "golf_render.h"
#include "clubs.h"
#include "online.h"
#include "accounts.h"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

// The Settings panel (player pick, controls list, tuning sliders) is for working
// on the game, so the website build leaves it out. Override with
// -DSHOW_SETTINGS=1 (show it on the web) or -DSHOW_SETTINGS=0 (hide it on desktop).
#ifndef SHOW_SETTINGS
#  ifdef __EMSCRIPTEN__
#    define SHOW_SETTINGS 0
#  else
#    define SHOW_SETTINGS 1
#  endif
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <functional>
// A browser tab freezes if code loops forever, so on the web the body of the
// game loop becomes a function the browser calls once per screen refresh.
static std::function<void()> webFrame;
static void runWebFrame() { webFrame(); }
#endif

// golf names for strokes relative to par
static const char* scoreName(int strokes, int par) {
    if (strokes == 1) return "Hole in one!";
    switch (strokes - par) {
        case -3: return "Albatross!";
        case -2: return "Eagle!";
        case -1: return "Birdie!";
        case  0: return "Par";
        case  1: return "Bogey";
        case  2: return "Double bogey";
        default: return strokes < par ? "Amazing!" : "Keep practicing";
    }
}

// "Rory McIlroy" -> "RORY MCILROY" for the TV-style HUD
static std::string upper(std::string s) {
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

// score against par the way TV shows it: E, -2, +1
static std::string toParText(int d) {
    if (d == 0) return "E";
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%+d", d);
    return buf;
}

// true only on the frame the key goes down
static bool pressedOnce(GLFWwindow* w, int key, bool& wasDown) {
    bool down = glfwGetKey(w, key) == GLFW_PRESS;
    bool pressed = down && !wasDown;
    wasDown = down;
    return pressed;
}

// Every shot misses by a random amount. The club sets how much, and a swing
// that misses the tempo multiplies it. The numbers are one standard deviation,
// and all of them can be changed live under Settings > Swing tuning.
struct SwingTuning {
    float idealTempo = 3.0f;      // backswing time / downswing time
    float tempoWindow = 0.2f;     // this close to ideal (20%) counts as perfect
    float tempoPenalty = 4.0f;    // bigger = bad timing hurts more quickly
    float maxPenalty = 6.0f;      // the worst swing sprays this many times the club's scatter
    float wedgeSpread = 1.6f;     // degrees off line for clubs up to 120 yards
    float driverSpread = 3.0f;    // degrees off line for clubs of 300 yards and up
    float putterSpread = 0.3f;    // degrees off line for the putter
    float powerSpread = 0.015f;   // fraction of power (flight distance moves about twice this)
};

// how far off line a club goes on a perfect swing, in degrees. Scaling by the
// club's yardage works for any player in the CSV. A negative row is the putter.
static float clubSpread(const SwingTuning& t, const std::vector<ClubDistance>& clubs, int row) {
    if (row < 0) return t.putterSpread;
    float f = std::clamp((clubs[row].yards - 120.0f) / 180.0f, 0.0f, 1.0f);
    return t.wedgeSpread + (t.driverSpread - t.wedgeSpread) * f;
}

// 1 for a swing inside the tempo window, climbing to maxPenalty outside it.
// Using log means 1.5:1 and 6:1 (both twice as far from 3:1) cost the same.
static float tempoMultiplier(const SwingTuning& t, float tempo) {
    float off = std::fabs(std::log(tempo / t.idealTempo)) - std::log(1.0f + t.tempoWindow);
    return std::min(t.maxPenalty, 1.0f + t.tempoPenalty * std::max(0.0f, off));
}

// Sunset on a hole: the sun low in the sky, `sunRight` radians right of the
// line from the tee to the flag, and the ground lit from higher up and further
// right (so it isn't too dark, and slopes still show)
static void sunsetFor(Atmosphere& a, const Hole& h, float sunRight) {
    glm::vec2 dir = glm::normalize(glm::vec2(h.cup.x - h.start.x, h.cup.z - h.start.z));
    float heading = std::atan2(dir.x, -dir.y);  // like aimAngle: 0 = toward -z
    auto skyDir = [&](float turn, float upDeg) {
        float up = glm::radians(upDeg);
        return glm::vec3(std::sin(heading + turn) * std::cos(up), std::sin(up), -std::cos(heading + turn) * std::cos(up));
    };
    a.sunDir = skyDir(sunRight, 5.0f);
    a.lightDir = skyDir(1.0f, 38.0f);
}

int main()
{
    Render render;
    GLFWwindow* window = render.glfwSetup(1280, 800, "Golf");
    if (!window) return 1;
    render.imguiSetup(window);

    GolfRenderer golfRenderer;
    if (!golfRenderer.init()) return 1;  // sphere2.obj missing: run from the src folder

    // HUD font: a bold system font if there is one, else ImGui's built-in font.
    // The built-in one is added first so the Settings panel keeps its usual look.
    ImGui::GetIO().Fonts->AddFontDefault();
    ImFont* hudFont = nullptr;  // nullptr = PushFont keeps the current font, just resized
    for (const char* path : { "C:/Windows/Fonts/arialbd.ttf", "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                              "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" }) {
        if (FILE* f = std::fopen(path, "rb")) {
            std::fclose(f);
            hudFont = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 18.0f);
            break;
        }
    }

    // pro yardages from the spreadsheet; pick the player under Settings
    std::vector<ClubDistance> clubs = loadClubDistances("../data/pro_club_distances.csv");
    printClubDistances(clubs);

    GolfGame game;
    // Two player: `game` is always whoever is up. The other player's game waits
    // in otherGame, and the two swap places when the turn changes.
    // Online (the web build), each browser runs both games: a swing is sent to
    // the other browser (see hitBall), which plays the same shot with the same
    // physics, so both see the same thing and the turns change together.
    bool onMenu = true;   // the main screen shows until a mode is picked
    int menuPage = 0;     // 0 = pick a mode, 1 = two player choices, 2 = in a room, waiting,
                          // 3 = leaderboard, 4 = friends
    std::string menuNote; // a line on the main screen: what's happening, or what went wrong
    std::string roomCode; // online: the room we're in
    char joinCode[5] = "";  // typed on the two player page
    std::string held;     // online: a message that has to wait (a shot while a ball still rolls)
    int playerCount = 1;  // 1 = solo, 2 = two player
    bool online = false;  // two player over the internet (otherwise both at this computer)
    int me = 0;           // online: which player this browser is (0 or 1)
    int whoseTurn = 0;    // 0 = player 1 is up, 1 = player 2
    GolfGame otherGame;
    float otherAim = 0.0f;       // where the waiting player was aiming
    float switchTimer = -1.0f;   // counts down to the other player's turn (< 0 = not waiting)
    bool shotWasRolling = false; // to spot the frame a shot ends
    glm::vec4 playerColor[2] = { {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.82f, 0.2f, 1.0f} };  // ball and name

    // the signed-in player (the LEADERBOARD and FRIENDS pages read from this; see accounts.h)
    Accounts accounts;
    // their style from the account page, as stars out of 5 (3 = no change)
    struct Stars { int power, accuracy, shaping, touch; };
    auto stars = [&]() -> Stars {
        if (accounts.style == "power") return { 5, 2, 2, 3 };
        if (accounts.style == "shaper") return { 3, 3, 5, 1 };
        if (accounts.style == "short") return { 2, 4, 2, 4 };
        return { 3, 3, 3, 3 };  // balanced
    };
    SurfaceFeel turfDefaults[4];  // for the Reset turf button
    for (int s = 0; s < 4; s++) turfDefaults[s] = game.feel[s];

    // The chosen club flies a simple arc (gravity only, no air) that lands at the
    // club's yardage and peaks at 30 yards: TrackMan's tour averages have every
    // club topping out within a few yards of that. Row -1 = the putter: roll along the ground.
    // It also hands the game how a real ball comes down with this club (angle,
    // speed, backspin), which sets how it bounces and runs out.
    const float puttSpeed = game.maxHitSpeed;  // the game starts with the putter's full-power speed
    auto pickClub = [&](int i) {
        if (i < 0) { game.launchAngle = 0.0f; game.maxHitSpeed = puttSpeed; return; }
        // Power: 6% more or less carry per star; Power Hitter also gets 5% more off the driver
        float carry = clubs[i].yards * 0.9144f * (1.0f + 0.06f * (stars().power - 3));  // meters
        if (accounts.style == "power" && clubs[i].club == "Driver") carry *= 1.05f;
        float peak = 30.0f * 0.9144f;
        // for an arc with no air: peak / carry = tan(launch) / 4, and carry = v^2 sin(2 launch) / g
        game.launchAngle = std::atan(4.0f * peak / carry);
        game.maxHitSpeed = std::sqrt(carry * 9.8f / std::sin(2.0f * game.launchAngle));  // 9.8 = GolfGame's gravity
        ClubLanding land = clubLanding((float)clubs[i].yards);
        game.landingAngle = glm::radians(land.angleDeg);
        game.landingSpeed = land.speed;
        game.landingSpin = land.spinRpm * (1.0f + 0.15f * (stars().touch - 3));  // Touch: more spin, holds greens
    };

    // the bag: the player's rows in the CSV (longest first, as in the file) plus
    // the putter (-1) last. Q / E or the HUD arrows step through it.
    std::string proPlayer = clubs.empty() ? "" : clubs[0].player;
    std::vector<int> bag;
    int bagSlot = 0;
    auto selectSlot = [&](int s) {
        bagSlot = std::clamp(s, 0, (int)bag.size() - 1);
        pickClub(bag[bagSlot]);
    };
    auto fillBag = [&]() {
        bag.clear();
        for (int i = 0; i < (int)clubs.size(); i++)
            if (clubs[i].player == proPlayer) bag.push_back(i);
        bag.push_back(-1);
        selectSlot(bagSlot);
    };
    fillBag();
    bool needClub = true;  // hand over the suggested club once the ball is waiting
    bool qDown = false, eDown = false;

    // shot tracer: every ball position since the last hit, and where it first landed
    std::vector<glm::vec3> tracer;
    glm::vec3 shotStart(0.0f), landing(0.0f);
    bool landed = false, wasAirborne = false;

    // the sunset sky, haze and trees during a round (Settings can turn them off on a slow computer)
    bool scenery = true;
    golfRenderer.atmosphere.haze = 0.0011f;  // lighter than the main screen's, so a far green stays clear

    float aimAngle = game.hole().startAim;
    float power = 0.0f;        // 0..1, set by how far the swing pulls back
    bool rDown = false, enterDown = false;
    // mouse swing: screen points where it started and the bottom of the backswing
    bool swinging = false;
    ImVec2 swingStart, swingTop;
    // swing timing. Holding still before the takeaway or at the top costs nothing:
    // the clocks run from the first movement back to the top, then from leaving the top to impact
    float backStartTime = -1.0f, swingTopTime = 0.0f, downStartTime = -1.0f;  // -1 = not yet
    SwingTuning swingTuning;
    std::mt19937 rng{std::random_device{}()};
    float lastPathDeg = 0.0f;  // how far off straight the last swing sent the ball
    float lastTempo = 0.0f;    // backswing / downswing time of the last shot (0 = none yet)
    bool courseDone = false;
    glm::vec3 camTarget = game.ballPosition();
    float camDistance = 8.0f, camHeight = 2.5f;
    float lastFrame = (float)glfwGetTime();

    // after the ball goes back on a tee: face down the hole, forget the old shot
    auto newHole = [&]() {
        aimAngle = game.hole().startAim;
        otherAim = otherGame.hole().startAim;
        camTarget = game.ballPosition();
        tracer.clear();
        landed = false;
        needClub = true;
    };

    // the normal view: low and close behind the ball, so it's small at the bottom
    // of the screen with the hole stretching out ahead
    auto resetCamera = [&]() {
        camTarget = game.ballPosition();
        camDistance = 8.0f;
        camHeight = 2.5f;
    };

    // free view: F lets the camera fly off on its own to look around (WASD, drag
    // to turn your head), and F again snaps back to the normal view
    bool freeView = false, fDown = false;
    glm::vec3 freePos(0.0f);
    float freeYaw = 0.0f, freePitch = 0.0f;  // radians; yaw 0 looks toward -z, like aimAngle
    glm::mat4 lastView(1.0f);                // last frame's camera, to start free view from
    auto freeForward = [&]() {
        return glm::vec3(std::sin(freeYaw) * std::cos(freePitch), std::sin(freePitch),
                         -std::cos(freeYaw) * std::cos(freePitch));
    };
    auto toggleFreeView = [&]() {
        freeView = !freeView;
        if (freeView) {
            // start from wherever the camera is now, so the view doesn't jump
            glm::mat4 cam = glm::inverse(lastView);
            glm::vec3 fwd = -glm::vec3(cam[2]);
            freePos = glm::vec3(cam[3]);
            freeYaw = std::atan2(fwd.x, -fwd.z);
            freePitch = std::asin(std::clamp(fwd.y, -1.0f, 1.0f));
        } else {
            resetCamera();
        }
    };

    // ---------- players and turns ----------
    auto playerGame = [&](int p) -> GolfGame& { return p == whoseTurn ? game : otherGame; };
    auto playerName = [&](int p) -> std::string {
        if (playerCount == 2) return "PLAYER " + std::to_string(p + 1);
        return upper(proPlayer.empty() ? "Player" : proPlayer);
    };
    // score against par over the finished holes
    auto scoreToPar = [](const GolfGame& g) {
        int d = 0;
        for (int i = 0; i < (int)g.scorecard().size(); i++) d += g.scorecard()[i] - g.allHoles()[i].par;
        return d;
    };

    // the hole is over once every player's ball is in
    auto holeDone = [&]() {
        return game.state() == BallState::Sunk && (playerCount == 1 || otherGame.state() == BallState::Sunk);
    };
    // online, this browser only swings on its own turn
    auto myTurn = [&]() { return !online || whoseTurn == me; };

    // every shot goes through here. Online, our own shots are also sent to the
    // other browser: the club, the aim and power after the swing's scatter, and
    // where the ball was, so it can play the very same shot
    auto hitBall = [&](float aim, float strength) {
        if (online && whoseTurn == me) {
            glm::vec3 b = game.ballPosition();
            char msg[300];  // %.9g: enough digits to get back the exact same float
            std::snprintf(msg, sizeof(msg), "shot %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g",
                          aim, strength, game.launchAngle, game.maxHitSpeed, game.landingAngle, game.landingSpeed,
                          game.landingSpin, b.x, b.y, b.z, lastTempo, lastPathDeg);
            online::send(msg);
        }
        tracer.clear();  // a new shot: start a fresh tracer from here
        shotStart = game.ballPosition();
        landed = wasAirborne = false;
        game.hit(aim, strength);
    };

    // hand the course to the other player (Settings changes carry over)
    auto switchPlayer = [&]() {
        for (int s = 0; s < 4; s++) otherGame.feel[s] = game.feel[s];
        otherGame.maxSinkSpeed = game.maxSinkSpeed;
        std::swap(game, otherGame);
        std::swap(aimAngle, otherAim);
        whoseTurn = 1 - whoseTurn;
        switchTimer = -1.0f;
        tracer.clear();
        landed = false;
        needClub = true;
        freeView = false;
        resetCamera();
    };

    // a fresh round from hole 1 (main screen buttons and Play again)
    auto startRound = [&](int players) {
        if (whoseTurn == 1) switchPlayer();  // player 1 tees off first
        playerCount = players;
        game.restartCourse();
        otherGame.restartCourse();  // both games always load the same hole
        courseDone = false;
        switchTimer = -1.0f;
        shotWasRolling = false;
        held.clear();
        onMenu = false;
        menuNote.clear();
        newHole();
        resetCamera();
    };

    // a finished round goes on the leaderboard: solo, or online (each browser
    // sends its own player). Not same-computer two player: one login, two people
    auto sendRound = [&]() {
        if (playerCount == 2 && !online) return;
        const GolfGame& g = playerGame(online ? me : 0);
        std::vector<int> pars;
        for (size_t i = 0; i < g.scorecard().size(); i++) pars.push_back(g.allHoles()[i].par);
        accountsApi::saveRound(g.scorecard(), pars);
    };

    // next hole (both players together) or, solo, retry this one
    auto goToHole = [&](bool next) {
        if (next) {
            if (whoseTurn == 1) switchPlayer();  // player 1 tees off first
            otherGame.nextHole();                // both games move on together
            if (!game.nextHole()) { courseDone = true; sendRound(); return; }
        } else {
            game.resetHole();
        }
        newHole();
    };
    // the Next hole button or Enter. Online, the other browser moves on too
    auto pressNextHole = [&]() {
        if (online) online::send("next " + std::to_string(game.holeNumber()));
        goToHole(true);
    };
    auto pressPlayAgain = [&]() {
        if (online) online::send("again");
        startRound(playerCount);
    };

    // back to the main screen; online that closes the room
    auto leaveRound = [&](const std::string& note) {
        online::disconnect();
        online = false;
        onMenu = true;
        menuPage = 0;
        menuNote = note;
    };

    // One message from the room server or the other player (protocol in
    // server/game/consumers.py). Returns false if it has to wait for a later frame.
    auto handleMessage = [&](const std::string& m) {
        char word[16] = "", text[64] = "";
        std::sscanf(m.c_str(), "%15s", word);
        std::string w = word;
        if (w == "room") {        // in a room: "room ABCD 0"
            int player = 0;
            if (std::sscanf(m.c_str(), "room %63s %d", text, &player) == 2) {
                roomCode = text;
                me = player;
                menuNote = me == 0 ? "Waiting for the other player to join..." : "Joined!";
            }
        } else if (w == "start") {  // both players are in
            online = true;
            startRound(2);
        } else if (w == "error") {  // e.g. no room with that code
            online::disconnect();
            menuPage = 1;
            menuNote = m.size() > 6 ? m.substr(6) : "Something went wrong";
        } else if (w == "left" || w == "closed") {
            bool inRound = online && !onMenu;
            leaveRound(w == "left" ? "The other player left" : "Lost the connection to the server");
            if (!inRound && w == "closed") {  // couldn't make or join a room
                menuPage = 1;
                menuNote = "Couldn't reach the server";
            }
        } else if (w == "shot" && online && !onMenu) {
            // the other player's swing: play it once their ball is waiting here too
            if (whoseTurn == me || game.state() != BallState::Ready || switchTimer >= 0.0f || courseDone) return false;
            float v[12];
            if (std::sscanf(m.c_str(), "shot %f %f %f %f %f %f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3],
                            &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11]) != 12) return true;
            game.launchAngle = v[2];
            game.maxHitSpeed = v[3];
            game.landingAngle = v[4];
            game.landingSpeed = v[5];
            game.landingSpin = v[6];
            glm::vec3 from(v[7], v[8], v[9]);
            if (glm::length(from - game.ballPosition()) > 0.001f) game.placeBall(from);  // in case the two ever drift apart
            lastTempo = v[10];
            lastPathDeg = v[11];
            aimAngle = v[0];
            hitBall(v[0], v[1]);
        } else if (w == "next" && online && !onMenu) {
            // they moved on: follow once our copy of the last putt has dropped too
            int hole = 0;
            std::sscanf(m.c_str(), "next %d", &hole);
            if (courseDone || hole != game.holeNumber()) return true;  // we both pressed it
            if (!holeDone()) return false;
            goToHole(true);
        } else if (w == "again" && online && !onMenu) {
            if (courseDone) startRound(2);
        }
        return true;
    };

    // looking down on the middle of the hole from above, `around` radians round it
    auto overviewCamera = [&](float around) {
        glm::vec2 lo(1e9f), hi(-1e9f);
        for (const Rect& r : game.hole().greens) { lo = glm::min(lo, r.min); hi = glm::max(hi, r.max); }
        glm::vec3 mid((lo.x + hi.x) * 0.5f, 0.0f, (lo.y + hi.y) * 0.5f);
        mid.y = game.groundHeight(mid.x, mid.z);
        float size = std::max(hi.x - lo.x, hi.y - lo.y);
        glm::vec3 eye(std::sin(around) * size * 0.35f, size * 1.1f, std::cos(around) * size * 0.35f);
        return glm::lookAt(mid + eye, mid, glm::vec3(0, 1, 0));
    };

    // ---------- main screen ----------
    // Behind the menu, a TV-style flyover of each hole in turn at sunset: from
    // behind the tee down toward the flag, fading through black between holes.
    // It flies over its own copy of the course with its own renderer (sky,
    // haze, trees and clouds on), so the round's game and meshes are untouched.
    GolfGame showcase;
    GolfRenderer showcaseRenderer;
    if (!showcaseRenderer.init()) return 1;
    showcaseRenderer.atmosphere.on = true;
    const float flyoverTime = 14.0f, fadeTime = 1.2f;  // seconds per hole, and to fade in or out

    // the camera for `now` seconds into the main screen. Also loads the hole and
    // puts the sun in the sky; fade is how black the picture should be (0..1)
    auto flyover = [&](float now, float& fade, float& holeTime) {
        int lap = (int)(now / flyoverTime);
        int index = lap % showcase.holeCount();
        if (showcase.holeNumber() != index + 1) showcase.loadHole(index);
        holeTime = now - lap * flyoverTime;
        float u = holeTime / flyoverTime;
        fade = std::clamp(std::max(1.0f - holeTime / fadeTime, (holeTime - (flyoverTime - fadeTime)) / fadeTime), 0.0f, 1.0f);

        const Hole& h = showcase.hole();
        glm::vec2 tee(h.start.x, h.start.z), cup(h.cup.x, h.cup.z);
        glm::vec2 dir = glm::normalize(cup - tee);
        float length = glm::length(cup - tee);
        // from 50 m behind the tee, gliding 70% of the way toward the cup and dropping a little
        glm::vec2 at = tee - dir * 50.0f + dir * (length * 0.7f * u);
        glm::vec3 eye(at.x, std::max(showcase.groundHeight(at.x, at.y), h.start.y) + 24.0f - 6.0f * u, at.y);

        // the sun just right of the flag, so the green sits in its glow
        sunsetFor(showcaseRenderer.atmosphere, h, 0.25f);
        showcaseRenderer.atmosphere.cloudDrift = holeTime * 4.0f;
        return glm::lookAt(eye, h.cup + glm::vec3(0.0f, 6.0f, 0.0f), glm::vec3(0, 1, 0));
    };

    int boardTab = 0;           // leaderboard tab: 0 = world, 1 = friends, 2 = my rounds
    char addFriendCode[9] = ""; // typed on the friends page
    accountsApi::refresh();     // signed in on the website? (browser version)

    // tips along the bottom of the main screen, one per hole of the flyover
    const char* tips[] = {
        "Click and drag down, then push up to swing. Let go to cancel.",
        "Take three times as long going back as coming through.",
        "Every green is raised. Come up short and the bank sends it back.",
        "The ring shows where the ball lands. Putts show distance only: read the break.",
        "Right-drag or A / D to aim. Lean the push to start the ball left or right.",
        "Hold C for an overview of the hole.",
        "Q and E change clubs. The game suggests one before each shot.",
        "Press F to fly the camera around and read the hole.",
    };
    const int tipCount = (int)(sizeof(tips) / sizeof(tips[0]));

    auto drawMainMenu = [&](float now) {
        int fbW, fbH;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        if (fbW == 0 || fbH == 0) return;  // minimized
        glViewport(0, 0, fbW, fbH);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        float fade, holeTime;
        glm::mat4 view = flyover(now, fade, holeTime);
        // near plane 1 m (nothing is closer up here) keeps the far-off land from flickering
        glm::mat4 projection = glm::perspective(glm::radians(60.0f), (float)fbW / fbH, 1.0f, 4000.0f);
        projection[2][0] = -0.3f;  // lens shift: slide the picture right, out from behind the menu
        showcaseRenderer.draw(showcase, view, projection, showcase.hole().startAim, 0.0f, false);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        ImFont* font = hudFont ? hudFont : ImGui::GetFont();
        const float panelX = 64.0f, panelW = 380.0f;  // the menu column
        const ImVec4 white(1, 1, 1, 1), muted(1, 1, 1, 0.62f), faint(1, 1, 1, 0.28f);
        const ImVec4 gold(1.0f, 0.82f, 0.2f, 1.0f);
        const ImVec4 navy(0.05f, 0.10f, 0.22f, 0.78f), navyHot(0.09f, 0.17f, 0.33f, 0.92f);
        const ImVec4 green(0.16f, 0.52f, 0.24f, 1.0f), greenHot(0.22f, 0.64f, 0.31f, 1.0f), greenDown(0.12f, 0.42f, 0.19f, 1.0f);
        auto col = [](const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); };

        // under the menu: the fade between holes, a dark band down the left so
        // the menu reads on any picture, and a darker strip along the bottom
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        if (fade > 0.0f) bg->AddRectFilled(ImVec2(0, 0), screen, IM_COL32(0, 0, 0, (int)(fade * 255)));
        const ImU32 shade = IM_COL32(5, 12, 28, 215), noShade = IM_COL32(5, 12, 28, 0);
        float solidTo = panelX + panelW - 40.0f, fadeTo = panelX + panelW + 260.0f;
        bg->AddRectFilled(ImVec2(0, 0), ImVec2(solidTo, screen.y), shade);
        bg->AddRectFilledMultiColor(ImVec2(solidTo, 0), ImVec2(fadeTo, screen.y), shade, noShade, noShade, shade);
        bg->AddRectFilledMultiColor(ImVec2(0, screen.y - 150), screen, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                    IM_COL32(0, 0, 0, 150), IM_COL32(0, 0, 0, 150));

        // TV-style caption for the hole on screen (bottom right), in after the fade, out before the next
        float captionIn = std::clamp(std::min((holeTime - 1.4f) / 0.6f, (flyoverTime - fadeTime - 0.4f - holeTime) / 0.6f), 0.0f, 1.0f);
        if (captionIn > 0.0f) {
            const Hole& h = showcase.hole();
            char top[32];
            std::snprintf(top, sizeof(top), "HOLE %d    PAR %d", showcase.holeNumber(), h.par);
            ImVec2 topSize = font->CalcTextSizeA(26.0f, FLT_MAX, 0.0f, top);
            ImVec2 nameSize = font->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, h.name.c_str());
            float w = std::max(topSize.x, nameSize.x) + 40.0f, slide = (1.0f - captionIn) * 24.0f;
            ImVec2 p(screen.x - 40.0f - w + slide, screen.y - 112.0f);
            bg->AddRectFilled(p, ImVec2(p.x + w, p.y + 72), col(ImVec4(0.04f, 0.09f, 0.20f, 0.88f), captionIn), 3.0f);
            bg->AddRectFilled(p, ImVec2(p.x + 5, p.y + 72), col(gold, captionIn), 3.0f, ImDrawFlags_RoundCornersLeft);
            bg->AddText(font, 26.0f, ImVec2(p.x + 22, p.y + 10), col(white, captionIn), top);
            bg->AddText(font, 15.0f, ImVec2(p.x + 22, p.y + 44), col(muted, captionIn), h.name.c_str());
        }
        // a tip along the bottom left
        int lap = (int)(now / flyoverTime);
        bg->AddText(font, 14.0f, ImVec2(panelX, screen.y - 46), col(gold), "TIP");
        bg->AddText(font, 14.0f, ImVec2(panelX + 36, screen.y - 46), col(muted), tips[lap % tipCount]);

        // ----- the menu column -----
        ImGui::SetNextWindowPos(ImVec2(panelX, screen.y * 0.5f), ImGuiCond_Always, ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(panelW, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10, 10));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 12));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, navy);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, navyHot);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, navyHot);
        ImGui::PushStyleColor(ImGuiCol_Button, green);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, greenHot);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, greenDown);
        ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // a big menu button: a title, a line under it saying what it does, and an
        // optional tag on the right (like SOON). Drawn by hand so it looks like a
        // game menu rather than a settings panel. back = a smaller one with the
        // arrow pointing left
        auto menuButton = [&](const char* id, const char* title, const char* detail, bool primary,
                              const char* tag = nullptr, bool back = false) {
            ImVec2 size(panelW, detail ? 64.0f : 48.0f);
            ImVec2 p = ImGui::GetCursorScreenPos();
            bool clicked = ImGui::InvisibleButton(id, size);
            bool hot = ImGui::IsItemHovered(), down = ImGui::IsItemActive();
            ImVec2 end(p.x + size.x, p.y + size.y);
            ImVec4 fill = primary ? (down ? greenDown : hot ? greenHot : green) : (down ? navy : hot ? navyHot : navy);
            dl->AddRectFilled(p, end, col(fill), 6.0f);
            dl->AddRect(p, end, col(ImVec4(1, 1, 1, hot ? 0.30f : 0.10f)), 6.0f);
            if (hot) dl->AddRectFilled(p, ImVec2(p.x + 5, end.y), col(gold), 6.0f, ImDrawFlags_RoundCornersLeft);
            float slide = hot ? 4.0f : 0.0f, textX = p.x + (back ? 44.0f : 22.0f) + slide;
            dl->AddText(font, 22.0f, ImVec2(textX, p.y + (detail ? 10.0f : 13.0f)), col(white), title);
            if (detail) dl->AddText(font, 14.0f, ImVec2(textX, p.y + 39.0f), col(muted), detail);
            float ay = p.y + size.y * 0.5f;
            ImU32 arrow = col(ImVec4(1, 1, 1, hot ? 0.95f : 0.40f));
            if (back) {
                float ax = p.x + 24.0f - slide * 0.5f;
                dl->AddTriangleFilled(ImVec2(ax + 4, ay - 7), ImVec2(ax - 4, ay), ImVec2(ax + 4, ay + 7), arrow);
            } else {
                float ax = end.x - 24.0f + slide * 0.5f;
                dl->AddTriangleFilled(ImVec2(ax - 4, ay - 7), ImVec2(ax + 4, ay), ImVec2(ax - 4, ay + 7), arrow);
            }
            if (tag) {  // just after the title
                ImVec2 ts = font->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, tag);
                float titleY = p.y + (detail ? 10.0f : 13.0f), titleH = font->CalcTextSizeA(22.0f, FLT_MAX, 0.0f, title).y;
                ImVec2 tp(textX + font->CalcTextSizeA(22.0f, FLT_MAX, 0.0f, title).x + 18.0f, titleY + (titleH - ts.y) * 0.5f);
                dl->AddRect(ImVec2(tp.x - 8, tp.y - 4), ImVec2(tp.x + ts.x + 8, tp.y + ts.y + 4), col(gold, 0.8f), 20.0f, 0, 1.5f);
                dl->AddText(font, 12.0f, tp, col(gold), tag);
            }
            return clicked;
        };
        // a page's heading with a short gold rule under it
        auto heading = [&](const char* title, float size) {
            ImGui::PushFont(hudFont, size);
            ImGui::TextUnformatted(title);
            ImGui::PopFont();
            ImVec2 p = ImGui::GetCursorScreenPos();
            dl->AddRectFilled(ImVec2(p.x, p.y - 2), ImVec2(p.x + 56, p.y + 2), col(gold));
            ImGui::Dummy(ImVec2(0, 10));
        };
        // a short line of small text
        auto smallText = [&](const ImVec4& c, const char* text) {
            ImGui::PushFont(hudFont, 15.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, c);
            ImGui::TextWrapped("%s", text);
            ImGui::PopStyleColor();
            ImGui::PopFont();
        };
        // a grey bar standing in for a name or number that isn't there yet
        auto ghostBar = [&](ImVec2 p, float w) {
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 10), col(ImVec4(1, 1, 1, 0.10f)), 5.0f);
        };

        if (menuPage == 0) {
            // logo: a golf ball, the name, a gold rule and a line about the game
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImVec2 ball(p.x + 26, p.y + 40);
            dl->AddCircleFilled(ball, 24.0f, col(white), 32);
            dl->AddCircleFilled(ImVec2(ball.x + 4, ball.y + 4), 20.0f, col(ImVec4(0.86f, 0.88f, 0.92f, 1)), 32);
            dl->AddCircleFilled(ImVec2(ball.x - 3, ball.y - 3), 18.0f, col(white), 32);
            for (int i = 0; i < 7; i++) {  // dimples
                float a = i * 0.9f, r = (i % 2) ? 9.0f : 14.0f;
                dl->AddCircleFilled(ImVec2(ball.x + std::cos(a) * r, ball.y + std::sin(a) * r), 2.2f, col(ImVec4(0.72f, 0.75f, 0.80f, 1)), 8);
            }
            ImGui::Dummy(ImVec2(64, 80));
            ImGui::SameLine(0, 6);
            ImGui::PushFont(hudFont, 72.0f);
            ImGui::TextUnformatted("GOLF IT");
            ImGui::PopFont();
            ImVec2 rule = ImGui::GetCursorScreenPos();
            dl->AddRectFilled(ImVec2(rule.x, rule.y - 4), ImVec2(rule.x + 56, rule.y), col(gold));
            ImGui::Dummy(ImVec2(0, 4));
            smallText(muted, "Full-size holes. Real pro yardages.");
            ImGui::Dummy(ImVec2(0, 18));

            char soloDetail[48];
            std::snprintf(soloDetail, sizeof(soloDetail), "%d holes  \xC2\xB7  Par %d", showcase.holeCount(), showcase.totalPar());
            if (menuButton("##solo", "PLAY SOLO", soloDetail, true)) startRound(1);
            if (menuButton("##two", "TWO PLAYER", online::available() ? "Online room or same computer" : "Take turns on this computer", false)) {
                menuPage = 1;
                menuNote.clear();
            }
            if (menuButton("##board", "LEADERBOARD", "Best rounds, worldwide and with friends", false, accounts.signedIn ? nullptr : "SOON")) {
                menuPage = 3;
                menuNote.clear();
                accountsApi::refreshLeaderboard();
            }
            if (menuButton("##friends", "FRIENDS", "Add friends and invite them to a room", false, accounts.signedIn ? nullptr : "SOON")) {
                menuPage = 4;
                menuNote.clear();
                accountsApi::refresh();
            }
#ifndef __EMSCRIPTEN__
            if (menuButton("##quit", "QUIT", nullptr, false)) glfwSetWindowShouldClose(window, true);
#endif
        } else if (menuPage == 1) {
            // online: make a room and share its code, or type in someone's code
            heading("TWO PLAYER", 40.0f);
            ImGui::BeginDisabled(!online::available());
            if (menuButton("##create", "CREATE ROOM", "Get a code to send to a friend", true)) {
                roomCode.clear();
                menuNote = "Making a room...";
                menuPage = 2;
                online::connect("new");
            }
            ImGui::PushFont(hudFont, 22.0f);
            ImGui::SetNextItemWidth(panelW - 130);
            bool typedEnter = ImGui::InputTextWithHint("##code", "ROOM CODE", joinCode, sizeof(joinCode),
                ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank | ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            bool codeTyped = std::strlen(joinCode) == 4;
            ImGui::BeginDisabled(!codeTyped);
            if ((ImGui::Button("JOIN", ImVec2(120, 0)) || typedEnter) && codeTyped) {
                roomCode.clear();
                menuNote = std::string("Joining ") + joinCode + "...";
                menuPage = 2;
                online::connect(joinCode);
            }
            ImGui::EndDisabled();
            ImGui::PopFont();
            ImGui::EndDisabled();
            if (menuButton("##same", "SAME COMPUTER", "Pass the mouse back and forth", false)) { online = false; startRound(2); }
            if (menuButton("##back", "BACK", nullptr, false, nullptr, true)) { menuPage = 0; menuNote.clear(); }
        } else if (menuPage == 2) {
            // in a room: show the code to share until the other player joins
            heading("ROOM", 40.0f);
            if (!roomCode.empty()) {
                smallText(muted, "Send this code to the other player:");
                ImGui::PushFont(hudFont, 80.0f);
                ImGui::TextColored(gold, "%s", roomCode.c_str());
                ImGui::PopFont();
            }
            if (menuButton("##cancel", "CANCEL", nullptr, false, nullptr, true)) { online::disconnect(); menuPage = 1; menuNote.clear(); }
        } else if (menuPage == 3) {
            // ----- LEADERBOARD (template: fills in from accounts.leaderboard, see accounts.h) -----
            heading("LEADERBOARD", 40.0f);
            // tabs
            const char* tabNames[3] = { "WORLD", "FRIENDS", "MY ROUNDS" };
            float tabW = (panelW - 20.0f) / 3.0f;
            for (int t = 0; t < 3; t++) {
                if (t > 0) ImGui::SameLine();
                ImVec2 p = ImGui::GetCursorScreenPos();
                ImGui::PushID(t);
                if (ImGui::InvisibleButton("##tab", ImVec2(tabW, 34))) boardTab = t;
                bool hot = ImGui::IsItemHovered();
                ImGui::PopID();
                bool on = boardTab == t;
                ImVec2 ts = font->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, tabNames[t]);
                dl->AddText(font, 15.0f, ImVec2(p.x + (tabW - ts.x) * 0.5f, p.y + 6), col(on ? white : hot ? muted : faint), tabNames[t]);
                dl->AddRectFilled(ImVec2(p.x, p.y + 30), ImVec2(p.x + tabW, p.y + 33), col(on ? gold : ImVec4(1, 1, 1, 0.12f)));
            }
            // column headings, then one row per player (or grey placeholders)
            const float rowH = 36.0f;
            float colName = 46.0f, colPar = panelW - 140.0f, colStrokes = panelW - 62.0f;
            ImVec2 head = ImGui::GetCursorScreenPos();
            dl->AddText(font, 12.0f, ImVec2(head.x + 14, head.y + 4), col(faint), "#");
            dl->AddText(font, 12.0f, ImVec2(head.x + colName, head.y + 4), col(faint), "PLAYER");
            dl->AddText(font, 12.0f, ImVec2(head.x + colPar, head.y + 4), col(faint), "TO PAR");
            dl->AddText(font, 12.0f, ImVec2(head.x + colStrokes, head.y + 4), col(faint), "SHOTS");
            ImGui::Dummy(ImVec2(panelW, 18));
            const std::vector<LeaderboardRow>& rows = accounts.leaderboard[boardTab];
            int shown = rows.empty() ? 6 : std::min((int)rows.size(), 8);
            for (int i = 0; i < shown; i++) {
                ImVec2 p = ImGui::GetCursorScreenPos();
                bool you = !rows.empty() && rows[i].isYou;
                dl->AddRectFilled(p, ImVec2(p.x + panelW, p.y + rowH - 4),
                                  col(you ? ImVec4(1.0f, 0.82f, 0.2f, 0.16f) : ImVec4(0.05f, 0.10f, 0.22f, i % 2 ? 0.55f : 0.75f)), 4.0f);
                char rank[8];
                std::snprintf(rank, sizeof(rank), "%d", i + 1);
                float ty = p.y + 8;
                dl->AddText(font, 17.0f, ImVec2(p.x + 14, ty), col(i < 3 ? gold : muted, rows.empty() ? 0.4f : 1.0f), rank);
                if (rows.empty()) {
                    ghostBar(ImVec2(p.x + colName, ty + 4), 150.0f - (i * 37 % 60));
                    ghostBar(ImVec2(p.x + colPar, ty + 4), 30.0f);
                    ghostBar(ImVec2(p.x + colStrokes, ty + 4), 26.0f);
                } else {
                    const LeaderboardRow& r = rows[i];
                    dl->AddText(font, 17.0f, ImVec2(p.x + colName, ty), col(white), r.name.c_str());
                    ImVec4 parColor = r.toPar < 0 ? ImVec4(1.0f, 0.32f, 0.25f, 1) : r.toPar > 0 ? ImVec4(0.55f, 0.78f, 1.0f, 1) : white;
                    dl->AddText(font, 17.0f, ImVec2(p.x + colPar, ty), col(parColor), toParText(r.toPar).c_str());
                    char shots[8];
                    std::snprintf(shots, sizeof(shots), "%d", r.strokes);
                    dl->AddText(font, 17.0f, ImVec2(p.x + colStrokes, ty), col(muted), shots);
                }
                ImGui::Dummy(ImVec2(panelW, rowH - 10));  // item spacing adds the rest
            }
            ImGui::Dummy(ImVec2(0, 4));
            if (accounts.signedIn && rows.empty())
                smallText(muted, boardTab == 2 ? "No rounds yet. Finish a round to get on the board."
                                               : "No rounds yet. Be the first to finish one.");
            if (!accounts.signedIn) {
                smallText(muted, "Rounds go on the board once you have an account.");
                ImGui::BeginDisabled();
                menuButton("##signin", "SIGN IN", "Coming with accounts", true);  // TODO(accounts): open sign in / sign up
                ImGui::EndDisabled();
            }
            if (menuButton("##back", "BACK", nullptr, false, nullptr, true)) menuPage = 0;
        } else if (menuPage == 4) {
            // ----- FRIENDS (template: fills in from accounts.friends, see accounts.h) -----
            heading("FRIENDS", 40.0f);
            // your own code, for friends to add you
            ImVec2 p = ImGui::GetCursorScreenPos();
            dl->AddRectFilled(p, ImVec2(p.x + panelW, p.y + 70), col(navy), 6.0f);
            dl->AddText(font, 12.0f, ImVec2(p.x + 18, p.y + 12), col(faint), "YOUR FRIEND CODE");
            if (accounts.signedIn) dl->AddText(font, 30.0f, ImVec2(p.x + 18, p.y + 30), col(gold), accounts.friendCode.c_str());
            else for (int i = 0; i < 6; i++) ghostBar(ImVec2(p.x + 18 + i * 22.0f, p.y + 42), 16.0f);
            ImGui::Dummy(ImVec2(panelW, 70));
            // add someone by their code
            ImGui::BeginDisabled(!accounts.signedIn);
            ImGui::PushFont(hudFont, 22.0f);
            ImGui::SetNextItemWidth(panelW - 130);
            ImGui::InputTextWithHint("##addfriend", "FRIEND CODE", addFriendCode, sizeof(addFriendCode),
                                     ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
            ImGui::SameLine();
            if (ImGui::Button("ADD", ImVec2(120, 0)) && addFriendCode[0]) {
                accountsApi::addFriend(addFriendCode);
                addFriendCode[0] = '\0';
            }
            ImGui::PopFont();
            ImGui::EndDisabled();
            // the list: a dot for online, the name, and what they're up to (or placeholders)
            ImGui::Dummy(ImVec2(0, 2));
            int shown = accounts.friends.empty() ? 4 : std::min((int)accounts.friends.size(), 6);
            for (int i = 0; i < shown; i++) {
                ImVec2 r = ImGui::GetCursorScreenPos();
                dl->AddRectFilled(r, ImVec2(r.x + panelW, r.y + 52), col(navy, i % 2 ? 0.7f : 1.0f), 6.0f);
                ImVec2 face(r.x + 28, r.y + 26);
                if (accounts.friends.empty()) {
                    dl->AddCircleFilled(face, 15.0f, col(ImVec4(1, 1, 1, 0.10f)), 24);
                    ghostBar(ImVec2(r.x + 56, r.y + 14), 130.0f - (i * 29 % 50));
                    ghostBar(ImVec2(r.x + 56, r.y + 32), 70.0f);
                } else {
                    const Friend& f = accounts.friends[i];
                    char initial[2] = { f.name.empty() ? '?' : (char)std::toupper((unsigned char)f.name[0]), '\0' };
                    dl->AddCircleFilled(face, 15.0f, col(green), 24);
                    ImVec2 is = font->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, initial);
                    dl->AddText(font, 15.0f, ImVec2(face.x - is.x * 0.5f, face.y - is.y * 0.5f), col(white), initial);
                    dl->AddCircleFilled(ImVec2(face.x + 11, face.y + 11), 5.0f,
                                        f.online ? IM_COL32(80, 220, 110, 255) : IM_COL32(120, 125, 135, 255), 12);
                    dl->AddText(font, 17.0f, ImVec2(r.x + 56, r.y + 8), col(white), f.name.c_str());
                    const char* status = f.inRoom ? "In a game" : f.online ? "Online" : f.lastSeen.c_str();
                    dl->AddText(font, 13.0f, ImVec2(r.x + 56, r.y + 30), col(muted), status);
                    if (f.request || (f.online && !f.inRoom)) {
                        ImGui::SetCursorScreenPos(ImVec2(r.x + panelW - 96, r.y + 10));
                        ImGui::PushID(i);
                        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
                        ImGui::PushFont(hudFont, 15.0f);
                        if (ImGui::Button(f.request ? "ACCEPT" : "INVITE", ImVec2(84, 0))) {
                            if (f.request) accountsApi::acceptFriend(f.name);
                            // TODO(accounts): INVITE makes a room (online::connect("new")) and sends them its code
                        }
                        ImGui::PopFont();
                        ImGui::PopStyleVar();
                        ImGui::PopID();
                        ImGui::SetCursorScreenPos(r);
                    }
                }
                ImGui::Dummy(ImVec2(panelW, 44));
            }
            ImGui::Dummy(ImVec2(0, 4));
            if (!accounts.signedIn) smallText(muted, "Log in on the website to add friends by code and invite them straight into a room.");
            if (menuButton("##back", "BACK", nullptr, false, nullptr, true)) menuPage = 0;
        }

        // what's happening (making a room, an error), or a hint for the page
        if (!menuNote.empty()) smallText(gold, menuNote.c_str());
        else if (menuPage == 1 && !online::available()) smallText(faint, "Online rooms are in the browser version");
        else if (menuPage == 1) smallText(faint, "Make a room and share its code, or join one");
        ImGui::End();
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(5);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    };
    bool escDown = false;

#ifdef __EMSCRIPTEN__
    webFrame = [&]()
#else
    while (!glfwWindowShouldClose(window))
#endif
    {
        float now = (float)glfwGetTime();
        float dt = now - lastFrame;
        lastFrame = now;
        glfwPollEvents();

        // Esc: from a round back to the main screen, from a menu page back a
        // page, from the first page quit
        if (pressedOnce(window, GLFW_KEY_ESCAPE, escDown)) {
            if (!onMenu) leaveRound("");
            else if (menuPage > 0) { online::disconnect(); menuPage = 0; menuNote.clear(); }
            else glfwSetWindowShouldClose(window, true);
        }

        // online: everything that came in since last frame, in order
        while ((!held.empty() || online::receive(held)) && handleMessage(held)) held.clear();
        accountsApi::poll(accounts, menuNote);  // friends list and replies from the website
        // a new style or ball color from the website: use it from the next shot
        static std::string applied;
        std::string look = accounts.style + accounts.ballColor;
        if (look != applied && game.state() == BallState::Ready) {
            applied = look;
            const std::string& c = accounts.ballColor;
            playerColor[online ? me : 0] = c == "yellow" ? glm::vec4(1.0f, 0.9f, 0.25f, 1.0f)
                                         : c == "orange" ? glm::vec4(1.0f, 0.55f, 0.15f, 1.0f)
                                         : c == "pink"   ? glm::vec4(1.0f, 0.45f, 0.7f, 1.0f)
                                         : c == "black"  ? glm::vec4(0.12f, 0.12f, 0.14f, 1.0f)
                                         : glm::vec4(1.0f);
            selectSlot(bagSlot);  // re-pick the club with the new stars
        }

        if (onMenu) {
            drawMainMenu(now);
#ifdef __EMSCRIPTEN__
            return;  // the rest of the frame is the round
#else
            continue;
#endif
        }

        // ---------- input ----------

        bool fine = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS; // slow aiming (fast flying in free view)
        float turn = (fine ? 0.3f : 1.5f) * dt;
        // in free view A / D fly the camera, so only the arrow keys aim there
        auto down = [&](int key) { return glfwGetKey(window, key) == GLFW_PRESS; };
        if (down(GLFW_KEY_LEFT) || (!freeView && down(GLFW_KEY_A))) aimAngle -= turn;
        if (down(GLFW_KEY_RIGHT) || (!freeView && down(GLFW_KEY_D))) aimAngle += turn;

        // mouse: ImGui fills these in during its frame, so this reads last frame's movement
        ImGuiIO& io = ImGui::GetIO();
        if (pressedOnce(window, GLFW_KEY_F, fDown)) toggleFreeView();
        if (freeView) {
            // left-drag turns your head; WASD flies where you're looking,
            // Space / Ctrl straight up / down, Shift 3x faster
            if (!io.WantCaptureMouse && io.MouseDown[0]) {
                freeYaw += io.MouseDelta.x * 0.005f;  // radians per pixel
                freePitch = std::clamp(freePitch - io.MouseDelta.y * 0.005f, -1.5f, 1.5f);  // not quite straight up/down
            }
            glm::vec3 fwd = freeForward(), right(std::cos(freeYaw), 0.0f, std::sin(freeYaw));
            float move = (fine ? 90.0f : 30.0f) * dt;  // 30 m/s
            if (down(GLFW_KEY_W)) freePos += fwd * move;
            if (down(GLFW_KEY_S)) freePos -= fwd * move;
            if (down(GLFW_KEY_D)) freePos += right * move;
            if (down(GLFW_KEY_A)) freePos -= right * move;
            if (down(GLFW_KEY_SPACE)) freePos.y += move;
            if (down(GLFW_KEY_LEFT_CONTROL)) freePos.y -= move;
            freePos.y = std::max(freePos.y, game.groundHeight(freePos.x, freePos.z) + 0.5f);  // stay above the grass
        } else if (!io.WantCaptureMouse && !swinging) {  // not while using the panel or swinging
            // right-drag sideways aims (the camera sits behind the aim line, so it
            // turns with the aim); scroll zooms. The left button is the swing
            if (io.MouseDown[1]) aimAngle += io.MouseDelta.x * (fine ? 0.001f : 0.005f);  // radians per pixel
            camDistance = std::clamp(camDistance - io.MouseWheel, 4.0f, 25.0f);
        }

        // mouse swing: click anywhere on the course and drag down for the
        // backswing, then push back up past where you clicked; that's impact.
        // Letting go before then cancels it. Power is how far you pulled back:
        // 30% of the window height is full power, so it feels the same at any
        // window size. Screen y grows downward, so "down" is a bigger y.
        // (The swing only starts on a fresh click, so holding the button down
        // from a HUD button or the last shot never starts one by itself.)
        float fullSwing = io.DisplaySize.y * 0.3f;
        bool held = io.MouseDown[0];
        if (!swinging && !freeView && io.MouseClicked[0] && !io.WantCaptureMouse && game.state() == BallState::Ready &&
            switchTimer < 0.0f && myTurn()) {  // two player: not while the turn is passing
            swinging = true;
            swingStart = swingTop = io.MousePos;
            power = 0.0f;
            backStartTime = downStartTime = -1.0f;
        }
        if (swinging) {
            ImVec2 m = io.MousePos;
            // a few pixels of slack so hand jitter doesn't start a clock. The move
            // began during the last frame, hence now - dt
            if (downStartTime < 0.0f && swingTop.y - m.y > 3.0f) downStartTime = now - dt;
            if (!held || game.state() != BallState::Ready) {
                swinging = false;                    // let go before impact: no shot
                power = 0.0f;
            } else if (m.y > swingTop.y) {
                swingTop = m;                        // still going back
                swingTopTime = now;
                downStartTime = -1.0f;
                if (backStartTime < 0.0f && m.y > swingStart.y + 3.0f) backStartTime = now - dt;
                power = std::min(1.0f, (swingTop.y - swingStart.y) / fullSwing);
            } else if (m.y <= swingStart.y && swingTop.y - swingStart.y > 10.0f) {
                // impact. Club path = how much the downswing leaned sideways, as an
                // angle off straight up; a quarter of it turns the shot so a slightly
                // crooked swipe doesn't send it out of bounds
                float path = std::atan2(m.x - swingTop.x, swingTop.y - m.y);
                if (power > 0.02f) {
                    float tempo = (swingTopTime - backStartTime) / (now - downStartTime);
                    float scatter = tempoMultiplier(swingTuning, tempo);

                    // capped at 2.5 standard deviations, so a clean swing can't hook wildly
                    std::normal_distribution<float> gauss(0.0f, 1.0f);
                    auto roll = [&]() { return std::clamp(gauss(rng), -2.5f, 2.5f); };
                    // Accuracy: 15% less scatter per star; Shaping: leaning the swing steers it more
                    float accuracy = 1.0f - 0.15f * (stars().accuracy - 3);
                    float aimMiss = glm::radians(clubSpread(swingTuning, clubs, bag[bagSlot])) * scatter * roll() * accuracy;
                    float powerMiss = 1.0f + swingTuning.powerSpread * scatter * roll() * accuracy;

                    float offLine = path * 0.25f * stars().shaping / 3.0f + aimMiss;
                    lastPathDeg = glm::degrees(offLine);
                    lastTempo = tempo;
                    // capped at 1: a full swing can come up short but never beats the club's yardage
                    hitBall(aimAngle + offLine, std::clamp(power * powerMiss, 0.02f, 1.0f));
                }
                swinging = false;
            }
        }

        // Q / E: one club longer / shorter
        if (pressedOnce(window, GLFW_KEY_Q, qDown)) selectSlot(bagSlot - 1);
        if (pressedOnce(window, GLFW_KEY_E, eDown)) selectSlot(bagSlot + 1);

        if (pressedOnce(window, GLFW_KEY_R, rDown) && !courseDone && playerCount == 1) goToHole(false);
        if (pressedOnce(window, GLFW_KEY_ENTER, enterDown) && holeDone() && !courseDone) pressNextHole();

        // ---------- physics ----------
        game.update(dt);

        // two player: when a shot ends it's the other player's turn, after a
        // moment to see where it went (unless their ball is already in the hole)
        bool shotRolling = game.state() == BallState::Rolling;
        if (shotWasRolling && !shotRolling && playerCount == 2 && otherGame.state() != BallState::Sunk)
            switchTimer = 1.5f;
        shotWasRolling = shotRolling;
        if (switchTimer >= 0.0f && (switchTimer -= dt) < 0.0f) switchPlayer();

        // shot tracer: remember the ball's path, and the first touchdown after
        // it's been properly in the air (so a putt or a hop off the tee doesn't count)
        if (game.state() == BallState::Rolling) {
            glm::vec3 b = game.ballPosition();
            tracer.push_back(b);
            float above = b.y - game.ballRadius() - game.groundHeight(b.x, b.z);
            if (above > 0.5f) wasAirborne = true;
            if (wasAirborne && !landed && above < 0.06f) { landed = true; landing = b; }
        }

        // ball waiting for the next shot: hand over the suggested club once
        // (putter on the green); Q / E can still change it
        if (game.state() != BallState::Ready) {
            needClub = true;
        } else if (needClub) {
            const Hole& h = game.hole();
            glm::vec3 b = game.ballPosition();
            float toPin = glm::length(glm::vec2(h.cup.x - b.x, h.cup.z - b.z));
            bool putting = h.greenRadius == 0.0f || game.surfaceAt(b.x, b.z) == Surface::Green;
            selectSlot(suggestClub(clubs, bag, toPin, putting));
            // after the tee shot, face the flag (the tee keeps the hole's own aim,
            // which on a dogleg points down the fairway). A / D, right-drag fine-tune it
            if (game.strokes() > 0 && toPin > 0.01f) aimAngle = std::atan2(h.cup.x - b.x, -(h.cup.z - b.z));
            needClub = false;
        }

        // ---------- camera ----------
        int fbW, fbH;
        glfwGetFramebufferSize(window, &fbW, &fbH);
#ifndef __EMSCRIPTEN__
        if (fbW == 0 || fbH == 0) continue; // minimized (a web page can't be)
#endif
        glm::vec3 aimDir(std::sin(aimAngle), 0.0f, -std::cos(aimAngle));
        // follow the ball smoothly instead of snapping
        camTarget += (game.ballPosition() - camTarget) * std::min(1.0f, 6.0f * dt);
        glm::mat4 view;
        Atmosphere& air = golfRenderer.atmosphere;
        if (freeView) {
            view = glm::lookAt(freePos, freePos + freeForward(), glm::vec3(0, 1, 0));
            air.clearRadius = 5.0f;  // fly through trees without a face full of leaves
        } else if (glfwGetKey(window, GLFW_KEY_C) == GLFW_PRESS) {
            view = overviewCamera(0.0f);  // look down at the middle of the hole
            air.clearRadius = 0.0f;
        } else {
            glm::vec3 eye = camTarget - aimDir * camDistance + glm::vec3(0, camHeight, 0);
            // don't let the camera sink into a hill behind the ball
            eye.y = std::max(eye.y, game.groundHeight(eye.x, eye.z) + 2.0f);
            // look well down the hole (like the TV view from behind the golfer)
            // so a 30-yard-high shot stays on screen
            glm::vec3 lookAt = camTarget + aimDir * 30.0f;
            lookAt.y = std::max(camTarget.y, game.groundHeight(lookAt.x, lookAt.z));
            view = glm::lookAt(eye, lookAt, glm::vec3(0, 1, 0));
            // no tree between the camera and the ball (or just past it), even
            // when the ball sits at the edge of the rough with the camera in the woods
            air.clearRadius = glm::length(eye - camTarget) + 3.0f;
        }
        lastView = view;
        // far enough to reach the horizon, where the haze has swallowed the land
        glm::mat4 projection = glm::perspective(glm::radians(60.0f), (float)fbW / fbH, 0.1f, 3000.0f);
        air.on = scenery;
        sunsetFor(air, game.hole(), 0.5f);              // a bit further right than the main screen's, clear of the shot
        air.cloudDrift = 60.0f * std::sin(now * 0.01f);  // drifting slowly back and forth

        // ---------- draw ----------
        glViewport(0, 0, fbW, fbH);
        glClearColor(0.55f, 0.78f, 0.95f, 1.0f); // sky
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        golfRenderer.ballColor = playerColor[whoseTurn];
        golfRenderer.draw(game, view, projection, aimAngle, power, false);  // the shot preview below replaces its aim dots
        // tee peg: a waiting ball above the ground is sitting on a tee
        auto drawTeePeg = [&](const GolfGame& g) {
            glm::vec3 b = g.ballPosition();
            float ground = g.groundHeight(b.x, b.z), bottom = b.y - g.ballRadius();
            if (g.state() == BallState::Ready && bottom > ground + 0.05f)
                golfRenderer.drawBox(glm::vec3(b.x - 0.06f, ground, b.z - 0.06f),
                                     glm::vec3(b.x + 0.06f, bottom, b.z + 0.06f), glm::vec4(1, 1, 1, 1));
        };
        drawTeePeg(game);
        // two player: the waiting player's ball too (not while both sit on the same tee)
        glm::vec3 otherBall = otherGame.ballPosition();
        if (playerCount == 2 && otherGame.state() != BallState::Sunk && glm::length(otherBall - game.ballPosition()) > 0.01f) {
            golfRenderer.drawSphere(otherBall, glm::vec3(otherGame.ballRadius()), playerColor[1 - whoseTurn]);
            drawTeePeg(otherGame);
        }

        // ---------- HUD ----------
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        const ImVec2 screen = io.DisplaySize;

#if SHOW_SETTINGS
        // Settings (top right, folded up to start): player, controls, tuning.
        ImGui::SetNextWindowPos(ImVec2(screen.x - 16, 16), ImGuiCond_Always, ImVec2(1, 0));  // grows leftward when opened
        ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
        ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        if (!clubs.empty() && ImGui::BeginCombo("Player", proPlayer.c_str())) {
            for (int i = 0; i < (int)clubs.size(); i++) {
                if (i > 0 && clubs[i].player == clubs[i - 1].player) continue;  // each name once
                if (ImGui::Selectable(clubs[i].player.c_str(), clubs[i].player == proPlayer)) {
                    proPlayer = clubs[i].player;
                    fillBag();
                    needClub = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::Checkbox("Sunset sky and trees", &scenery);
        if (game.launchAngle > 0.0f)
            ImGui::Text("Full power: %.0f m/s at %.0f deg", game.maxHitSpeed, glm::degrees(game.launchAngle));
        else
            ImGui::Text("Putt: full power %.1f m/s", game.maxHitSpeed);
        if (ImGui::CollapsingHeader("Controls")) {
            ImGui::BulletText("A / D or arrows, or right-drag: aim (hold Shift for fine aim)");
            ImGui::BulletText("Scroll: zoom");
            ImGui::BulletText("F: free view (WASD fly, drag to look, Space / Ctrl up / down,");
            ImGui::BulletText("   Shift faster, arrows aim); F again: back behind the ball");
            ImGui::BulletText("Swing: click and drag down, then push up past the line to hit");
            ImGui::BulletText("Pull back farther for more power (red mark = full)");
            ImGui::BulletText("Let go before the line to cancel");
            ImGui::BulletText("The ring is where the ball comes down, and how far");
            ImGui::BulletText("   a good swing can stray. Putts show distance only:");
            ImGui::BulletText("   read the slope yourself");
            ImGui::BulletText("Lean the push left/right to start the ball left/right");
            ImGui::BulletText("Tempo: take 3x as long going back as coming through");
            ImGui::BulletText("Bad timing sprays the shot; long clubs spray the most");
            ImGui::BulletText("Q / E: longer / shorter club");
            ImGui::BulletText("Hold C: overview of the hole");
            ImGui::BulletText("R: restart hole (solo)   Esc: main screen");
        }
        // online, both browsers have to run the same physics, so these stay as they are
        if (!online && ImGui::CollapsingHeader("Physics tuning")) {
            ImGui::SliderFloat("Max hit speed", &game.maxHitSpeed, 2.0f, 80.0f);
            ImGui::SliderFloat("Max speed into cup", &game.maxSinkSpeed, 1.0f, 10.0f);
            ImGui::SliderFloat("Camera distance", &camDistance, 4.0f, 25.0f);
            ImGui::SliderFloat("Camera height", &camHeight, 1.0f, 15.0f);
        }
        if (!online && ImGui::CollapsingHeader("Turf: bounce and roll")) {
            // the shot preview replays with these every frame, so changes show right away
            for (int s = 0; s < 4; s++) {
                SurfaceFeel& f = game.feel[s];
                ImGui::PushID(s);
                ImGui::SeparatorText(surfaceName((Surface)s));
                ImGui::SliderFloat("Bounce", &f.bounce, 0.0f, 0.8f);
                ImGui::SliderFloat("Grip (spin bites)", &f.grip, 0.0f, 1.0f);
                ImGui::SliderFloat("Softness (deg)", &f.softness, 0.0f, 30.0f);
                ImGui::SliderFloat("Cushion", &f.cushion, 0.0f, 1.0f);
                // roll as a stimpmeter reading: feet a ball rolls when let go at 1.83 m/s
                float stimp = decelToStimp(f.rollDecel);
                if (ImGui::SliderFloat("Roll (stimp ft)", &stimp, 0.3f, 15.0f, "%.1f", ImGuiSliderFlags_Logarithmic))
                    f.rollDecel = stimpToDecel(std::max(stimp, 0.1f));
                ImGui::SliderFloat("Grass drag", &f.rollDrag, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
                ImGui::PopID();
            }
            if (ImGui::Button("Reset turf"))
                for (int s = 0; s < 4; s++) game.feel[s] = turfDefaults[s];
        }
        if (ImGui::CollapsingHeader("Swing tuning")) {
            ImGui::SliderFloat("Ideal tempo", &swingTuning.idealTempo, 1.5f, 5.0f);
            ImGui::SliderFloat("Tempo window", &swingTuning.tempoWindow, 0.0f, 0.5f);
            ImGui::SliderFloat("Tempo penalty", &swingTuning.tempoPenalty, 0.0f, 10.0f);
            ImGui::SliderFloat("Max penalty", &swingTuning.maxPenalty, 1.0f, 10.0f);
            ImGui::SliderFloat("Wedge spread (deg)", &swingTuning.wedgeSpread, 0.0f, 5.0f);
            ImGui::SliderFloat("Driver spread (deg)", &swingTuning.driverSpread, 0.0f, 8.0f);
            ImGui::SliderFloat("Putter spread (deg)", &swingTuning.putterSpread, 0.0f, 2.0f);
            ImGui::SliderFloat("Power spread", &swingTuning.powerSpread, 0.0f, 0.05f);
        }
        ImGui::End();
#endif  // SHOW_SETTINGS

        // TV-style boxes: navy, no title bars, fixed in place
        const Hole& h = game.hole();
        glm::vec3 ball = game.ballPosition();
        const float yd = 1.0f / 0.9144f;  // meters -> yards
        float toPinYd = glm::length(glm::vec2(h.cup.x - ball.x, h.cup.z - ball.z)) * yd;
        float carryYd = glm::length(glm::vec2(landing.x - shotStart.x, landing.z - shotStart.z)) * yd;
        float totalYd = glm::length(glm::vec2(ball.x - shotStart.x, ball.z - shotStart.z)) * yd;
        const ImGuiWindowFlags hudFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                          ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.09f, 0.20f, 0.88f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 3.0f);

        // scorebug (top left): each player and their score to par over the finished
        // holes (whoever is up in their ball's color), then holes finished
        int played = (int)game.scorecard().size();
        ImGui::SetNextWindowPos(ImVec2(16, 16));
        ImGui::Begin("##scorebug", nullptr, hudFlags | ImGuiWindowFlags_NoInputs);
        ImGui::PushFont(hudFont, 26.0f);
        for (int p = 0; p < playerCount; p++) {
            int toPar = scoreToPar(playerGame(p));
            const glm::vec4& c = playerColor[p];
            if (p == whoseTurn) ImGui::TextColored(ImVec4(c.r, c.g, c.b, 1), "%s", playerName(p).c_str());
            else ImGui::TextDisabled("%s", playerName(p).c_str());
            ImGui::SameLine(0, 28);
            // TV colors: red under par, white even, blue over
            ImVec4 parColor = toPar < 0 ? ImVec4(1.0f, 0.32f, 0.25f, 1) : toPar > 0 ? ImVec4(0.55f, 0.78f, 1.0f, 1) : ImVec4(1, 1, 1, 1);
            ImGui::TextColored(parColor, "%s", toParText(toPar).c_str());
            if (online && p == me) {
                ImGui::SameLine();
                ImGui::TextDisabled("YOU");
            }
        }
        ImGui::PopFont();
        ImGui::PushFont(hudFont, 15.0f);
        ImGui::TextDisabled("THRU %d", played);
        ImGui::PopFont();
        float bugBottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight();
        ImGui::End();

        // hole card, under the scorebug: hole, par, name, distance left, shot number
        ImGui::SetNextWindowPos(ImVec2(16, bugBottom + 6));
        ImGui::Begin("##holecard", nullptr, hudFlags | ImGuiWindowFlags_NoInputs);
        ImGui::PushFont(hudFont, 18.0f);
        ImGui::Text("HOLE %d   PAR %d", game.holeNumber(), h.par);
        ImGui::PopFont();
        ImGui::PushFont(hudFont, 15.0f);
        ImGui::TextDisabled("%s", h.name.c_str());
        ImGui::Text("%.0f YDS TO PIN", toPinYd);
        ImGui::SameLine(0, 18);
        ImGui::TextDisabled("SHOT %d", game.strokes() + (game.state() == BallState::Ready ? 1 : 0));
        if (game.state() != BallState::Sunk) {
            // the lie: what the ball is sitting on (or rolling across right now)
            Surface lie = game.surfaceAt(ball.x, ball.z);
            ImVec4 lieColor = lie == Surface::Sand  ? ImVec4(0.95f, 0.85f, 0.55f, 1)
                            : lie == Surface::Rough ? ImVec4(0.55f, 0.80f, 0.45f, 1)
                                                    : ImVec4(0.65f, 1.0f, 0.60f, 1);
            ImGui::TextDisabled("LIE");
            ImGui::SameLine();
            ImGui::TextColored(lieColor, "%s", upper(surfaceName(lie)).c_str());
        }
        ImGui::PopFont();
        ImGui::End();

        // the last swing's timing, on the same line as the text before it
        auto showTempo = [&]() {
            ImGui::SameLine(0, 18);
            if (tempoMultiplier(swingTuning, lastTempo) <= 1.0f)
                ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.5f, 1), "TEMPO %.1f : 1 PERFECT", lastTempo);
            else
                ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "TEMPO %.1f : 1 %s", lastTempo,
                                   lastTempo < swingTuning.idealTempo ? "BACK TOO FAST" : "DOWN TOO FAST");
        };

        // club and power (bottom middle), then what the shot is doing
        ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y - 16), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
        ImGui::Begin("##clubbar", nullptr, hudFlags);
        int row = bag[bagSlot];
        if (playerCount == 2 && !courseDone) {
            const glm::vec4& c = playerColor[whoseTurn];
            ImGui::PushFont(hudFont, 22.0f);
            if (online && myTurn()) ImGui::TextColored(ImVec4(c.r, c.g, c.b, 1), "YOUR TURN");
            else ImGui::TextColored(ImVec4(c.r, c.g, c.b, 1), "%s'S TURN", playerName(whoseTurn).c_str());
            ImGui::PopFont();
        }
        ImGui::PushFont(hudFont, 15.0f);
        if (ImGui::ArrowButton("##longer", ImGuiDir_Left)) selectSlot(bagSlot - 1);
        ImGui::SameLine();
        ImGui::PushFont(hudFont, 24.0f);
        ImGui::Text("%s", upper(row < 0 ? "Putter" : clubs[row].club).c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        if (row >= 0) ImGui::TextDisabled("%d YD", clubs[row].yards);
        else ImGui::TextDisabled("ROLLS");
        ImGui::SameLine();
        if (ImGui::ArrowButton("##shorter", ImGuiDir_Right)) selectSlot(bagSlot + 1);
        ImGui::SameLine();
        ImGui::TextDisabled("Q / E");
        ImGui::SameLine(0, 18);
        if (ImGui::Button(freeView ? "BACK TO BALL (F)" : "FREE VIEW (F)")) toggleFreeView();
        ImGui::ProgressBar(power, ImVec2(340, 0), "POWER");  // fills as you pull back
        if (courseDone) {
            ImGui::Text("Course complete!");
        } else if (game.state() == BallState::Sunk) {
            ImGui::PushFont(hudFont, 22.0f);
            ImGui::TextColored(ImVec4(1, 0.85f, 0.2f, 1), "%s", upper(scoreName(game.strokes(), h.par)).c_str());
            ImGui::PopFont();
            if (!holeDone()) {
                ImGui::Text("%s IS UP NEXT", playerName(1 - whoseTurn).c_str());  // two player: the other ball is still out
            } else {
                if (ImGui::Button(game.holeNumber() < game.holeCount() ? "Next hole (Enter)" : "Finish (Enter)"))
                    pressNextHole();
                if (playerCount == 1) {
                    ImGui::SameLine();
                    if (ImGui::Button("Retry (R)")) goToHole(false);
                }
            }
        } else if (game.state() == BallState::Rolling) {
            if (landed) ImGui::Text("CARRY %.0f YD", carryYd);
            else ImGui::Text("%s", wasAirborne ? "IN THE AIR..." : "ROLLING...");
            showTempo();
        } else if (freeView) {
            ImGui::Text("FREE VIEW: WASD fly, drag to look, Space / Ctrl up / down, Shift faster, arrows aim");
        } else if (swinging) {
            ImGui::Text("Push up past the line to hit, let go to cancel");
        } else if (game.wasReset()) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.3f, 1), "OUT OF BOUNDS  +1 STROKE");
        } else if (!tracer.empty()) {
            // the last shot, like a TV stat line
            if (landed) ImGui::Text("CARRY %.0f YD   TOTAL %.0f YD", carryYd, totalYd);
            else ImGui::Text("ROLLED %.0f YD", totalYd);
            ImGui::SameLine(0, 18);
            ImGui::TextDisabled("%.1f DEG %s", std::fabs(lastPathDeg), lastPathDeg >= 0 ? "RIGHT" : "LEFT");
            showTempo();
        } else {
            if (myTurn()) ImGui::Text("Click and drag down, then push up to swing   (right-drag or A / D to aim)");
            else ImGui::Text("Waiting for %s to swing...", playerName(whoseTurn).c_str());
        }
        ImGui::PopFont();
        ImGui::End();

        // final scorecard in the middle once the last hole is done
        if (courseDone) {
            ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.4f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::Begin("##final", nullptr, hudFlags);
            ImGui::PushFont(hudFont, 24.0f);
            ImGui::Text("FINAL");
            ImGui::PopFont();
            ImGui::PushFont(hudFont, 16.0f);
            // one row per hole and a total row; a column per player
            int holes = (int)game.scorecard().size();
            if (ImGui::BeginTable("##card", 2 + playerCount, ImGuiTableFlags_SizingFixedFit)) {
                ImGui::TableSetupColumn("HOLE");
                ImGui::TableSetupColumn("PAR");
                for (int p = 0; p < playerCount; p++) ImGui::TableSetupColumn(playerName(p).c_str());
                ImGui::TableHeadersRow();
                for (int i = 0; i <= holes; ++i) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (i < holes) ImGui::Text("%d", i + 1);
                    else ImGui::Text("TOTAL");
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", i < holes ? game.allHoles()[i].par : game.totalPar());
                    for (int p = 0; p < playerCount; p++) {
                        ImGui::TableNextColumn();
                        const GolfGame& g = playerGame(p);
                        if (i < holes) {
                            ImGui::Text("%d", g.scorecard()[i]);
                        } else {
                            int total = 0;
                            for (int s : g.scorecard()) total += s;
                            ImGui::Text("%d  %s", total, toParText(scoreToPar(g)).c_str());
                        }
                    }
                }
                ImGui::EndTable();
            }
            if (playerCount == 2) {
                int p1 = scoreToPar(playerGame(0)), p2 = scoreToPar(playerGame(1));
                int winner = p1 < p2 ? 0 : 1;
                const glm::vec4& c = playerColor[winner];
                ImGui::PushFont(hudFont, 22.0f);
                if (p1 == p2) ImGui::Text("IT'S A TIE");
                else if (online && winner == me) ImGui::TextColored(ImVec4(c.r, c.g, c.b, 1), "YOU WIN!");
                else ImGui::TextColored(ImVec4(c.r, c.g, c.b, 1), "%s WINS!", playerName(winner).c_str());
                ImGui::PopFont();
            }
            if (ImGui::Button("Play again")) pressPlayAgain();
            ImGui::SameLine();
            if (ImGui::Button("Main screen")) leaveRound("");
            ImGui::PopFont();
            ImGui::End();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();

        // shot tracer, drawn over the 3D view like on TV: project each point
        // through the same camera matrices as the scene to get screen points
        auto toScreen = [&](glm::vec3 p, ImVec2& out) {
            glm::vec4 c = projection * view * glm::vec4(p, 1.0f);
            if (c.w < 0.1f) return false;  // behind the camera
            out = ImVec2((c.x / c.w * 0.5f + 0.5f) * screen.x, (0.5f - c.y / c.w * 0.5f) * screen.y);
            return true;
        };
        ImDrawList* under = ImGui::GetBackgroundDrawList();  // behind the HUD boxes
        ImVec2 p0, p1;
        ImU32 trail = accounts.trail == "white" ? IM_COL32(255, 255, 255, 235)
                    : accounts.trail == "gold"  ? IM_COL32(255, 209, 51, 235)
                    : IM_COL32(255, 70, 40, 235);  // red
        for (size_t i = 1; i < tracer.size() && accounts.trail != "off"; i++)
            if (toScreen(tracer[i - 1], p0) && toScreen(tracer[i], p1))
                under->AddLine(p0, p1, trail, 3.0f);
        if (landed && toScreen(landing, p0)) {
            // where it came down: a ring with the carry next to it
            under->AddCircle(p0, 9.0f, IM_COL32(255, 255, 255, 235), 0, 2.5f);
            char label[16];
            std::snprintf(label, sizeof(label), "%.0f yd", carryYd);
            under->AddText(ImVec2(p0.x + 13, p0.y - 8), IM_COL32(255, 255, 255, 235), label);
        }

        // target marker: where this shot comes down, not the whole flight. A
        // ring on the ground at the landing spot, as big as a good swing's
        // spread with this club (1.5 standard deviations of the aim and power
        // scatter), and a pin above it with the carry. It shows the full-power
        // carry until you swing, then follows the power as you pull back. It
        // says nothing about the bounce and roll, so reading the slopes around a
        // raised green is up to you. Putts only get a ring at how far the putt
        // would roll on flat ground, straight down the aim line: no break.
        if (game.state() == BallState::Ready && !courseDone && switchTimer < 0.0f && myTurn()) {
            const float shotPower = swinging ? std::max(power, 0.02f) : 1.0f;
            const glm::vec3 b = game.ballPosition();
            const glm::vec3 fwd(std::sin(aimAngle), 0.0f, -std::cos(aimAngle));
            const glm::vec3 right(std::cos(aimAngle), 0.0f, std::sin(aimAngle));
            const float speed0 = std::sqrt(shotPower) * game.maxHitSpeed;
            const bool putt = game.launchAngle <= 0.0f;
            glm::vec3 target;
            float across, along;  // ring half-widths (m) across and along the aim
            char label[24];
            if (!putt) {
                // the flight is a plain arc (no air), so step it the way the game
                // does (same 1/120 s steps) until it meets the ground
                glm::vec3 p = b;
                glm::vec3 v = (fwd * std::cos(game.launchAngle) + glm::vec3(0, 1, 0) * std::sin(game.launchAngle)) * speed0;
                const float step = 1.0f / 120.0f;
                for (int i = 0; i < 120 * 30; i++) {
                    v.y -= 9.8f * step;
                    p += v * step;
                    if (v.y < 0.0f && p.y < game.groundHeight(p.x, p.z) + game.ballRadius()) break;
                }
                target = p;
                float carry = glm::length(glm::vec2(p.x - b.x, p.z - b.z));
                across = std::max(1.5f, carry * std::tan(glm::radians(clubSpread(swingTuning, clubs, bag[bagSlot]))) * 1.5f);
                along = std::max(1.5f, carry * swingTuning.powerSpread * 1.5f);
                std::snprintf(label, sizeof(label), "%.0f YD", carry * yd);
            } else {
                // a putt on flat ground: the turf here slows it at rollDecel, plus grass drag
                const SurfaceFeel& f = game.feelAt(b.x, b.z);
                float v = speed0, dist = 0.0f;
                const float step = 1.0f / 120.0f;
                while (v > 0.0f && dist < 400.0f) {
                    v -= (f.rollDecel + f.rollDrag * v * v) * step;
                    dist += std::max(v, 0.0f) * step;
                }
                target = b + fwd * dist;
                across = along = std::max(0.6f, dist * std::tan(glm::radians(swingTuning.putterSpread)) * 1.5f);
                std::snprintf(label, sizeof(label), "%.0f FT", dist / 0.3048f);
            }
            target.y = game.groundHeight(target.x, target.z);

            // The ring is an oval on screen spanned by where its four ends land on
            // the ground, so it leans with a sidehill. From the low camera behind
            // the ball a far ring is seen almost edge on, a thin sliver, so it's
            // kept at least a third as deep as it is wide (its width, the
            // left-right spread, stays true)
            auto onGround = [&](glm::vec3 q) { return glm::vec3(q.x, game.groundHeight(q.x, q.z) + 0.05f, q.z); };
            ImVec2 c, l, r, n, f;
            if (toScreen(onGround(target), c) && toScreen(onGround(target - right * across), l) &&
                toScreen(onGround(target + right * across), r) && toScreen(onGround(target - fwd * along), n) &&
                toScreen(onGround(target + fwd * along), f)) {
                glm::vec2 A((r.x - l.x) * 0.5f, (r.y - l.y) * 0.5f);   // half the width, on screen
                glm::vec2 B((f.x - n.x) * 0.5f, (f.y - n.y) * 0.5f);   // half the depth (points away, up the screen)
                glm::vec2 up = glm::length(A) > 0.001f ? glm::normalize(glm::vec2(A.y, -A.x)) : glm::vec2(0, -1);
                if (up.y > 0.0f) up = -up;                              // the side of A that faces up the screen
                float depth = glm::dot(B, up), want = std::max(glm::length(A) * 0.34f, 7.0f);
                if (depth < want) B += up * (want - depth);
                const int sides = 48;
                std::vector<ImVec2> ring, inner;
                for (int i = 0; i < sides; i++) {
                    float t = 6.2831853f * i / sides;
                    glm::vec2 q = A * std::cos(t) + B * std::sin(t);
                    ring.push_back(ImVec2(c.x + q.x, c.y + q.y));
                    inner.push_back(ImVec2(c.x + q.x * 0.45f, c.y + q.y * 0.45f));  // half-size ring
                }
                const ImU32 fill = IM_COL32(255, 255, 255, 46), edge = IM_COL32(255, 255, 255, 225);
                const ImU32 gold = IM_COL32(255, 210, 60, 255);
                under->AddConvexPolyFilled(ring.data(), (int)ring.size(), fill);
                under->AddPolyline(ring.data(), (int)ring.size(), edge, ImDrawFlags_Closed, 2.0f);
                // the inner ring makes it read as a target and not a blob
                under->AddPolyline(inner.data(), (int)inner.size(), IM_COL32(255, 255, 255, 120), ImDrawFlags_Closed, 1.5f);
                under->AddCircleFilled(c, 3.0f, gold);
                // pin: a short stem up from the middle and the distance on a tag,
                // so the target is easy to find even far down the fairway
                ImVec2 top(c.x, c.y - 34.0f);
                under->AddLine(c, top, gold, 2.0f);
                ImFont* tagFont = hudFont ? hudFont : ImGui::GetFont();
                ImVec2 ts = tagFont->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, label);
                ImVec2 t0(top.x - ts.x * 0.5f - 8.0f, top.y - ts.y - 6.0f), t1(top.x + ts.x * 0.5f + 8.0f, top.y);
                under->AddRectFilled(t0, t1, IM_COL32(10, 23, 51, 225), 4.0f);
                under->AddRect(t0, t1, gold, 4.0f, 0, 1.5f);
                under->AddText(tagFont, 15.0f, ImVec2(t0.x + 8.0f, t0.y + 3.0f), IM_COL32(255, 255, 255, 255), label);
            }
        }

        if (swinging) {
            // the swing so far: start line, full-power mark, backswing, and the way back up
            ImDrawList* over = ImGui::GetForegroundDrawList();
            ImU32 white = IM_COL32(255, 255, 255, 220);
            over->AddLine(ImVec2(swingStart.x - 40, swingStart.y), ImVec2(swingStart.x + 40, swingStart.y), white, 2.0f);
            float full = swingStart.y + fullSwing;  // pull back to here for full power
            over->AddLine(ImVec2(swingStart.x - 20, full), ImVec2(swingStart.x + 20, full), IM_COL32(255, 80, 60, 220), 2.0f);
            over->AddLine(swingStart, swingTop, white, 3.0f);
            over->AddLine(swingTop, io.MousePos, IM_COL32(255, 220, 60, 255), 3.0f);
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
#ifdef __EMSCRIPTEN__
    ;
    // 0 = run at the screen's refresh rate; true = main() never returns, so
    // everything the loop uses above stays alive
    emscripten_set_main_loop(runWebFrame, 0, true);
#endif

    golfRenderer.cleanup();
    render.imguiCleanup();
    glfwTerminate();
    return 0;
}