#include "SpaceRenderer.hpp"
#include "stb_image.h"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <cstdio>

// ── Embedded GLSL shaders ─────────────────────────────────────────────────────
// Logarithmic depth buffer (Outerra technique) handles the extreme depth
// range of a solar-system scene without z-fighting.

static const char* BODY_VERT = R"glsl(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNorm;
layout(location=2) in vec2 aUV;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
out vec3  v_pos;
out vec3  v_norm;
out vec2  v_uv;
out float v_z;
void main(){
    vec4 wp = u_model * vec4(aPos, 1.0);
    v_pos  = wp.xyz;
    v_norm = mat3(transpose(inverse(u_model))) * aNorm;
    v_uv   = aUV;
    gl_Position = u_proj * u_view * wp;
    v_z = gl_Position.w;
}
)glsl";

static const char* BODY_FRAG = R"glsl(
#version 330 core
in vec3  v_pos;
in vec3  v_norm;
in vec2  v_uv;
in float v_z;
uniform vec3      u_color;
uniform vec3      u_sunPos;
uniform vec3      u_camPos;
uniform bool      u_emissive;
uniform bool      u_textured;
uniform sampler2D u_tex;
uniform float     u_far;
uniform float     u_alpha;
uniform float     u_tex_offset_u;
uniform bool      u_use_tex_alpha;
// Second texture layer (cloud overlay, ring, etc.)
uniform bool      u_has_overlay;
uniform sampler2D u_tex2;
uniform float     u_overlay_offset_u;
out vec4 fragColor;
void main(){
    gl_FragDepth = log2(max(1e-6, 1.0 + v_z)) / log2(u_far + 1.0);
    // Per-fragment spherical UV from world-space normal.
    // Each fragment computes its own UV, so no linear interpolation crosses
    // the 0→1 seam boundary between adjacent triangle strips.
    const float PI2 = 6.28318530718;
    vec3  sn   = normalize(v_norm);
    float uang = mod(atan(sn.z, sn.x + 1e-6) + PI2, PI2) / PI2;
    float vang = acos(clamp(sn.y, -1.0, 1.0)) / 3.14159265359;
    vec2  uv   = vec2(mod(uang + u_tex_offset_u, 1.0), vang);
    vec4 tex_sample = u_textured ? texture(u_tex, uv) : vec4(u_color, 1.0);
    vec3 base = u_textured ? tex_sample.rgb : u_color;
    float alpha = u_use_tex_alpha ? tex_sample.a : u_alpha;
    // Cloud overlay: alpha-blend over base using the cloud texture's own alpha
    if(u_has_overlay){
        vec2 uv2 = vec2(mod(uang + u_overlay_offset_u, 1.0), vang);
        vec4 ov = texture(u_tex2, uv2);
        base = mix(base, ov.rgb, ov.a);
    }
    if(u_emissive){ fragColor = vec4(base, alpha); return; }
    vec3  norm    = normalize(v_norm);
    vec3  ldir    = normalize(u_sunPos - v_pos);
    float diff    = max(dot(norm, ldir), 0.0);
    vec3  ambient = 0.08 * base;
    fragColor = vec4(ambient + diff*base, alpha);
}
)glsl";

static const char* LINE_VERT = R"glsl(
#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4  u_vp;
uniform float u_far;
out float v_z;
void main(){
    gl_Position  = u_vp * vec4(aPos, 1.0);
    v_z          = gl_Position.w;
    gl_PointSize = 2.0;
}
)glsl";

static const char* LINE_FRAG = R"glsl(
#version 330 core
in float v_z;
uniform vec4  u_color;
uniform float u_far;
out vec4 fragColor;
void main(){
    gl_FragDepth = log2(max(1e-6, 1.0 + v_z)) / log2(u_far + 1.0);
    fragColor = u_color;
}
)glsl";

// ── Init ──────────────────────────────────────────────────────────────────────

