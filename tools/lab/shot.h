#pragma once

// Writes down what one frame puts on the screen, for picture.py: the camera, every line the mod drew, its texts, and in grey
// what the lab knows about the scene. Part of scenarios.cpp, and through it of replay.cpp.
//
//   shot <width> <height>
//   what <a sentence>
//   camera <16 numbers>      world to clip space, row vectors
//   line <x y z r g b a> <x y z r g b a>
//   lab <the same>
//   text <x> <y> <r g b a> <letters>
//   end
#include <format>

namespace Shot {
    struct Text {
        std::string m_Letters;
        SVector2 m_Position;
        SVector4 m_Color;
    };

    std::vector<Text> g_Texts;
    int g_Unknown = 0;

    void AddText(void*, const ZString& p_Letters, const SVector2& p_Position, const SVector4& p_Color, float, float, TextAlignment, TextAlignment) {
        g_Texts.push_back({ std::string(p_Letters.ToStringView()), p_Position, p_Color });
    }

    uint64_t AddUnknown() {
        ++g_Unknown;
        return 0;
    }

    // The stand-in only knows lines and lets every other call to the renderer pass without a word.
    void WatchRenderer() {
        std::replace(g_Renderer.m_Table.begin(), g_Renderer.m_Table.end(), reinterpret_cast<void*>(&DoNothing), reinterpret_cast<void*>(&AddUnknown));
        static const ZString s_Empty(std::string_view(""));
        g_Renderer.Set([](IRenderer* p) { p->DrawText2D(s_Empty, SVector2(), SVector4()); }, &AddText);
    }

    std::string Numbers(const LineVertex& v) {
        const float* f = v.m_Values;
        return std::format(" {:.9g} {:.9g} {:.9g} {:.9g} {:.9g} {:.9g} {:.9g}", f[0], f[1], f[2], f[3], f[4], f[5], f[6]);
    }

    class Writer {
    public:
        // Draws the frame once more, to have its texts and nothing from another one.
        explicit Writer(const char* p_What) {
            g_Texts.clear();
            g_Unknown = 0;
            Draw();
            m_Out = std::format("shot {} {}\nwhat {}\ncamera", g_Width, c_Height, p_What);
            for (const __m128& s_Row : g_ViewProjection)
                for (const float s_Value : std::bit_cast<std::array<float, 4>>(s_Row)) m_Out += std::format(" {:.9g}", s_Value);
            m_Out += "\n";
        }

        void AddLab(const SVector3& a, const SVector3& b, float p_Brightness) {
            const float g = p_Brightness;
            m_Out += "lab" + Numbers({ { a.x, a.y, a.z, g, g, g, 1.f } }) + Numbers({ { b.x, b.y, b.z, g, g, g, 1.f } }) + "\n";
        }

        // Where this NPC really is, from the made-up memory and not from the mod: the body, or a post when there are no bones to read.
        void AddBody(Npc& p_Npc) {
            constexpr float c_Post = 1.8f;
            const auto Joint = [&](int p_Id) {
                const V v = p_Npc.WorldOf(p_Npc.ModelOf(p_Npc.RigOf(p_Id)));
                return SVector3(v.x, v.y, v.z);
            };
            const auto IsThere = [&](int p_Id) { return p_Npc.Node(p_Id)[1] == p_Id; };
            const bool s_IsReadable = *reinterpret_cast<int32_t*>(p_Npc.X() + 0x10C) == 0;
            int s_Lines = 0;
            for (const auto& [s_From, s_To] : c_Bones) {
                if (!s_IsReadable || !IsThere(s_From) || !IsThere(s_To)) continue;
                AddLab(Joint(s_From), Joint(s_To), c_Body);
                ++s_Lines;
            }
            const SVector3 s_Foot = p_Npc.m_World.Trans;
            if (s_Lines == 0) return AddLab(s_Foot, s_Foot + SVector3(0.f, 0.f, c_Post), c_Body);
            AddHead(Joint(c_Bones[0].first));
        }

        // Empty when the mod drew something this can't show.
        std::string Finish() {
            if (g_Unknown || g_LineCount + 2 > g_Lines.size()) {
                printf(g_Unknown ? "the mod drew with a function of the renderer that a picture can't show\n" : "too many lines\n");
                return "";
            }
            for (size_t i = 0; i + 1 < g_LineCount; i += 2) m_Out += "line" + Numbers(g_Lines[i]) + Numbers(g_Lines[i + 1]) + "\n";
            for (const Text& t : g_Texts)
                m_Out += std::format("text {:.9g} {:.9g} {:.9g} {:.9g} {:.9g} {:.9g} {}\n", t.m_Position.x, t.m_Position.y, t.m_Color.x, t.m_Color.y,
                    t.m_Color.z, t.m_Color.w, t.m_Letters);
            return m_Out + "end";
        }

    private:
        static constexpr float c_Body = 0.42f;

        // A ring of 10 cm around the middle of the head, turned to the camera.
        void AddHead(const SVector3& p_Joint) {
            constexpr int c_Corners = 10;
            const auto& s_Camera = CurrentCamera()->m_mTransform;
            const auto Corner = [&](int i) {
                const float s_Angle = 6.2831853f * i / c_Corners;
                return p_Joint + SVector3(0.f, 0.f, 0.06f) + s_Camera.XAxis * (0.1f * std::cos(s_Angle)) + s_Camera.YAxis * (0.1f * std::sin(s_Angle));
            };
            for (int i = 0; i < c_Corners; ++i) AddLab(Corner(i), Corner(i + 1), c_Body);
        }

        std::string m_Out;
    };
}
