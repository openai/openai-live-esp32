#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace mooncake_orb {

enum class State : uint8_t {
  kWorking,
  kSearching,
  kSolving,
  kListening,
  kConnecting,
  kWeaving,
  kComposing,
  kBreathing,
  kShaping,
};

struct Vec2 {
  float x;
  float y;
};

struct Dot {
  Vec2 center;
  float z;
  float radius;
  float brightness;
  float opacity;
};

struct Edge {
  uint8_t first;
  uint8_t second;
  uint8_t opacity;
};

inline constexpr int kNodeCount = 41;
inline constexpr int kOutlineSamples = 96;
inline constexpr int kOrbitCount = 12;
inline constexpr int kOrbitSamples = 40;
inline constexpr int kOrbitParticles = 3;
inline constexpr int kMaxDots = kOrbitCount * (kOrbitSamples + kOrbitParticles);

struct OrbFrame {
  std::array<Dot, kMaxDots> dots;
  std::array<Vec2, kNodeCount> nodes;
  std::array<Edge, kNodeCount*(kNodeCount - 1) / 2> edges;
  std::array<Vec2, kOutlineSamples> outline;
  std::array<float, kOutlineSamples> outline_lengths;
  std::size_t dot_count = 0;
  std::size_t edge_count = 0;

  void Generate(State state, float seconds, int size);
};

}  // namespace mooncake_orb