void SpaceRenderer::init(GLFWwindow* win, int width, int height) {
    m_w = width; m_h = height;

    // Scroll callback — stored on the window so we can reach the camera
    glfwSetWindowUserPointer(win, this);
    glfwSetScrollCallback(win, [](GLFWwindow* w, double /*xoff*/, double yoff) {
        auto* r = static_cast<SpaceRenderer*>(glfwGetWindowUserPointer(w));
        if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse) return;
        if (r->m_view == ViewMode::Standard)
            r->m_standard_cam.handleScroll((float)yoff);
        else if (r->m_view == ViewMode::Tactical)
            r->m_tac_cam.handleScroll((float)yoff);
        else
            r->m_nav_cam.handleScroll((float)yoff);
    });

    // Navigation camera — top-down, centred on the Sun
    m_nav_cam.target       = {0.f, 0.f, 0.f};
    m_nav_cam.distance     = 40.f;
    m_nav_cam.elevation    = 80.f;
    m_nav_cam.azimuth      = 0.f;
    m_nav_cam.max_distance = 60.f;

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_PROGRAM_POINT_SIZE);

    m_bodyShader = Shader(BODY_VERT, BODY_FRAG);
    m_lineShader = Shader(LINE_VERT, LINE_FRAG);

    m_sphere = Mesh::sphere();
    m_cross  = Mesh::crossMarker(0.08f);
    m_circle = Mesh::circle();

    // Saturn ring disc: inner 1.2× Saturn visual_radius, outer 2.3× (in AU)
    constexpr float SAT_VIS_R = 4.029e-4f;
    m_ring_disc = Mesh::disc(SAT_VIS_R * 1.2f, SAT_VIS_R * 2.3f);

    // Planet textures — stb_image loads top-to-bottom; flip so v=0 is north pole
    stbi_set_flip_vertically_on_load(false);
    auto tex = [this](const char* name, const char* file) {
        m_textures.push_back({name, loadTexture(
            std::string(ASSETS_DIR "/planet-textures/") .append(file).c_str())});
    };
    tex("Mercury",      "mercury.jpg");
    tex("Venus",        "venus_surface.jpg");
    tex("Earth",        "earth.jpg");
    tex("Mars",         "mars.jpg");
    tex("Jupiter",      "jupiter.jpg");
    tex("Saturn",       "saturn.jpg");
    tex("Uranus",       "uranus.jpg");
    tex("Neptune",      "neptune.jpg");
    tex("Earth_clouds", "clouds-texture.png");
    tex("Saturn_ring",  "saturn_ring_alpha.png");

    // ImGui
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui::GetStyle().WindowRounding = 4.f;
    ImGui::GetStyle().Alpha          = 0.92f;
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");
}

void SpaceRenderer::resize(int w, int h) { m_w = w; m_h = h; }

// ── Input ─────────────────────────────────────────────────────────────────────

