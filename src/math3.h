#pragma once
#include "lu/brick/model.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace cop2 {
using lu::brick::Vec3;
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
inline Vec3 operator*(Vec3 a, float b) { return {a[0]*b,a[1]*b,a[2]*b}; }
inline Vec3 operator*(Vec3 a, Vec3 b) { return {a[0]*b[0],a[1]*b[1],a[2]*b[2]}; }
inline float dot(Vec3 a, Vec3 b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline float length(Vec3 a) { return std::sqrt(dot(a,a)); }
inline Vec3 unit(Vec3 a) { float n=length(a); return n>0 ? a*(1.f/n) : Vec3{}; }
inline float peak(Vec3 a) { return std::max({a[0],a[1],a[2]}); }
inline float sat(float a) { return std::clamp(a,0.f,1.f); }
inline float linear(float a) { return a<=0.04045f ? a/12.92f : std::pow((a+.055f)/1.055f,2.4f); }
inline float srgb(float a) { return sat(a<=.0031308f ? a*12.92f : 1.055f*std::pow(a,1/2.4f)-.055f); }
inline Vec3 rgb(const lu::brick::Color& c) { return {linear(c[0]),linear(c[1]),linear(c[2])}; }
inline void set_rgb(lu::brick::Color& c, Vec3 a) { for(int k=0;k<3;++k) c[k]=srgb(a[k]); }
// SplitMix64 finalizer. Index streams by identity rather than worker or task order.
inline std::uint64_t mix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x = (x^(x>>27))*0x94d049bb133111ebULL;
    return x^(x>>31);
}
inline float random01(std::uint64_t key) { return float(mix64(key)>>40)*0x1p-24f; }
}
