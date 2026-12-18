// Skeleton tests, included by bone_read_test.cpp after its helpers (Npc, g_Reader, CHECK). Not shipped.

// Global ID of each SkeletonJoint (the research's table A), for the expected positions. Chest 4, neck 5.
const int c_TestJointIds[c_SkeletonJointCount] = { 1, 4, 5, 7, 25, 29, 33, 50, 54, 58, 8, 12, 13, 16, 20, 21 };
const char* c_TestJointNames[c_SkeletonJointCount] = { "pelvis", "chest", "neck", "head", "l_upperarm", "l_forearm",
    "l_hand", "r_upperarm", "r_forearm", "r_hand", "l_thigh", "l_calf", "l_foot", "r_thigh", "r_calf", "r_foot" };

float Dist(const SVector3& a, V b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
float Dist(const SVector3& a, const SVector3& b) { return Dist(a, V { b.x, b.y, b.z }); }

BoneFail RunSkeleton(Npc& p_Npc, SkeletonPose& p_Model, SkeletonPose& p_World) {
    g_Reader.BeginFrame();
    BoneFail why = BoneFail::Count;
    bool ok = g_Reader.TryGetSkeleton(p_Npc.Actor(), p_Npc.m_World, p_Model, p_World, why);
    if (ok != (why == BoneFail::None)) { ++g_Fail; printf("FAIL: skeleton return value disagrees with reason\n"); }
    return why;
}

// Every present joint against the textbook walk. Returns the largest error; p_ExpectAbsent lists the absent joints.
float CheckJoints(Npc& p_Npc, const SkeletonPose& p_World, uint32_t p_ExpectAbsent, int p_NeckId = 5, int p_ChestId = 4) {
    float worst = 0;
    for (size_t j = 0; j < c_SkeletonJointCount; ++j) {
        const bool expect = (p_ExpectAbsent >> j & 1u) == 0;
        CHECK(p_World.Has(SkeletonJoint(j)) == expect, "joint %s present %d, expected %d", c_TestJointNames[j],
              p_World.Has(SkeletonJoint(j)), expect);
        if (!expect || !p_World.Has(SkeletonJoint(j))) continue;
        const int id = SkeletonJoint(j) == SkeletonJoint::Neck ? p_NeckId : SkeletonJoint(j) == SkeletonJoint::Chest ? p_ChestId : c_TestJointIds[j];
        worst = std::max(worst, Dist(p_World.m_Joints[j], p_Npc.WorldOf(p_Npc.ModelOf(p_Npc.RigOf(id)))));
    }
    return worst;
}

constexpr uint32_t Bit(SkeletonJoint j) { return 1u << uint32_t(j); }

void ExpectSkeleton(const char* p_Name, Npc& p_Npc, uint32_t p_ExpectAbsent = 0, int p_NeckId = 5, int p_ChestId = 4) {
    SkeletonPose m, w;
    BoneFail why = RunSkeleton(p_Npc, m, w);
    float err = why == BoneFail::None ? CheckJoints(p_Npc, w, p_ExpectAbsent, p_NeckId, p_ChestId) : -1.f;
    CHECK(why == BoneFail::None && err < 1e-4f, "%s: '%s', err %g", p_Name, BoneFailName(why), err);
    const SVector3& head = w.m_Joints[size_t(SkeletonJoint::Head)];
    float span = 0, lowFoot = 99;
    for (SkeletonJoint f : { SkeletonJoint::LeftFoot, SkeletonJoint::RightFoot }) {
        if (!w.Has(f)) continue;
        span = std::max(span, Dist(head, w.m_Joints[size_t(f)]));
        lowFoot = std::min(lowFoot, w.m_Joints[size_t(f)].z - p_Npc.m_World.Trans.z);
    }
    int present = 0;
    for (size_t j = 0; j < c_SkeletonJointCount; ++j) present += w.Has(SkeletonJoint(j));
    printf("  %-42s -> %s, %d joints, head %.3f m above the foot, head to farther foot %.3f m, lowest foot %+.3f m, "
           "err %.1e\n", p_Name, BoneFailName(why), present, head.z - p_Npc.m_World.Trans.z, span, lowFoot, err);
}

void ExpectSkeletonFail(const char* p_Name, Npc& p_Npc, BoneFail p_Expected) {
    SkeletonPose m, w;
    BoneFail why = RunSkeleton(p_Npc, m, w);
    CHECK(why == p_Expected, "%s: got '%s', expected '%s'", p_Name, BoneFailName(why), BoneFailName(p_Expected));
    printf("  %-42s -> %s\n", p_Name, BoneFailName(why));
}

void SkeletonTests() {
    printf("\nSkeleton (TryGetSkeleton):\n");
    Npc a;
    a.Build(Posture::Standing); ExpectSkeleton("standing, yaw 30", a);
    a.Build(Posture::Standing, 200.f); ExpectSkeleton("standing, yaw 200", a);
    a.Build(Posture::Seated); ExpectSkeleton("seated", a);
    a.Build(Posture::Lying); ExpectSkeleton("lying flat", a);
    a.Build(Posture::Standing); a.Node(33)[1] = 9999;
    ExpectSkeleton("l_hand ID 33 not in map (drop the joint)", a, Bit(SkeletonJoint::LeftHand));
    a.Build(Posture::Standing); a.Pose()[29].m_Rot[3] = 3.f;
    ExpectSkeleton("bad quaternion on l_forearm (drop 2 joints)", a, Bit(SkeletonJoint::LeftForearm) | Bit(SkeletonJoint::LeftHand));
    a.Build(Posture::Standing); a.Node(5)[1] = 9999; ExpectSkeleton("neck ID 5 missing, neck1 6 used", a, 0, 6);
    a.Build(Posture::Standing); a.Node(5)[1] = 9999; a.Node(6)[1] = 9998; ExpectSkeleton("neck 5 and 6 missing", a, Bit(SkeletonJoint::Neck));
    a.Build(Posture::Standing); a.Node(4)[1] = 9999; ExpectSkeleton("chest ID 4 missing, spine1 3 used", a, 0, 5, 3);
    a.Build(Posture::Standing); a.Node(4)[1] = 9999; a.Node(3)[1] = 9998; ExpectSkeletonFail("chest 4 and 3 missing", a, BoneFail::ChestMissing);
    a.Build(Posture::Standing); a.Pose()[a.RigOf(58)].m_Pos[0] = 3.f; ExpectSkeletonFail("r_hand flung 3 m", a, BoneFail::JointTooFar);
    a.Build(Posture::Standing); a.Pose()[12].m_Pos[2] = -1.5f; a.Pose()[20].m_Pos[2] = -1.5f;
    ExpectSkeletonFail("shins 1.5 m (figure 2.6 m)", a, BoneFail::ImplausibleFigure);
    a.Build(Posture::Standing); a.Pose()[a.RigOf(13)].m_Pos[2] = 0.6f; a.Pose()[a.RigOf(21)].m_Pos[2] = 0.6f;
    a.Pose()[12].m_Pos[2] = 0.f; a.Pose()[20].m_Pos[2] = 0.f;
    ExpectSkeletonFail("feet folded up to the chest (0.3 m)", a, BoneFail::ImplausibleFigure);
    a.Build(Posture::Standing); a.m_World.ZAxis = { 0, 0, 3 }; ExpectSkeletonFail("world matrix scaled x3", a, BoneFail::ImplausibleOffset);
    a.Build(Posture::Standing); *(int32_t*)(a.X() + 0x10C) = 1; ExpectSkeletonFail("busy flag", a, BoneFail::Busy);
    a.Build(Posture::Standing); *(uintptr_t*)(a.Bd()) += 8; ExpectSkeletonFail("bd vtable wrong", a, BoneFail::VtableMismatch);
    a.Build(Posture::Standing);
    for (int i = 0; i < a.n; ++i) { a.Pose()[i].m_Pos[0] = a.Pose()[i].m_Pos[1] = a.Pose()[i].m_Pos[2] = 0; }
    ExpectSkeletonFail("identity rig", a, BoneFail::IdentityRig);
    a.Build(Posture::Standing); a.Node(7)[1] = 9999; ExpectSkeletonFail("head ID 7 not in map", a, BoneFail::HeadMissing);
    {
        SkeletonPose m, w; BoneFail why;
        g_Reader.BeginFrame();
        g_Reader.TryGetSkeleton(0, a.m_World, m, w, why);
        CHECK(why == BoneFail::NullPointer, "skeleton actor 0: %s", BoneFailName(why));
        printf("  %-42s -> %s\n", "actor address 0", BoneFailName(why));
    }

    // Stored pose on a later matrix: model from yaw 30, placed with yaw 200 and 1 m along x, equals a fresh read there.
    {
        a.Build(Posture::Standing); SkeletonPose m, w; RunSkeleton(a, m, w);
        a.Build(Posture::Standing, 200.f); a.m_World.Trans.x += 1.f;
        SkeletonPose placed; BoneFail why = PlaceSkeleton(m, a.m_World, placed);
        float err = CheckJoints(a, placed, 0);
        CHECK(why == BoneFail::None && err < 1e-4f, "re-placed pose: %s err %g", BoneFailName(why), err);
        printf("  %-42s -> %s, err %.1e\n", "stored pose on a turned, moved matrix", BoneFailName(why), err);
        SMatrix43 bad = a.m_World; bad.Trans.z = NAN;
        why = PlaceSkeleton(m, bad, placed);
        CHECK(why == BoneFail::NotFinite, "re-placed NaN: %s", BoneFailName(why));
        printf("  %-42s -> %s\n", "stored pose on a NaN matrix", BoneFailName(why));
    }

    // One pose copy for a head read and a skeleton read of the same actor in one frame.
    {
        Npc b; b.Build(Posture::Standing); a.Build(Posture::Seated);
        SVector3 h; SkeletonPose m, w; BoneFail why;
        g_Reader.BeginFrame();
        g_Reader.TryGetHeadBone(a.Actor(), a.m_World, h, why);
        CHECK(g_Reader.ReusableActor() == a.Actor(), "memo after head read");
        uint32_t c0 = g_Reader.FrameStats().m_PoseCopies, q0 = g_Reader.FrameStats().m_PageQueries;
        bool ok = g_Reader.TryGetSkeleton(a.Actor(), a.m_World, m, w, why);
        uint32_t c1 = g_Reader.FrameStats().m_PoseCopies, q1 = g_Reader.FrameStats().m_PageQueries;
        CHECK(ok && c0 == 1 && c1 == 1 && CheckJoints(a, w, 0) < 1e-4f, "reuse: ok %d copies %u -> %u", ok, c0, c1);
        printf("  %-42s -> %s, pose copies %u after head, %u after skeleton, page queries +%u\n",
               "head then skeleton, same actor and frame", BoneFailName(why), c0, c1, q1 - q0);
        // Another actor's read in between ends the reuse.
        g_Reader.BeginFrame();
        g_Reader.TryGetHeadBone(a.Actor(), a.m_World, h, why);
        g_Reader.TryGetHeadBone(b.Actor(), b.m_World, h, why);
        g_Reader.TryGetSkeleton(a.Actor(), a.m_World, m, w, why);
        CHECK(g_Reader.FrameStats().m_PoseCopies == 3, "no reuse across actors: %u", g_Reader.FrameStats().m_PoseCopies);
        printf("  %-42s -> %s, pose copies %u (3 = no reuse)\n", "head a, head b, skeleton a", BoneFailName(why),
               g_Reader.FrameStats().m_PoseCopies);
        // A new frame ends it too.
        g_Reader.BeginFrame();
        g_Reader.TryGetHeadBone(a.Actor(), a.m_World, h, why);
        g_Reader.BeginFrame();
        CHECK(g_Reader.ReusableActor() == 0, "memo must end with the frame");
        g_Reader.TryGetSkeleton(a.Actor(), a.m_World, m, w, why);
        CHECK(g_Reader.FrameStats().m_PoseCopies == 1, "fresh copy next frame: %u", g_Reader.FrameStats().m_PoseCopies);
        printf("  %-42s -> %s, pose copies %u\n", "head read last frame, skeleton now", BoneFailName(why),
               g_Reader.FrameStats().m_PoseCopies);
        // The pose changes between the head read and the skeleton read: the reused copy reads as torn, the fresh
        // read takes the new pose.
        g_Reader.BeginFrame();
        g_Reader.TryGetHeadBone(a.Actor(), a.m_World, h, why);
        Q q = AxisAngle(1, 0, 0, 20.f); std::memcpy(a.Pose()[25].m_Rot, &q, 16);
        ok = g_Reader.TryGetSkeleton(a.Actor(), a.m_World, m, w, why);
        float err = ok ? CheckJoints(a, w, 0) : -1;
        CHECK(ok && err < 1e-4f && g_Reader.FrameStats().m_PoseCopies == 2, "reuse torn: %s err %g copies %u",
              BoneFailName(why), err, g_Reader.FrameStats().m_PoseCopies);
        printf("  %-42s -> %s, err %.1e, pose copies %u (reused, torn, read again)\n",
               "pose written between head and skeleton", BoneFailName(why), err, g_Reader.FrameStats().m_PoseCopies);
    }

    // Torn stress: a writer flips the whole pose between A (straight) and B (spine bent 25 deg, arms swung); every
    // accepted figure must be exactly A's or B's in all 16 joints.
    {
        Npc t; t.Build(Posture::Standing);
        std::vector<BoneReader::Entry> poseA(t.Pose(), t.Pose() + t.n);
        SkeletonPose figA, figB, m;
        CHECK(RunSkeleton(t, m, figA) == BoneFail::None, "torn A");
        for (int i : { 2, 3, 4, 5, 6, 25, 50 }) { Q q = AxisAngle(1, 0, 0, 25.f); std::memcpy(t.Pose()[i].m_Rot, &q, 16); }
        CHECK(RunSkeleton(t, m, figB) == BoneFail::None, "torn B");
        std::vector<BoneReader::Entry> poseB(t.Pose(), t.Pose() + t.n);
        const auto Same = [](const SkeletonPose& x, const SkeletonPose& y) {
            for (size_t j = 0; j < c_SkeletonJointCount; ++j) if (Dist(x.m_Joints[j], y.m_Joints[j]) > 1e-5f) return false;
            return x.m_Present == y.m_Present;
        };
        for (int mode = 0; mode < 2; ++mode) {
            const bool alwaysFlag = mode == 0;
            std::atomic<bool> stop = false;
            std::atomic<long> writes = 0;
            volatile int32_t* busy = (volatile int32_t*)(t.X() + 0x10C);
            std::thread writer([&] {
                bool useB = false;
                while (!stop) {
                    const auto& src = useB ? poseB : poseA;
                    const bool flag = alwaysFlag || (writes & 3) != 0;
                    if (flag) *busy = 1;
                    for (int i = 1; i < t.n; ++i) {
                        volatile float* dst = t.Pose()[i].m_Rot;
                        for (int k = 0; k < 4; ++k) dst[k] = src[i].m_Rot[k];
                    }
                    if (flag) *busy = 0;
                    useB = !useB;
                    ++writes;
                    auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(200);
                    while (std::chrono::steady_clock::now() < until) {}
                }
            });
            int ok = 0, mixed = 0, tornN = 0, busyN = 0, other = 0;
            auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (std::chrono::steady_clock::now() < until) {
                SkeletonPose w; BoneFail why = RunSkeleton(t, m, w);
                if (why == BoneFail::None) { if (Same(w, figA) || Same(w, figB)) ++ok; else ++mixed; }
                else if (why == BoneFail::Torn) ++tornN;
                else if (why == BoneFail::Busy) ++busyN;
                else ++other;
            }
            stop = true;
            writer.join();
            printf("  skeleton torn stress, gap 200 us, %s, 2 s: %d exact, %d MIXED, %d torn, %d busy, %d other "
                   "(%ld writes)\n", alwaysFlag ? "always busy flag" : "1 in 4 unflagged", ok, mixed, tornN, busyN, other,
                   writes.load());
            if (alwaysFlag) CHECK(mixed == 0, "skeleton torn stress: %d mixed figures accepted", mixed);
        }
    }
}

// The per-frame pass (SkeletonEsp::Update) over N NPCs in a ring around the player, each in its own 64 KB region.
void SchedulerTests() {
    printf("\nSkeleton ESP pass (SkeletonEsp::Update), all pages resident:\n");
    for (int count : { 10, 30, 40, 64 }) {
        for (int budget : { 12, 32 }) {
            if (count != 30 && budget == 32) continue;
            std::vector<Npc> npcs(count);
            std::vector<SkeletonActor> actors(count);
            for (int i = 0; i < count; ++i) {
                npcs[i].Build(i % 3 == 0 ? Posture::Seated : Posture::Standing, 10.f * i);
                npcs[i].m_World.Trans = { 5.f + 0.8f * i, 20.f + (i % 5), 3.f }; // 5 to 56 m out along x
                actors[i] = { npcs[i].Actor(), 0.f, npcs[i].m_World };
                const float dx = npcs[i].m_World.Trans.x, dy = npcs[i].m_World.Trans.y - 20.f;
                actors[i].m_DistanceSquared = dx * dx + dy * dy;
            }
            SkeletonEsp esp;
            static SkeletonFrame frame;
            const SVector3 cam { 0, 20, 4.7f }, fwd { 1, 0, 0 };
            const int frames = 600;
            int maxAge = 0, notDrawn = 0, drawnMin = 1 << 30, drawnMax = 0;
            double total = 0, worst = 0, readWorst = 0;
            uint64_t reads = 0, copies = 0, queries = 0, vq = 0;
            for (int f = 0; f < frames; ++f) {
                g_Reader.BeginFrame();
                // The aimbot's tracking read of one NPC first, as in the game frame.
                SVector3 h; BoneFail why;
                g_Reader.TryGetHeadBone(npcs[f % count].Actor(), npcs[f % count].m_World, h, why);
                esp.Update(g_Reader, actors.data(), actors.size(), 40.f, budget, &cam, &fwd, frame);
                if (f < 10) continue; // warm-up: the first frames fill the store
                total += frame.m_Stats.m_PassMicros; worst = std::max<double>(worst, frame.m_Stats.m_PassMicros);
                readWorst = std::max<double>(readWorst, frame.m_Stats.m_ReadMicrosMax);
                reads += frame.m_Stats.m_Reads; copies += frame.m_Stats.m_PoseCopies;
                queries += frame.m_Stats.m_PageQueries; vq += frame.m_Stats.m_VirtualQueries;
                for (size_t k = 0; k < frame.m_Count; ++k) {
                    if (frame.m_Figures[k].m_Drawable) maxAge = std::max<int>(maxAge, frame.m_Figures[k].m_Age);
                    else ++notDrawn;
                }
                drawnMin = std::min<int>(drawnMin, frame.m_Stats.m_Drawable);
                drawnMax = std::max<int>(drawnMax, frame.m_Stats.m_Drawable);
            }
            const int measured = frames - 10;
            int inRange = 0;
            for (auto& a : actors) inRange += a.m_DistanceSquared <= 1600.f;
            printf("  %2d NPCs (%2d within 40 m), budget %2d: %.1f reads/frame, pass %.1f us avg, %.1f worst, largest "
                   "read %.1f us; per read %.2f pose copies, %.1f page queries; VirtualQuery %llu; drawn %d to %d, "
                   "oldest pose drawn %d frames, figure-frames not drawn %d\n",
                   count, inRange, budget, double(reads) / measured, total / measured, worst, readWorst,
                   double(copies) / std::max<uint64_t>(reads, 1), double(queries) / std::max<uint64_t>(reads, 1),
                   (unsigned long long)vq, drawnMin, drawnMax, maxAge, notDrawn);
            CHECK(maxAge <= int(c_SkeletonMaxAgeFrames), "age cap broken: %d", maxAge);
            CHECK(frame.m_Stats.m_Reads <= uint32_t(budget), "budget broken: %u", frame.m_Stats.m_Reads);
            if (inRange <= budget * int(c_SkeletonMaxAgeFrames + 1))
                CHECK(notDrawn == 0, "%d NPCs, budget %d: %d figure-frames not drawn", count, budget, notDrawn);
        }
    }

    // Cone: an NPC behind the camera and one off to the side at 90 deg are not read; one ahead is.
    {
        Npc ahead, behind, side;
        ahead.Build(Posture::Standing); ahead.m_World.Trans = { 10, 20, 3 };
        behind.Build(Posture::Standing); behind.m_World.Trans = { -10, 20, 3 };
        side.Build(Posture::Standing); side.m_World.Trans = { 0, 35, 3 };
        SkeletonActor actors[] = { { ahead.Actor(), 100.f, ahead.m_World }, { behind.Actor(), 100.f, behind.m_World },
                                   { side.Actor(), 225.f, side.m_World } };
        SkeletonEsp esp; static SkeletonFrame frame;
        const SVector3 cam { 0, 20, 4.7f }, fwd { 1, 0, 0 };
        g_Reader.BeginFrame();
        esp.Update(g_Reader, actors, 3, 40.f, 12, &cam, &fwd, frame);
        CHECK(frame.m_Count == 1 && frame.m_Stats.m_Reads == 1, "cone: %zu figures, %u reads", frame.m_Count, frame.m_Stats.m_Reads);
        printf("  %-42s -> %zu figure, %u read\n", "cone: ahead, behind, 90 deg to the side", frame.m_Count, frame.m_Stats.m_Reads);
        g_Reader.BeginFrame();
        esp.Update(g_Reader, actors, 3, 5.f, 12, &cam, &fwd, frame);
        CHECK(frame.m_Count == 0 && frame.m_Stats.m_Reads == 0, "range 5 m: %zu", frame.m_Count);
        printf("  %-42s -> %zu figures, %u reads\n", "range 5 m (all 10 m or more out)", frame.m_Count, frame.m_Stats.m_Reads);
    }

    // Held pose: a figure whose reads start failing is drawn from its stored pose for 3 frames, then not drawn.
    {
        Npc n1; n1.Build(Posture::Standing);
        SkeletonActor actor { n1.Actor(), 100.f, n1.m_World };
        SkeletonEsp esp; static SkeletonFrame frame;
        g_Reader.BeginFrame();
        esp.Update(g_Reader, &actor, 1, 40.f, 12, nullptr, nullptr, frame);
        *(int32_t*)(n1.X() + 0x10C) = 1; // busy from now on
        actor.m_World.Trans.x += 0.5f;   // and it walks
        printf("  held pose, reads busy from frame 2:");
        int drawnFrames = 0;
        for (int f = 0; f < 5; ++f) {
            g_Reader.BeginFrame();
            esp.Update(g_Reader, &actor, 1, 40.f, 12, nullptr, nullptr, frame);
            const SkeletonFigure& fig = frame.m_Figures[0];
            drawnFrames += fig.m_Drawable;
            printf(" [%s, age %d, %s]", fig.m_Drawable ? "drawn" : "not drawn", fig.m_Age, BoneFailName(fig.m_LastRead));
            if (f == 0) {
                const float dx = fig.m_World.m_Joints[size_t(SkeletonJoint::Pelvis)].x;
                SkeletonPose m, w; BoneFail why; *(int32_t*)(n1.X() + 0x10C) = 0; n1.m_World = actor.m_World;
                g_Reader.BeginFrame(); g_Reader.TryGetSkeleton(n1.Actor(), n1.m_World, m, w, why);
                *(int32_t*)(n1.X() + 0x10C) = 1;
                CHECK(std::fabs(dx - w.m_Joints[size_t(SkeletonJoint::Pelvis)].x) < 1e-5f, "held pose follows the foot");
            }
        }
        printf("\n");
        CHECK(drawnFrames == 3, "held for %d frames, expected 3", drawnFrames);
        g_Reader.BeginFrame();
        esp.Clear();
        *(int32_t*)(n1.X() + 0x10C) = 0;
    }
}
