// LINK_CORE + headless GL. Image tests for the OpenGL backend (r3d_gl.c): each scene
// is drawn through the public r3d/r2d interface with synthetic models, read back from
// the framebuffer and compared to a PNG under tests/goldens/ (see golden.h).
#include "egcode.h"
#include "egdata.h"
#include "egtypes.h"
#include "gfx.h"
#include "gfx_impl.h"
#include "r2d.h"
#include "r3d.h"
#include "headless.h"
#include "golden.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

enum GlRenderConstant : int {
    // gfx_createWindow's initial size.
    kWindowWidth = 640,
    kWindowHeight = 400,
    kPageWidth = 320,
    kPageHeight = 200,
    // Tolerance for rasterization differences between Mesa versions: a few levels on
    // blended colours, and a few hundred edge pixels out of 256000. The overlay is
    // mostly axis-aligned and its details are small, so it gets a tighter limit.
    kChannelTolerance = 12,
    kMaxDiffPixels = 250,
    kMaxDiffPixelsOverlay = 25,
    // Display-list opcodes (format in r3dmesh.c).
    kOpcodeSorted = 0x40,
    kOpcodeUnsorted = 0x00,
    kFaceCommand = 0x01,
    kLineCommand = 0x00,
    // mapDetailLevel sets the depth scale: 4 submits depths unscaled (terrain; far enough
    // for fog and coarse depth resolution), 1 divides by 64 (world objects).
    kLodFar = 4,
    kLodObject = 1,
    // Palette ramps the backend reads.
    kSkyRamp = 0x60,
    kGroundRamp = 0x70,
    kNearShade = 0x80,
    kSkyColorIndex = 0x65,
    kTestFailureExitCode = 1,
};

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(kTestFailureExitCode);
    }
}

// ---- synthetic models ------------------------------------------------------

struct Vec3 {
    int x, y, z; // model space: x right, y forward, z up
};

// Offset 0 is the region's ground square, which is skipped below and above DETAIL_HIGH.
constexpr int kFirstModelOffset = 0x100;
int g_modelBytesUsed = kFirstModelOffset;
int g_failedScenes = 0;

// Builds one display-list model with inline vertices and no face normals.
class ModelBuilder {
  public:
    explicit ModelBuilder(int opcode) : opcode_(opcode) {}