void SpaceRenderer::processInput(GLFWwindow* win, const Spacecraft& /*ship*/) {
    bool orbit = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;

    double mx, my;
    glfwGetCursorPos(win, &mx, &my);
    glm::dvec2 mouse(mx, my);

    // On the rising edge of each drag, snap lastMouse to the current cursor
    // position so the first delta is zero — no camera jump at drag start.
    bool just_pressed = orbit && !m_rightDown;
    if (just_pressed) m_lastMouse = mouse;

    // Standard camera: decouple on drag start so the camera stays in place
    // while the user rotates, giving a free-look vantage point.
    if (m_view == ViewMode::Standard && just_pressed && !ImGui::GetIO().WantCaptureMouse) {
        m_standard_cam.decouple();
    }

    if (orbit && !just_pressed && !ImGui::GetIO().WantCaptureMouse) {
        glm::dvec2 delta = mouse - m_lastMouse;
        if (m_view == ViewMode::Standard)
            m_standard_cam.handleMouse((float)delta.x, (float)delta.y);
        else if (m_view == ViewMode::Tactical)
            m_tac_cam.handleMouse((float)delta.x, (float)delta.y);
        else
            m_nav_cam.handleMouse((float)delta.x, (float)delta.y);
    }

    // On drag release, update the decouple timer so the camera stays free
    // for DECOUPLE_DECAY_S seconds before snapping back to the ship.
    bool just_released = !orbit && m_rightDown;
    if (m_view == ViewMode::Standard && just_released) {
        m_standard_cam.setLastInteract(glfwGetTime());
    }

    m_lastMouse = mouse;
    m_rightDown = orbit;

    if (glfwGetKey(win, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(win, GLFW_TRUE);
}

// ── Texture helpers ───────────────────────────────────────────────────────────

GLuint SpaceRenderer::loadTexture(const char* path) {
    int w, h, ch;
    unsigned char* data = stbi_load(path, &w, &h, &ch, 4);  // always load as RGBA
    if (!data) {
        std::fprintf(stderr, "Texture load failed: %s\n", path);
        return 0;
    }
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,     GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,     GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
    stbi_image_free(data);
    return id;
}

GLuint SpaceRenderer::findTexture(std::string_view name) const {
    for (const auto& e : m_textures)
        if (e.name == name) return e.id;
    return 0;
}

// ── Draw helpers ──────────────────────────────────────────────────────────────

void SpaceRenderer::drawBody(const BodyVisual& vis, glm::vec3 pos,
                              const glm::mat4& view, const glm::mat4& proj,
                              glm::vec3 sun, glm::vec3 cam, bool emissive,
                              float alpha, GLuint tex_id,
                              float tex_offset_u, bool use_tex_alpha,
                              GLuint overlay_tex_id, float overlay_offset_u)
{
    glm::mat4 model =
        glm::translate(glm::mat4(1.f), pos) *
        glm::scale(glm::mat4(1.f), glm::vec3(vis.visual_radius));
    m_bodyShader.use();
    m_bodyShader.setMat4("u_model", model);
    m_bodyShader.setMat4("u_view",  view);
    m_bodyShader.setMat4("u_proj",  proj);
    m_bodyShader.setVec3("u_color",  vis.color);
    m_bodyShader.setVec3("u_sunPos", sun);
    m_bodyShader.setVec3("u_camPos", cam);
    m_bodyShader.setBool("u_emissive",       emissive);
    m_bodyShader.setBool("u_textured",       tex_id != 0);
    m_bodyShader.setFloat("u_far",           m_standard_cam.far_plane);
    m_bodyShader.setFloat("u_alpha",         alpha);
    m_bodyShader.setFloat("u_tex_offset_u",  tex_offset_u);
    m_bodyShader.setBool("u_use_tex_alpha",  use_tex_alpha);
    m_bodyShader.setBool("u_has_overlay",    overlay_tex_id != 0);
    m_bodyShader.setFloat("u_overlay_offset_u", overlay_offset_u);
    if (tex_id) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_id);
        m_bodyShader.setInt("u_tex", 0);
    }
    if (overlay_tex_id) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, overlay_tex_id);
        m_bodyShader.setInt("u_tex2", 1);
    }
    m_sphere.draw();
    if (overlay_tex_id) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0); }
    if (tex_id)         { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0); }
}

void SpaceRenderer::drawRing(glm::vec3 pos, const glm::mat4& view, const glm::mat4& proj,
                              glm::vec3 sun, glm::vec3 cam,
                              GLuint tex_id, float tex_offset_u)
{
    glm::mat4 model = glm::translate(glm::mat4(1.f), pos);
    m_bodyShader.use();
    m_bodyShader.setMat4("u_model", model);
    m_bodyShader.setMat4("u_view",  view);
    m_bodyShader.setMat4("u_proj",  proj);
    m_bodyShader.setVec3("u_color",  {1.f, 1.f, 1.f});
    m_bodyShader.setVec3("u_sunPos", sun);
    m_bodyShader.setVec3("u_camPos", cam);
    m_bodyShader.setBool("u_emissive",       false);
    m_bodyShader.setBool("u_textured",       tex_id != 0);
    m_bodyShader.setFloat("u_far",           m_standard_cam.far_plane);
    m_bodyShader.setFloat("u_alpha",         1.f);
    m_bodyShader.setFloat("u_tex_offset_u",  tex_offset_u);
    m_bodyShader.setBool("u_use_tex_alpha",  true);
    if (tex_id) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_id);
        m_bodyShader.setInt("u_tex", 0);
    }
    glDisable(GL_CULL_FACE);
    m_ring_disc.draw();
    glEnable(GL_CULL_FACE);
    if (tex_id) glBindTexture(GL_TEXTURE_2D, 0);
}

// ── Flash events ─────────────────────────────────────────────────────────────

