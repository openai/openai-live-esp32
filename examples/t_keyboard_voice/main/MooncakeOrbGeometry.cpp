/*
 * Animation geometry adapted from the l1_thinking_orb example in MooncakeUI,
 * itself adapted from thinking-orbs.
 *
 * MIT License
 * Copyright (c) 2026 Jakub Antalik
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "MooncakeOrbGeometry.hpp"

#include <algorithm>
#include <cmath>
namespace mooncake_orb {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTurn = 2.0f * kPi;

struct Vec3 {
  float x;
  float y;
  float z;

  Vec3 operator+(Vec3 other) const { return {x + other.x, y + other.y, z + other.z}; }
  Vec3 operator*(float factor) const { return {x * factor, y * factor, z * factor}; }
};

struct Projected {
  Vec2 center;
  float z;
};

float Unit(float value) { return std::clamp(value, 0.0f, 1.0f); }
float Frac(float value) { return value - std::floor(value); }
float Smooth(float value) { return value * value * (3.0f - 2.0f * value); }
float Depth(float z) { return Unit((z + 1.0f) * 0.5f); }
float Length(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

Vec3 Cross(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float Hash(int index, double seed) {
  const double value = std::sin(index * 12.9898 + seed * 78.233) * 43758.5453;
  return static_cast<float>(value - std::floor(value));
}

float Lerp(float a, float b, float amount) { return a + (b - a) * amount; }
float Noise(float x, float y) {
  const int ix = static_cast<int>(std::floor(x));
  const int iy = static_cast<int>(std::floor(y));
  const float fx = Smooth(x - ix);
  const float fy = Smooth(y - iy);
  return Lerp(Lerp(Hash(ix, iy), Hash(ix + 1, iy), fx),
                   Lerp(Hash(ix, iy + 1), Hash(ix + 1, iy + 1), fx), fy);
}

Vec3 SphereDirection(int i, int count) {
  constexpr float kGoldenAngle = 2.39996323f;
  const float y = 1.0f - 2.0f * (i + 0.5f) / count;
  const float radial = std::sqrt(1.0f - y * y);
  return {radial * std::cos(i * kGoldenAngle), y, radial * std::sin(i * kGoldenAngle)};
}

class Projector {
 public:
  Projector(float yaw, float tilt, float center, float radius)
      : sin_yaw_(std::sin(yaw)),
        cos_yaw_(std::cos(yaw)),
        sin_tilt_(std::sin(tilt)),
        cos_tilt_(std::cos(tilt)),
        center_(center),
        radius_(radius) {}

  Projected operator()(Vec3 v) const {
    const float x = v.x * cos_yaw_ + v.z * sin_yaw_;
    const float z = -v.x * sin_yaw_ + v.z * cos_yaw_;
    const float y = v.y * cos_tilt_ - z * sin_tilt_;
    return {{center_ + x * radius_, center_ - y * radius_}, v.y * sin_tilt_ + z * cos_tilt_};
  }

 private:
  float sin_yaw_;
  float cos_yaw_;
  float sin_tilt_;
  float cos_tilt_;
  float center_;
  float radius_;
};

struct Geometry {
  OrbFrame& frame;
  float center;
  float radius_scale;
  float density;

  int Count(int count) const { return std::max(2, static_cast<int>(std::round(count * density))); }

  void Add(Projected p, float radius, float brightness, float opacity = 1.0f) {
    frame.dots[frame.dot_count++] = {p.center, p.z, std::max(0.3f, radius * radius_scale),
                                     Unit(brightness), Unit(opacity)};
  }
};

void Working(Geometry& g, float t) {
  const Projector project(t * 0.12f, 0.3f, g.center, g.center * 0.82f);
  const int path_count = g.Count(kOrbitSamples);
  const int orbit_count = g.Count(kOrbitCount);
  for (int orbit = 0; orbit < orbit_count; ++orbit) {
    const float h1 = Hash(orbit, 1.7);
    const float h2 = Hash(orbit, 5.2);
    const float h3 = Hash(orbit, 8.9);
    const float radius = 0.45f + 0.52f * h1;
    const float azimuth = h1 * kTurn;
    const float y = 2.0f * h2 - 1.0f;
    const float radial = std::sqrt(1.0f - y * y);
    const Vec3 normal{radial * std::cos(azimuth), y, radial * std::sin(azimuth)};
    const Vec3 tangent{-normal.y, normal.x, 0.0f};
    const Vec3 u = tangent * (radius / std::max(1.0e-6f, Length(tangent)));
    const Vec3 v = Cross(normal, u);
    for (int i = 0; i < path_count; ++i) {
      const float angle = kTurn * i / path_count;
      const auto p = project(u * std::cos(angle) + v * std::sin(angle));
      const float depth = Depth(p.z / radius);
      g.Add(p, 0.92f + 0.20f * depth, 0.40f, 0.30f + 0.30f * depth);
    }
    const float speed = (0.25f + 0.55f * h3) * (h3 > 0.5f ? 1.0f : -1.0f);
    for (int i = 0; i < kOrbitParticles; ++i) {
      const float angle = t * speed + kTurn * i / kOrbitParticles + h2 * 6.0f;
      const auto p = project(u * std::cos(angle) + v * std::sin(angle));
      const float depth = Depth(p.z / radius);
      g.Add(p, 1.25f + 1.65f * depth, 0.70f + 0.24f * depth);
    }
  }
}

enum class Axis : uint8_t { kX, kY, kZ };

struct Move {
  Axis axis;
  float low;
  float sign;
};

constexpr std::array kMoves{
    Move{Axis::kY, 0.5f, 1.0f},   Move{Axis::kX, -1.0f, -1.0f}, Move{Axis::kZ, 0.0f, 1.0f},
    Move{Axis::kY, -0.5f, -1.0f}, Move{Axis::kZ, -1.0f, -1.0f}, Move{Axis::kX, 0.0f, 1.0f},
};

class Twist {
 public:
  explicit Twist(float t) {
    constexpr float kSlotSeconds = 0.42f;
    const float step = t / kSlotSeconds;
    const int slot = static_cast<int>(step);
    constexpr int kMoveCount = kMoves.size();
    if (slot >= 2 * kMoveCount) {
      return;
    }
    const bool undoing = slot >= kMoveCount;
    active_ = undoing ? 2 * kMoveCount - 1 - slot : slot;
    const float remaining = 1.0f - Unit(Frac(step) / 0.7f);
    const float eased = 1.0f - remaining * remaining * remaining;
    for (int i = 0; i <= active_; ++i) {
      const float amount = i == active_ ? (undoing ? 1.0f - eased : eased) : 1.0f;
      const float angle = kMoves[i].sign * kPi * 0.5f * amount;
      sine_[i] = std::sin(angle);
      cosine_[i] = std::cos(angle);
    }
  }

  bool Apply(Vec3& v) const {
    bool highlighted = false;
    for (int i = 0; i <= active_; ++i) {
      const Move& move = kMoves[i];
      const float c = cosine_[i];
      const float s = sine_[i];
      const float coordinate = move.axis == Axis::kX ? v.x : move.axis == Axis::kY ? v.y : v.z;
      if (coordinate < move.low || coordinate >= move.low + 0.5f) {
        continue;
      }
      highlighted = i == active_;
      switch (move.axis) {
        case Axis::kX:
          v = {v.x, v.y * c - v.z * s, v.y * s + v.z * c};
          break;
        case Axis::kY:
          v = {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
          break;
        case Axis::kZ:
          v = {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
          break;
      }
    }
    return highlighted;
  }

 private:
  std::array<float, kMoves.size()> sine_{};
  std::array<float, kMoves.size()> cosine_{};
  int active_ = -1;
};

void Lattice(Geometry& g, State state, float t) {
  const bool searching = state == State::kSearching;
  const bool solving = state == State::kSolving;
  const bool listening = state == State::kListening;
  const float yaw = t * (searching ? 0.50f : solving ? 0.55f : 0.18f);
  const float tilt = searching ? 0.4f + 0.06f * std::sin(t * 0.35f)
                     : solving ? 0.35f + 0.1f * std::sin(t * 0.9f)
                               : 0.38f;
  const Projector project(yaw, tilt, g.center, g.center * (listening ? 0.874f : 0.82f));
  const Twist twist(solving ? t : 10.0f);
  const float scan = t * (0.5f + 1.2f * 4.08f) - yaw;
  const int rings = g.Count(searching ? 11 : 9);
  const int longitude_density = g.Count(searching ? 28 : 24);
  for (int ring = 0; ring <= rings; ++ring) {
    const float latitude = kPi * (static_cast<float>(ring) / rings - 0.5f);
    const float radial = std::cos(latitude);
    const float y = std::sin(latitude);
    const int count = std::max(1, static_cast<int>(std::round(radial * longitude_density)));
    const float wave = listening ? 0.62f * std::sin(t * 2.1f - ring * 0.52f) +
                                       0.38f * std::sin(t * 1.27f + ring * 0.83f)
                                 : 0.0f;
    const float crest = std::max(0.0f, wave);
    for (int i = 0; i < count; ++i) {
      const float longitude = kTurn * i / count;
      Vec3 point{radial * std::cos(longitude), y, radial * std::sin(longitude)};
      const bool active = solving && twist.Apply(point);
      if (listening) {
        point = point * (0.88f + 0.105f * wave);
      }
      const auto p = project(point);
      const float depth = Depth(p.z);
      float radius = 0.68f + 1.80f * depth;
      float brightness = 0.38f + 0.54f * depth;
      float opacity = 1.0f;
      if (searching) {
        const float angle = std::remainder(longitude - scan, kTurn);
        const float boost =
            std::exp(-angle * angle / 0.18f) * (0.30f + 0.70f * std::max(0.0f, p.z));
        radius = 1.15f * (radius + boost);
        brightness += 0.20f * boost;
        opacity = 0.45f + 0.55f * boost;
      } else if (listening) {
        radius *= 1.0f + 0.4f * crest;
        brightness = 0.34f + 0.56f * depth + 0.10f * crest;
      } else if (active) {
        radius += 0.35f;
        brightness += 0.14f;
      }
      g.Add(p, radius, brightness, opacity);
    }
  }
}

void Connecting(Geometry& g, float t) {
  constexpr float kThreshold = 0.72f;
  const Projector project(t * 0.12f, 0.32f, g.center, g.center * 0.80f);
  std::array<Vec3, kNodeCount> positions;
  std::array<float, kNodeCount> depth_z;
  const int node_count = std::max(8, g.Count(kNodeCount));
  for (int i = 0; i < node_count; ++i) {
    const Vec3 base = SphereDirection(i, node_count);
    const Vec3 drift{Noise(i * 0.31f + 9.0f, t * 0.24f) - 0.5f,
                     Noise(i * 0.53f + 27.0f, t * 0.21f) - 0.5f,
                     Noise(i * 0.77f + 55.0f, t * 0.27f) - 0.5f};
    const Vec3 position = base + drift * 0.6f;
    positions[i] = position * (1.0f / Length(position));
    const auto p = project(positions[i]);
    g.frame.nodes[i] = p.center;
    depth_z[i] = p.z;
    const float depth = Depth(p.z);
    const float pulse = 1.0f + 0.25f * std::sin(t * 1.4f + i * 2.7f);
    g.Add(p, (1.33f + 1.71f * depth) * pulse, 0.45f + 0.45f * depth);
  }
  for (int i = 0; i < node_count; ++i) {
    for (int j = i + 1; j < node_count; ++j) {
      const float distance = Length(positions[i] + positions[j] * -1.0f);
      if (distance >= kThreshold) {
        continue;
      }
      const float depth = Depth((depth_z[i] + depth_z[j]) * 0.5f);
      const float opacity = (1.0f - distance / kThreshold) * (0.4f + 0.56f * depth);
      g.frame.edges[g.frame.edge_count++] = {static_cast<uint8_t>(i), static_cast<uint8_t>(j),
                                             static_cast<uint8_t>(opacity * 255.0f + 0.5f)};
    }
  }
  // These strides select nearby Fibonacci nodes without changing partners mid-flight.
  constexpr std::array kNeighborStrides{3, 5, 8};
  for (int packet = 0; packet < 5; ++packet) {
    const float phase = t * 0.55f + packet * 7.31f;
    const float progress = Frac(phase);
    const int segment = static_cast<int>(phase);
    const int stride = kNeighborStrides[segment % kNeighborStrides.size()];
    const int start_count = node_count - stride;
    const int first = std::min(start_count - 1,
                               static_cast<int>(Hash(segment, packet * 3.1 + 1.7) * start_count));
    const int second = first + stride;
    const float distance = Length(positions[first] + positions[second] * -1.0f);
    if (distance >= kThreshold) {
      continue;
    }
    const Vec2 a = g.frame.nodes[first];
    const Vec2 b = g.frame.nodes[second];
    const float z = Lerp(depth_z[first], depth_z[second], progress);
    const float depth = Depth(z);
    const float envelope =
        Unit(std::min(progress, 1.0f - progress) * 9.0f) * Unit((kThreshold - distance) * 9.0f);
    const Projected p{{Lerp(a.x, b.x, progress), Lerp(a.y, b.y, progress)}, z};
    g.Add(p, 2.0f + 1.7f * depth, 0.97f, envelope * (0.55f + 0.45f * depth));
  }
}

void GhostSphere(Geometry& g, const Projector& project, int count) {
  for (int i = 0; i < count; ++i) {
    const auto p = project(SphereDirection(i, count));
    g.Add(p, 0.90f, 0.28f, 0.12f + 0.26f * Depth(p.z));
  }
}

void Weaving(Geometry& g, float t) {
  const Projector project(t * 0.4f, 0.3f, g.center, g.center * 0.76f);
  GhostSphere(g, project, g.Count(75));
  const int count = g.Count(26);
  for (int strand = 0; strand < 3; ++strand) {
    const float phase = kTurn * strand / 3.0f;
    for (int i = 0; i < count; ++i) {
      const float y = (2.0f * Frac(static_cast<float>(i) / count + t * 0.045f) - 1.0f) * 0.96f;
      const float angle = y * kPi * 3.0f + phase;
      const float radial = std::sqrt(1.0f - y * y);
      const float weave = 1.0f + 0.075f * std::sin(2.0f * angle + t * 0.8f);
      const auto p = project(Vec3{radial * std::cos(angle), y, radial * std::sin(angle)} * weave);
      const float depth = Depth(p.z);
      const float fade = Unit((1.0f - std::abs(y)) / 0.1f);
      g.Add(p, 1.2f + 1.8f * depth, 0.45f + 0.45f * depth, fade * (0.45f + 0.55f * depth));
    }
  }
}

void Ribbon(Geometry& g, float t, bool face_on) {
  constexpr float kCameraTilt = 0.30f;
  const Projector project(0.0f, kCameraTilt, g.center, g.center * 0.78f);
  if (!face_on) {
    GhostSphere(g, project, g.Count(38));
  }
  const float tilt = face_on ? -kCameraTilt : 0.55f;
  const Vec3 u{1.0f, 0.0f, 0.0f};
  const Vec3 v{0.0f, std::cos(tilt), std::sin(tilt)};
  const Vec3 normal = Cross(u, v);
  const float wave_scale = face_on ? 0.368f : 1.0f;
  const float base_radius = face_on ? 1.0f / (1.0f + 0.85f * 0.23f * wave_scale) : 1.0f;
  const int lanes = g.Count(face_on ? 11 : 12);
  const int segments = g.Count(38);
  for (int i = 0; i < lanes; ++i) {
    const float center_lane = i - (lanes - 1) * 0.5f;
    const float edge = std::abs(center_lane) * 2.0f / (lanes - 1);
    for (int k = 0; k < segments; ++k) {
      const float a = kTurn * k / segments;
      const float wave = wave_scale * (0.16f * std::sin(a * 3.0f - t * 1.7f + i * 0.22f) +
                                       0.07f * std::sin(a * 5.0f + t * 1.1f));
      const float radial = base_radius * (face_on ? 1.0f + wave : 1.0f);
      const float offset = center_lane * 0.075f + (face_on ? 0.0f : wave);
      const Vec3 point = u * std::cos(a) + v * std::sin(a) + normal * offset;
      const auto p = project(point * (radial / std::sqrt(1.0f + offset * offset)));
      const float depth = Depth(p.z);
      const float brightness = 0.48f + 0.44f * depth - 0.18f * edge;
      const float radius = (1.1f + 1.7f * depth) * (1.0f - 0.25f * edge);
      g.Add(p, radius, brightness, 0.4f + 0.6f * depth);
    }
  }
}

Vec2 Interpolate(Vec2 a, Vec2 b, float amount) {
  return {Lerp(a.x, b.x, amount), Lerp(a.y, b.y, amount)};
}

template <std::size_t N>
Vec2 Polygon(const std::array<Vec2, N>& vertices, const std::array<float, N>& lengths,
             float distance) {
  std::size_t i = 0;
  while (i + 1 < N && distance > lengths[i]) {
    distance -= lengths[i++];
  }
  return Interpolate(vertices[i], vertices[(i + 1) % N], Unit(distance / lengths[i]));
}

Vec2 OutlinePoint(int shape, float progress) {
  if (shape == 0) {
    const float angle = -kPi * 0.5f + progress * kTurn;
    return {0.24f * std::cos(angle), 0.24f * std::sin(angle)};
  }
  if (shape == 1) {
    constexpr float kSide = 0.48373546f;
    constexpr std::array kVertices{Vec2{0.0f, -0.26f}, Vec2{0.24f, 0.16f}, Vec2{-0.24f, 0.16f}};
    constexpr std::array kLengths{kSide, 0.48f, kSide};
    return Polygon(kVertices, kLengths, progress * (2.0f * kSide + 0.48f));
  }
  constexpr std::array kVertices{Vec2{0.0f, -0.2f}, Vec2{0.2f, -0.2f}, Vec2{0.2f, 0.2f},
                                 Vec2{-0.2f, 0.2f}, Vec2{-0.2f, -0.2f}};
  constexpr std::array kLengths{0.2f, 0.4f, 0.4f, 0.4f, 0.2f};
  return Polygon(kVertices, kLengths, progress * 1.6f);
}

void Shaping(Geometry& g, float t) {
  constexpr float kHold = 1.4f;
  constexpr float kMorph = 0.9f;
  constexpr float kSegment = kHold + kMorph;
  const float cycle = std::fmod(t, 3.0f * kSegment);
  const int shape = static_cast<int>(cycle / kSegment) % 3;
  const float local = cycle - shape * kSegment;
  const float amount = Smooth(Unit((local - kHold) / kMorph));
  auto& points = g.frame.outline;
  auto& lengths = g.frame.outline_lengths;
  for (int i = 0; i < kOutlineSamples; ++i) {
    const float f = static_cast<float>(i) / kOutlineSamples;
    points[i] = Interpolate(OutlinePoint(shape, f), OutlinePoint((shape + 1) % 3, f), amount);
  }
  float perimeter = 0.0f;
  for (int i = 0; i < kOutlineSamples; ++i) {
    const auto a = points[i];
    const auto b = points[(i + 1) % kOutlineSamples];
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    lengths[i] = std::sqrt(dx * dx + dy * dy);
    perimeter += lengths[i];
  }

  const int count = g.Count(24);
  const float scale = 2.0f * g.center * 1.45f * (1.0f + 0.02f * std::sin(local * 3.1f));
  const float radius = std::max(0.42f, 2.0f * g.center * 0.0162f) / g.radius_scale;
  int segment = 0;
  float walked = 0.0f;
  for (int i = 0; i < count; ++i) {
    const float distance = i * perimeter / count;
    while (segment + 1 < kOutlineSamples && distance > walked + lengths[segment]) {
      walked += lengths[segment++];
    }
    const float f = lengths[segment] > 0.0f ? (distance - walked) / lengths[segment] : 0.0f;
    const Vec2 p = Interpolate(points[segment], points[(segment + 1) % kOutlineSamples], Unit(f));
    g.Add({{g.center + p.x * scale, g.center + p.y * scale}, 0.0f}, radius, 0.90f);
  }
}

}  // namespace

void OrbFrame::Generate(State state, float seconds, int size) {
  dot_count = 0;
  edge_count = 0;
  const float density = std::clamp(std::sqrt(size / 64.0f), 0.5f, 1.0f);
  Geometry g{*this, size * 0.5f, std::pow(size / 300.0f, 0.6f), density};
  switch (state) {
    case State::kWorking:
      Working(g, seconds * 1.885f);
      break;
    case State::kSearching:
      Lattice(g, state, seconds * 2.015f);
      break;
    case State::kSolving:
      Lattice(g, state, seconds * 1.82f);
      break;
    case State::kListening:
      Lattice(g, state, seconds * 4.388f);
      break;
    case State::kConnecting:
      Connecting(g, seconds * 3.315f);
      break;
    case State::kWeaving:
      Weaving(g, seconds * 1.625f);
      break;
    case State::kComposing:
      Ribbon(g, seconds * 2.34f, false);
      break;
    case State::kBreathing:
      Ribbon(g, seconds * 3.24f, true);
      break;
    case State::kShaping:
      Shaping(g, seconds * 2.405f);
      break;
  }
  std::sort(dots.begin(), dots.begin() + dot_count,
            [](const Dot& a, const Dot& b) { return a.z < b.z; });
}

}  // namespace mooncake_orb