    int vertex(Vec3 v) {
        verts_.push_back(v);
        return (int)verts_.size() - 1;
    }
    void face(const std::vector<int> &ring, int color) {
        prims_.push_back(kFaceCommand);
        prims_.push_back((uint8)ring.size());
        for (size_t i = 0; i < ring.size(); i++)
            prims_.push_back(edge(ring[i], ring[(i + 1) % ring.size()]));
        prims_.push_back((uint8)color);
        primCount_++;
    }
    void polygon(const std::vector<Vec3> &corners, int color) {
        std::vector<int> ring;
        for (const Vec3 &v : corners) ring.push_back(vertex(v));
        face(ring, color);
    }
    void line(Vec3 a, Vec3 b, int color) {
        const uint8 e = edge(vertex(a), vertex(b));
        prims_.insert(prims_.end(), {(uint8)kLineCommand, 0xff, 0xff, e, (uint8)color});
        primCount_++;
    }
    // Six faces, colours firstColor .. firstColor + 5.
    void box(Vec3 lo, Vec3 hi, int firstColor) {
        int v[8];
        for (int i = 0; i < 8; i++)
            v[i] = vertex({(i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z});
        face({v[0], v[1], v[5], v[4]}, firstColor);     // near
        face({v[2], v[3], v[7], v[6]}, firstColor + 1); // far
        face({v[0], v[2], v[6], v[4]}, firstColor + 2); // left
        face({v[1], v[3], v[7], v[5]}, firstColor + 3); // right
        face({v[0], v[1], v[3], v[2]}, firstColor + 4); // bottom
        face({v[4], v[5], v[7], v[6]}, firstColor + 5); // top
    }

    // Write the model into the game's model buffer.
    R3DMesh finish() const {
        std::vector<uint8> out = {0 /* render mode */, (uint8)opcode_, (uint8)verts_.size()};
        require(verts_.size() < 0x80 && edges_.size() < 0x200 && primCount_ < 0xff,
                "synthetic model fits the display-list counts");
        for (const Vec3 &v : verts_) {
            put16(out, 0xffff); // visibility mask
            put16(out, v.x);
            put16(out, v.y);
            put16(out, v.z);
        }
        out.push_back((uint8)(edges_.size() / 2));
        for (size_t i = 0; i < edges_.size(); i += 2) {
            put16(out, 0xffff);
            out.push_back(edges_[i]);
            out.push_back(edges_[i + 1]);
        }
        out.push_back((uint8)primCount_);
        out.insert(out.end(), prims_.begin(), prims_.end());

        require(g_modelBytesUsed + (int)out.size() <= WORLD3D_DATA_SIZE,
                "synthetic models fit the model buffer");
        char *dst = world3dData + g_modelBytesUsed;
        std::memcpy(dst, out.data(), out.size());
        g_modelBytesUsed += (int)out.size();
        return dst;
    }

  private:
    uint8 edge(int a, int b) {
        edges_.push_back((uint8)a);
        edges_.push_back((uint8)b);
        return (uint8)(edges_.size() / 2 - 1);
    }
    static void put16(std::vector<uint8> &out, int v) {
        out.push_back((uint8)(v & 0xff));
        out.push_back((uint8)((v >> 8) & 0xff));
    }

    int opcode_;
    std::vector<Vec3> verts_;
    std::vector<uint8> edges_; // vertex pairs
    std::vector<uint8> prims_;
    int primCount_ = 0;
};

// ---- palette, scene and capture helpers ------------------------------------

void setPaletteEntry(int index, int r, int g, int b) { // 6-bit VGA levels
    uint8 rgb[3] = {(uint8)r, (uint8)g, (uint8)b};
    gfx_setDacRange(index, 1, rgb);
}

void setupPalette() {
    static const uint8 kModelColors[16][3] = {
        {10, 10, 10}, {55, 12, 12}, {12, 50, 14}, {14, 20, 58}, {58, 52, 10}, {50, 16, 52},
        {12, 52, 54}, {60, 60, 60}, {34, 34, 34}, {60, 34, 10}, {28, 14, 6}, {34, 60, 34},
        {24, 38, 20}, {60, 44, 48}, {20, 8, 40}, {44, 44, 20}};
    for (int i = 0; i < 16; i++) {
        setPaletteEntry(kSkyRamp + i, 44 - i * 2, 48 - i * 2, 60 - i);
        setPaletteEntry(kGroundRamp + i, 40 - i, 38 - i, 30 - i);
        setPaletteEntry(kNearShade + i, kModelColors[i][0], kModelColors[i][1], kModelColors[i][2]);
    }
}

void fillPage(int color) {
    SDL_Surface *page = gfx_getPageSurface(0);
    for (int y = 0; y < page->h; y++)
        std::memset((uint8 *)page->pixels + (size_t)y * page->pitch, color, page->w);
}

const struct PageDesc g_fullView = {0, TEXTMODE_VIEW, kSkyColorIndex, 0, 0, 0, 1, 0, 199, 0, 319};
const struct PageDesc g_cockpitView = {0, TEXTMODE_VIEW, kSkyColorIndex, 0, 0, 0, 1, 0, 111, 0, 319};

void beginMainScene(const struct PageDesc *view, int pitch, int roll, int altitude) {
    const R3DScene scene = {view, 0, pitch, roll, 0, 0, altitude, 1};
    r3d_beginScene(&scene);
}

void submit(R3DMesh mesh, Vec3 pos, int yaw = 0, int pitch = 0, int roll = 0, int shadow = 0) {
    const R3DSubmit s = {mesh, yaw, pitch, roll, pos.x, pos.y, pos.z, shadow};
    r3d_submit(&s);
}

// Read the back buffer, compare it, then present to close the frame. A mismatch is
// counted rather than fatal, so one run reports every scene that changed.
void checkFrame(const char *name, int maxDiffPixels = kMaxDiffPixels) {
    SDL_Surface *shot = SDL_CreateSurface(kWindowWidth, kWindowHeight, SDL_PIXELFORMAT_RGB24);
    require(shot != nullptr, "capture surface");
    std::vector<uint8> pixels((size_t)kWindowWidth * kWindowHeight * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, kWindowWidth, kWindowHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    require(glGetError() == GL_NO_ERROR, "the scene and readback raise no GL error");
    for (int y = 0; y < kWindowHeight; y++) // GL rows are bottom-up
        std::memcpy((uint8 *)shot->pixels + (size_t)y * shot->pitch,
                    &pixels[(size_t)(kWindowHeight - 1 - y) * kWindowWidth * 3],
                    (size_t)kWindowWidth * 3);
    if (!golden_checkRGB(shot, name, kChannelTolerance, maxDiffPixels)) g_failedScenes++;
    SDL_DestroySurface(shot);
    r3d_present(gfx_getPageSurface(0), 0);
}

int litPixels(int detailLevel, R3DMesh mesh) {
    graphicsDetails = detailLevel;
    mapDetailLevel = kLodObject;
    beginMainScene(&g_fullView, 0, 0, 0);
    r3d_endScene();
    std::vector<uint8> empty((size_t)kWindowWidth * kWindowHeight * 3), drawn(empty.size());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, kWindowWidth, kWindowHeight, GL_RGB, GL_UNSIGNED_BYTE, empty.data());
    r3d_present(gfx_getPageSurface(0), 0);
    beginMainScene(&g_fullView, 0, 0, 0);
    submit(mesh, {0, 900, 0});
    r3d_endScene();
    glReadPixels(0, 0, kWindowWidth, kWindowHeight, GL_RGB, GL_UNSIGNED_BYTE, drawn.data());
    r3d_present(gfx_getPageSurface(0), 0);
    int changed = 0;
    for (size_t i = 0; i < empty.size(); i += 3)
        changed += std::memcmp(&empty[i], &drawn[i], 3) != 0;
    return changed;
}

// ---- scenes ----------------------------------------------------------------

// The region's first model is its ground square, needed only where the horizon
// leaves the ground unfilled.
void test_groundSquareOnlyAtHighDetail() {
    ModelBuilder square(kOpcodeSorted);
    square.polygon({{-120, 0, -90}, {120, 0, -90}, {120, 0, 90}, {-120, 0, 90}}, 1);
    const int used = g_modelBytesUsed;
    g_modelBytesUsed = 0;
    const R3DMesh first = square.finish();
    require(g_modelBytesUsed <= kFirstModelOffset, "the ground square fits before the other models");
    g_modelBytesUsed = used;
    const R3DMesh other = square.finish();
    for (int level = DETAIL_LOW; level <= 4; level++) {
        require((litPixels(level, first) > 0) == (level == DETAIL_HIGH),
                "the first model is drawn only at DETAIL_HIGH");
        require(litPixels(level, other) > 0, "other models are drawn at every detail level");
    }
}

// Filled faces, self-occlusion, occlusion between objects and wire lines.
void test_filledModel() {
    ModelBuilder box(kOpcodeSorted);
    box.box({-120, -120, -80}, {120, 120, 80}, 1);
    const R3DMesh boxMesh = box.finish();
    ModelBuilder mast(kOpcodeSorted);
    mast.polygon({{-60, 0, -60}, {60, 0, -60}, {0, 0, 90}}, 7);
    mast.line({0, 0, 90}, {0, 0, 200}, 9);
    mast.line({-60, 0, -60}, {-140, 0, 60}, 4);
    const R3DMesh mastMesh = mast.finish();

    graphicsDetails = DETAIL_LOW; // flat sky
    mapDetailLevel = kLodObject;
    beginMainScene(&g_fullView, 0, 0, 0);
    submit(boxMesh, {-130, 900, 20}, 0x1800, 0x0a00, 0x0600);
    submit(boxMesh, {60, 1300, 60}, 0x2c00, 0, 0);
    submit(mastMesh, {220, 800, -40});
    r3d_endScene();
    checkFrame("gl_filled_model");
}

// Depth bias. The tilted plate carries coplanar markings that must win over it by
// draw order (bias too small: they z-fight). The wall is drawn first, because its
// origin is farther away, and must still hide the panels behind it (bias too large:
// they punch through). The bias grows with every primitive, about 20 units each at this
// depth, so the gap leaves room for all eight panels.
void test_coplanarFaces() {
    ModelBuilder plate(kOpcodeSorted);
    const auto onPlate = [](int x, int y) { return Vec3{x, y, y / 2 + x / 4}; };
    const auto rect = [&](int x0, int y0, int x1, int y1, int color) {
        plate.polygon({onPlate(x0, y0), onPlate(x1, y0), onPlate(x1, y1), onPlate(x0, y1)}, color);
    };
    rect(-1000, -1200, 1000, 1200, 8);
    for (int i = 0; i < 6; i++) rect(-840 + i * 280, -1000, -680 + i * 280, 1000, 1 + i);
    rect(-920, -120, 920, 120, 7);
    const R3DMesh plateMesh = plate.finish();

    ModelBuilder wall(kOpcodeSorted);
    wall.polygon({{-600, -800, -500}, {600, -800, -500}, {600, -800, 500}, {-600, -800, 500}}, 12);
    const R3DMesh wallMesh = wall.finish();
    ModelBuilder panels(kOpcodeSorted);
    for (int i = 0; i < 8; i++)
        panels.polygon({{-800 + i * 200, 0, -300}, {-640 + i * 200, 0, -300},
                        {-640 + i * 200, 0, 300}, {-800 + i * 200, 0, 300}}, 1 + i % 7);
    const R3DMesh panelMesh = panels.finish();

    graphicsDetails = DETAIL_LOW;
    mapDetailLevel = kLodFar;
    beginMainScene(&g_fullView, 0, 0, 0);
    submit(plateMesh, {-1300, 4000, -200});
    submit(wallMesh, {1300, 4800, 0}); // face at 4000
    submit(panelMesh, {1300, 4300, 0});
    r3d_endScene();
    checkFrame("gl_coplanar_faces");
}

// Horizon gradient in a banked view, and panels and a tracer fading into the haze.
void test_fogAndHorizon() {
    ModelBuilder panel(kOpcodeSorted);
    panel.polygon({{-160, 0, -160}, {0, 0, -160}, {0, 0, 160}, {-160, 0, 160}}, 1);
    panel.polygon({{0, 0, -160}, {160, 0, -160}, {160, 0, 160}, {0, 0, 160}}, 3);
    const R3DMesh mesh = panel.finish();

    graphicsDetails = DETAIL_VGA; // gradient sky
    mapDetailLevel = kLodFar;
    beginMainScene(&g_fullView, 0x0200, 0x0c00, 600);
    for (int i = 0; i < 7; i++)
        submit(mesh, {-700 + i * 400, 1200 + i * 1100, 500}, 0x1400);
    // Endpoints are Q16 camera space (right, up, depth).
    const R3DLine tracer = {-200L * 65536, -150L * 65536, 900L * 65536,
                            500L * 65536, 200L * 65536, 4000L * 65536, kNearShade + 4};
    r3d_submitLine(&tracer);
    r3d_endScene();
    checkFrame("gl_fog_horizon");
}

// A banked aircraft's shadow: flattened onto the ground, blended once per pixel where
// its faces overlap, and hidden by the block in front of it.
void test_shadow() {
    ModelBuilder ground(kOpcodeUnsorted);
    ground.polygon({{-3000, -3000, 0}, {3000, -3000, 0}, {3000, 3000, 0}, {-3000, 3000, 0}}, 12);
    ground.polygon({{-200, -3000, 0}, {200, -3000, 0}, {200, 3000, 0}, {-200, 3000, 0}}, 8);
    const R3DMesh groundMesh = ground.finish();
    ModelBuilder plane(kOpcodeSorted);
    plane.box({-40, -260, -30}, {40, 300, 30}, 1);                                              // fuselage
    plane.polygon({{0, 140, 0}, {-320, -120, 0}, {-320, -180, 0}, {320, -180, 0}, {320, -120, 0}}, 7); // wing
    plane.polygon({{0, -160, 20}, {0, -260, 20}, {0, -280, 160}, {0, -230, 160}}, 9);           // fin
    const R3DMesh planeMesh = plane.finish();
    ModelBuilder block(kOpcodeSorted);
    block.box({-90, -90, 0}, {90, 90, 200}, 1);
    const R3DMesh blockMesh = block.finish();

    graphicsDetails = DETAIL_LOW;
    mapDetailLevel = kLodObject;
    beginMainScene(&g_fullView, -0x1400, 0, 900);
    submit(groundMesh, {0, 1800, 0});
    submit(planeMesh, {60, 1700, 1}, 0x1600, 0, 0x1000, 1);
    submit(planeMesh, {-40, 1750, 380}, 0x1600, 0, 0x1000);
    submit(blockMesh, {330, 1350, 1});
    r3d_endScene();
    checkFrame("gl_shadow");
}

// Overlay lines, points, fills and labels on a 2D screen, drawn in call order.
void test_hudLines() {
    fillPage(kNearShade);
    r2d_vectorBeginFrame(R2D_COMPOSE_PAGE);
    require(r2d_vectorActive() != 0, "the GL backend draws the overlay natively");
    r2d_submitRect(200, 20, 290, 70, kNearShade + 3);
    r2d_submitLine(20, 20, 120, 20, kNearShade + 2);
    r2d_submitLine(120, 20, 120, 80, kNearShade + 2);
    r2d_submitLine(120, 80, 20, 80, kNearShade + 2);
    r2d_submitLine(20, 80, 20, 20, kNearShade + 2);
    r2d_submitLine(20, 20, 120, 80, kNearShade + 4);
    for (int i = 0; i < 9; i++) {
        r2d_submitLine(160, 100, 80 + i * 20, 190, kNearShade + 1 + i % 7);
        r2d_submitPoint(20 + i * 6, 100 + i * 4, kNearShade + 7);
    }
    r2d_submitLine(190, 30, 300, 60, kNearShade + 7); // over the filled rect
    static const float kLabel[8] = {250.0f, 100.5f, 285.5f, 112.0f, 280.0f, 128.5f, 244.5f, 117.0f};
    r2d_submitQuadF(kLabel, kNearShade + 5, 0, 0, kPageWidth, kPageHeight);
    checkFrame("gl_hud_lines", kMaxDiffPixelsOverlay);
}

// Everything in the MFD must be cut at its edge: the target model, the scope lines and
// the map fill all extend past their clip rect.
void test_mfdClipping() {
    ModelBuilder box(kOpcodeSorted);
    box.box({-140, -140, -140}, {140, 140, 140}, 1);
    const R3DMesh mesh = box.finish();

    fillPage(kNearShade + 8);
    graphicsDetails = DETAIL_LOW;
    mapDetailLevel = kLodObject;
    beginMainScene(&g_cockpitView, 0, 0, 0);
    submit(mesh, {0, 700, 0}, 0x1000);
    r3d_endScene();

    r2d_submitRect(232, 128, 304, 184, kNearShade + 14);
    const R3DScene target = {targetViewParams, 0, 0, 0, 0, 0, 0, 0};
    r3d_beginScene(&target);
    submit(mesh, {90, 700, -40}, 0x1000, 0x0800);
    r3d_endScene();

    r2d_submitRect(16, 128, 88, 184, kNearShade);
    static const short kFace[8] = {0, 150, 60, 110, 120, 160, 50, 198};
    r2d_submitPoly(kFace, 4, kNearShade + 2, 16, 128, 89, 185);
    for (int i = 0; i < 6; i++)
        r2d_submitScopeLine(-10.0f, 120.25f + i * 13.5f, 130.0f, 134.75f + i * 13.5f,
                            kNearShade + 7, 16, 128, 89, 185, 0.5f);
    r2d_submitScopeLine(52.5f, 100.0f, 30.0f, 199.0f, kNearShade + 4, 16, 128, 89, 185, 1.0f);
    checkFrame("gl_mfd_clipping");
}

// The cockpit page over the 3D: transparent only inside the viewport, with a sprite
// (index 0 transparent) and a line drawn on top afterwards.
void test_pageComposite() {
    ModelBuilder box(kOpcodeSorted);
    box.box({-200, -150, -200}, {200, 150, 200}, 1);
    const R3DMesh mesh = box.finish();

    SDL_Surface *page = gfx_getPageSurface(0);
    for (int y = 0; y < page->h; y++)
        for (int x = 0; x < page->w; x++)
            ((uint8 *)page->pixels)[(size_t)y * page->pitch + x] =
                (uint8)(kNearShade + ((x / 16 + y / 8) & 1 ? 8 : 10));

    R2DImage *sprite = r2d_registerImage(24, 24);
    require(sprite != nullptr, "sprite image");
    SDL_Surface *art = r2d_imageSurface(sprite);
    for (int y = 0; y < 24; y++)
        for (int x = 0; x < 24; x++) {
            const int d = (x - 12) * (x - 12) + (y - 12) * (y - 12);
            ((uint8 *)art->pixels)[(size_t)y * art->pitch + x] =
                (uint8)(d > 130 || d < 25 ? 0 : kNearShade + 4 + (x > 12));
        }

    graphicsDetails = DETAIL_VGA;
    mapDetailLevel = kLodObject;
    beginMainScene(&g_cockpitView, 0, 0, 400);
    submit(mesh, {-60, 900, 330}, 0x1000);
    r3d_endScene();
    r2d_submitImage(sprite, 0, 0, 24, 24, 148, 100, 0); // straddles the viewport edge
    r2d_submitImage(sprite, 0, 0, 24, 24, 40, 150, -1); // opaque: index 0 is drawn
    r2d_submitLine(100, 60, 220, 160, kNearShade + 7);
    checkFrame("gl_page_composite");
    r2d_releaseImage(sprite);
}

} // namespace

int main() {
    test_headless_gl_init();
    gfx_videoInit();
    const bool haveGl = std::strcmp(r3d_backendName(), "opengl1") == 0;
    const char *renderer = haveGl ? (const char *)glGetString(GL_RENDERER) : "none";
    if (!haveGl || !renderer || !std::strstr(renderer, "llvmpipe")) {
        std::cerr << "llvmpipe GL context unavailable (renderer: "
                  << (renderer ? renderer : "unknown") << ")\n";
        return test_running_in_ci() ? kTestFailureExitCode : TEST_SKIP_EXIT_CODE;
    }
    std::cout << renderer << ", " << (const char *)glGetString(GL_VERSION) << '\n';
    gfx_setMode13();
    setupPalette();

    test_groundSquareOnlyAtHighDetail();
    test_filledModel();
    test_coplanarFaces();
    test_fogAndHorizon();
    test_shadow();
    test_hudLines();
    test_mfdClipping();
    test_pageComposite();

    require(g_failedScenes == 0, "every GL scene matches its golden image");
    std::cout << "gl_render_behavior_tests passed\n";
    return 0;
}