void SpaceRenderer::triggerFlash(const std::string& planet_name, double sim_t,
                                  const SolarSystem& sys, const Spacecraft& ship)
{
    Vec3 ppos  = sys.getPosition(planet_name, sim_t);
    double dist = (ship.position() - ppos).length();
    FlashEvent f;
    f.planet_name = planet_name;
    f.pos_emit    = ppos;
    f.t_emitted   = sim_t;
    f.t_arrive    = sim_t + dist / Constants::C;
    f.real_arrive = 0.f;
    f.arrived     = false;
    m_flashes.push_back(std::move(f));
}

// ── Main render ───────────────────────────────────────────────────────────────

void SpaceRenderer::render(double sim_t,
                           const SolarSystem& sys,
                           const Spacecraft& ship,
                           const LightCone& observer,
                           GLFWwindow* /*win*/)
{
    double now = glfwGetTime();  // real-time clock for camera decouple timer

    // Standard view: use the ship's solar-frame position as the double-precision
    // rendering origin.  All body offsets are subtracted in double before the
    // float cast, so the ~100 km float precision loss at 1 AU is eliminated.
    m_scene_origin = (m_view == ViewMode::Standard)
                   ? ship.position() : Vec3{0.0, 0.0, 0.0};

    // Standard camera target is always scene origin (the ship).
    m_standard_cam.target = {0.f, 0.f, 0.f};

    glViewport(0, 0, m_w, m_h);
    if (m_view == ViewMode::Tactical) {
        // Tactical view is drawn entirely as a to-scale overlay (dots and
        // symbols), so there's no 3D scene pass.
        m_standard_cam.resetDecouple();
        glClearColor(0.01f, 0.02f, 0.05f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        renderImGui(sim_t, sys, ship, observer, now);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        return;
    }
    if (m_view == ViewMode::Navigation)
        glClearColor(0.f, 0.02f, 0.07f, 1.f);
    else
        glClearColor(0.f, 0.f, 0.015f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Keep near plane at 1/1000th of camera distance for each view.
    float aspect = (m_h > 0) ? (float)m_w / (float)m_h : 1.f;
    glm::mat4 view, proj;
    glm::vec3 cam;
    if (m_view == ViewMode::Standard) {
        m_standard_cam.near_plane = std::max(1.0e-13f, m_standard_cam.distance * 0.001f);
        view = m_standard_cam.viewMatrix(now);
        proj = m_standard_cam.projMatrix(aspect);
        cam  = m_standard_cam.position(now);
    } else {
        // When switching away from Standard, reset any decoupled state.
        m_standard_cam.resetDecouple();
        m_nav_cam.near_plane = std::max(1.0e-13f, m_nav_cam.distance * 0.001f);
        view = m_nav_cam.viewMatrix();
        proj = m_nav_cam.projMatrix(aspect);
        cam  = m_nav_cam.position();
    }

    // Sun scene position: illustrative origin in solar view, real offset in standard.
    glm::vec3 sun_scene = (m_view == ViewMode::Navigation)
                        ? glm::vec3{0.f, 0.f, 0.f}
                        : toAU_rel(Vec3{0.0, 0.0, 0.0}, m_scene_origin);

    if (m_view == ViewMode::Navigation)
        renderNavigationScene(sim_t, sys, ship, observer, view, proj, cam, sun_scene);
    else
        renderStandardScene(sim_t, sys, ship, observer, view, proj, cam, sun_scene);

    // ImGui overlay
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    renderImGui(sim_t, sys, ship, observer, now);
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

// ── ImGui overlay ─────────────────────────────────────────────────────────────

void SpaceRenderer::renderImGui(double sim_t,
                                const SolarSystem& sys,
                                const Spacecraft& ship,
                                const LightCone& observer,
                                double now)
{
    renderImGuiClock(sim_t);
    renderImGuiShipStatus(sim_t, sys, ship, observer);
    renderImGuiHelp();
    renderImGuiFlashTester(sim_t, sys, ship);
    renderImGuiRouteMenu(sim_t, sys, ship);
    renderImGuiViewSwitcher(sim_t, sys, ship);
    renderImGuiEconomy(sim_t);

    if (m_view == ViewMode::Standard)
        renderImGuiStandard(sim_t, sys, ship, observer, now);
    else if (m_view == ViewMode::Navigation)
        renderImGuiNavigation(sim_t, sys, ship, observer);
    else if (m_view == ViewMode::Tactical)
        renderImGuiTactical(sim_t, sys, ship, observer);
}
