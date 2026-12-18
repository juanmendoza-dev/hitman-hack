#pragma once
// Test stub: the same members and layout as the SDK's SVector3 / SMatrix43 (ZMath.h), nothing else.
class SVector3 {
public:
    SVector3() : x(0.f), y(0.f), z(0.f) {}
    SVector3(float p_X, float p_Y, float p_Z) : x(p_X), y(p_Y), z(p_Z) {}
    float x, y, z;
};
class SMatrix43 {
public:
    SMatrix43() : XAxis(1.f, 0.f, 0.f), YAxis(0.f, 1.f, 0.f), ZAxis(0.f, 0.f, 1.f), Trans(0.f, 0.f, 0.f) {}
    SVector3 XAxis, YAxis, ZAxis, Trans;
};
static_assert(sizeof(SMatrix43) == 48);
