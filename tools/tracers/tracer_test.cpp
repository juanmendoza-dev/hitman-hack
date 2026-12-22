// Off-game test of the tracer maths (TracerMath.h from the AimAssist branch). The reference is a plain camera built
// here from yaw and pitch. Build and run with run.bat.
#include "TracerMath.h"

#include <cstdio>
#include <random>

struct V { double x, y, z; };
static double Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Camera { V right, up, forward; };

// World Z up. Yaw 0 looks along +Y, with +X on the right. Positive pitch looks up.
static Camera Look(double yaw, double pitch) {
    const double cy = cos(yaw), sy = sin(yaw), cp = cos(pitch), sp = sin(pitch);
    return { { cy, -sy, 0 }, { -sy * sp, -cy * sp, cp }, { sy * cp, cy * cp, sp } };
}

static const double c_Deg = 3.14159265358979 / 180;
static const float c_ScaleY = 1.7f, c_ScaleX = 1.7f * 9 / 16;
static int g_Failed = 0;

static Tracer::End Run(const Camera& c, V p) {
    return Tracer::FindEnd((float) Dot(p, c.right), (float) Dot(p, c.up), (float) Dot(p, c.forward), (float) p.z,
        c_ScaleX, c_ScaleY);
}

static void Check(bool ok, const char* name) {
    printf("%s  %s\n", ok ? "pass" : "FAIL", name);
    g_Failed += !ok;
}

// NPC at a bearing (degrees, clockwise from the view), distance and height from the camera.
static V Npc(double bearing, double distance, double height = -1.7) {
    return { distance * sin(bearing * c_Deg), distance * cos(bearing * c_Deg), height };
}

int main() {
    using enum Tracer::EndKind;
    const Camera level = Look(0, 0);
    auto show = [&](const char* name, Tracer::End e) { printf("      %-28s kind %d  (%.3f, %.3f)\n", name, (int) e.m_Kind, e.m_X, e.m_Y); };

    show("ahead 10 m", Run(level, Npc(0, 10)));
    show("left 90", Run(level, Npc(-90, 10)));
    show("left rear 135", Run(level, Npc(-135, 10)));
    show("left rear 170", Run(level, Npc(-170, 10)));
    show("behind 180", Run(level, Npc(180, 10)));
    show("1 m ahead, feet cut off", Run(level, Npc(5, 1)));
    show("behind, looking up 20", Run(Look(0, 20 * c_Deg), Npc(-175, 10)));

    Check(Run(level, Npc(0, 10)).m_Kind == OnScreen, "ahead ends at the feet");
    const auto close = Run(level, Npc(5, 1));
    Check(close.m_Kind == Edge && close.m_Y < -0.99f && close.m_X > 0 && close.m_X < 0.2f, "feet cut off: bottom edge, near the NPC");
    Check(Run(level, { 0, 0, 0 }).m_Kind == None, "NPC at the camera: no line");
    Check(Run(level, { NAN, 1, 1 }).m_Kind == None, "NaN: no line");

    std::mt19937 rng(1);
    auto rnd = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
    bool side = true, lower = true, inside = true, reference = true;
    int behind = 0, onScreen = 0;

    for (int i = 0; i < 1000000; ++i) {
        const Camera c = Look(rnd(-3.14, 3.14), rnd(-80, 80) * c_Deg);
        const V p { rnd(-100, 100), rnd(-100, 100), rnd(-15, 15) };
        const double r = Dot(p, c.right), u = Dot(p, c.up), f = Dot(p, c.forward);
        const auto e = Run(c, p);

        // On screen by the reference projection, away from the border where rounding decides.
        const double nx = r * c_ScaleX / f, ny = u * c_ScaleY / f, m = std::max(fabs(nx), fabs(ny));
        if (f > 0 && fabs(m - Tracer::c_ScreenInset) > 1e-3) reference &= (e.m_Kind == OnScreen) == (m < Tracer::c_ScreenInset);
        if (f <= 0) reference &= e.m_Kind != OnScreen;
        onScreen += e.m_Kind == OnScreen;

        if (e.m_Kind == Edge) {
            inside &= fabs(std::max(fabs(e.m_X), fabs(e.m_Y)) - Tracer::c_ScreenInset) < 1e-5;
            if (fabs(r) > 1e-3) side &= (e.m_X < 0) == (r < 0);
            if (f <= 0) { ++behind; lower &= e.m_Y <= 0; }
        }
    }
    printf("      %d on screen, %d behind\n", onScreen, behind);
    Check(reference, "on screen exactly when the reference projection says so");
    Check(side, "off screen or behind: always the NPC's own side");
    Check(lower, "behind: never in the upper half");
    Check(inside, "edge ends sit on the inset border");

    // Largest move of the end while the camera turns 0.01 degrees, NPC below the camera, 3 to 100 m away.
    double jump = 0;
    for (double pitch : { -40., -10., 0., 10., 40. })
        for (double distance : { 3., 10., 100. })
            for (double z : { -5., -1.7 }) {
                double px = 0, py = 0; bool has = false;
                for (double yaw = 0; yaw <= 360; yaw += 0.01) {
                    const Camera c = Look(yaw * c_Deg, pitch * c_Deg);
                    const V p { 0, distance, z };
                    const auto e = Run(c, p);
                    double x = e.m_X, y = e.m_Y;
                    if (e.m_Kind == OnScreen) {
                        const double f = Dot(p, c.forward);
                        x = Dot(p, c.right) * c_ScaleX / f; y = Dot(p, c.up) * c_ScaleY / f;
                    }
                    if (has) jump = std::max(jump, hypot(x - px, y - py));
                    px = x; py = y; has = true;
                }
            }
    printf("      largest move per 0.01 degrees: %.4f (screen is 2 wide)\n", jump);
    Check(jump < 0.03, "no jump while turning a full circle");

    printf(g_Failed ? "%d FAILED\n" : "ALL PASS\n", g_Failed);
    return g_Failed != 0;
}
