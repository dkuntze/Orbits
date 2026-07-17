#include <metal_stdlib>
using namespace metal;

struct Body4 { float4 pos; float4 vel; float mass; float _p0; float _p1; float _p2; };
struct Params { float dt; uint count; };

struct Body3 { float3 pos; float3 vel; float mass; };
struct Deriv { float3 dPos; float3 dVel; };
struct State { Body3 bMain; Body3 bSecondary; Body3 bCurrent; };

static float3 gravAccel(State s) {
    float3 dif = s.bMain.pos - s.bCurrent.pos;
    float d2 = dot(dif, dif); float inv = rsqrt(d2); float inv3 = inv*inv*inv;
    float3 a = dif * (s.bMain.mass * inv3);
    dif = s.bSecondary.pos - s.bCurrent.pos;
    d2 = dot(dif, dif); inv = rsqrt(d2); inv3 = inv*inv*inv;
    a += dif * (s.bSecondary.mass * inv3);
    return a;
}
static float3 secondaryAccel(State s) {
    float3 dif = s.bMain.pos - s.bCurrent.pos;
    float d2 = dot(dif, dif); float inv = rsqrt(d2); float inv3 = inv*inv*inv;
    return dif * (s.bMain.mass * inv3);
}
static Deriv evalDeriv(State s, uint index) {
    Deriv d; d.dPos = s.bCurrent.vel;
    d.dVel = (index != 1) ? gravAccel(s) : secondaryAccel(s);
    return d;
}
static State rk4(State s, uint index, float dt) {
    Deriv k1 = evalDeriv(s, index);
    Body3 b = s.bCurrent; b.pos += k1.dPos*(dt*0.5); b.vel += k1.dVel*(dt*0.5);
    State s2 = s; s2.bCurrent = b; Deriv k2 = evalDeriv(s2, index);
    b = s.bCurrent; b.pos += k2.dPos*(dt*0.5); b.vel += k2.dVel*(dt*0.5);
    s2 = s; s2.bCurrent = b; Deriv k3 = evalDeriv(s2, index);
    b = s.bCurrent; b.pos += k3.dPos*dt; b.vel += k3.dVel*dt;
    s2 = s; s2.bCurrent = b; Deriv k4 = evalDeriv(s2, index);
    s.bCurrent.pos += (dt/6.0)*(k1.dPos + 2.0*k2.dPos + 2.0*k3.dPos + k4.dPos);
    s.bCurrent.vel += (dt/6.0)*(k1.dVel + 2.0*k2.dVel + 2.0*k3.dVel + k4.dVel);
    return s;
}

kernel void integrate(const device Body4* curr [[buffer(0)]],
                       device Body4*       next [[buffer(1)]],
                       constant Params&    p    [[buffer(2)]],
                       uint idx [[thread_position_in_grid]]) {
    if (idx == 0 || idx >= p.count) return;
    Body3 mainB = { curr[0].pos.xyz, curr[0].vel.xyz, curr[0].mass };
    Body3 secB  = { curr[1].pos.xyz, curr[1].vel.xyz, curr[1].mass };
    Body3 curB  = { curr[idx].pos.xyz, curr[idx].vel.xyz, curr[idx].mass };
    State st = { mainB, secB, curB };
    st = rk4(st, idx, p.dt);
    next[idx] = Body4{ float4(st.bCurrent.pos, 0.0), float4(st.bCurrent.vel, 0.0),
                       st.bCurrent.mass, 0.0, 0.0, 0.0 };
}
