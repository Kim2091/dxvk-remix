// The vertex welding of the USD mesh importer (vertex_welder.h) against a map with one entry per vertex:
// the same vertices in the same order, and the same indices.

#include <cstdint>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../../src/lssusd/vertex_welder.h"

namespace {

  void require(bool condition, const std::string& message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  void compareWithMap(uint32_t seed, size_t floatsPerVertex, uint32_t corners, uint32_t differentVertices, size_t expectedVertices) {
    std::mt19937 rng(seed);
    std::vector<uint32_t> pool(differentVertices * floatsPerVertex);
    for (uint32_t& word : pool) {
      // Few different words, so that vertices share most of their data. Compared as bits: NaN equals itself, and -0 is not 0.
      static constexpr uint32_t kWords[] = { 0u, 0x80000000u, 0x7fc00000u, 0x3f800000u, 1u };
      word = rng() % 3 ? kWords[rng() % 5] : uint32_t(rng());
    }

    std::vector<float> welded;
    lss::VertexWelder welder(welded, floatsPerVertex, expectedVertices);
    std::map<std::vector<uint32_t>, uint32_t> known;
    std::vector<uint32_t> expected;
    for (uint32_t corner = 0; corner < corners; ++corner) {
      const uint32_t* pWords = &pool[(rng() % differentVertices) * floatsPerVertex];
      std::vector<float> vertex(floatsPerVertex);
      std::memcpy(vertex.data(), pWords, floatsPerVertex * sizeof(float));

      const auto [entry, isNew] = known.try_emplace(std::vector<uint32_t>(pWords, pWords + floatsPerVertex), uint32_t(known.size()));
      if (isNew) {
        expected.insert(expected.end(), pWords, pWords + floatsPerVertex);
      }
      require(welder.add(vertex.data()) == entry->second, "wrong index at corner " + std::to_string(corner));
    }
    require(welded.size() == expected.size(), "wrong number of vertices");
    require(std::memcmp(welded.data(), expected.data(), welded.size() * sizeof(float)) == 0, "wrong vertices");
  }

}

int main() {
  try {
    uint32_t seed = 1;
    for (const size_t floatsPerVertex : { size_t(3), size_t(6), size_t(11) }) {
      for (const uint32_t differentVertices : { 1u, 50u, 20000u }) {
        // An expected count of 0 makes the table grow all the way from its smallest size.
        for (const size_t expectedVertices : { size_t(0), size_t(20000) }) {
          compareWithMap(seed++, floatsPerVertex, 60000, differentVertices, expectedVertices);
        }
      }
    }
  } catch (const std::exception& e) {
    std::cerr << "test_vertex_welder failed: " << e.what() << std::endl;
    return 1;
  }
  std::cout << "test_vertex_welder passed" << std::endl;
  return 0;
}
