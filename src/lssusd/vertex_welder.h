#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../util/xxHash/xxhash.h"

namespace lss {

  // Builds the vertices of an indexed mesh. A vertex equal to one added before gets the index of that one.
  // The lookup is an open addressed table, because a std::unordered_map allocates a node per vertex and misses the cache
  // on most lookups, which takes most of the time a large mesh needs.
  class VertexWelder {
  public:
    // Appends to `vertices`. expectedVertices only sizes the first allocation.
    VertexWelder(std::vector<float>& vertices, size_t floatsPerVertex, size_t expectedVertices)
      : m_vertices(vertices)
      , m_floatsPerVertex(floatsPerVertex) {
      size_t capacity = 64;
      while (capacity < expectedVertices * 2) {
        capacity *= 2;
      }
      m_table.resize(capacity);
      m_vertices.reserve(expectedVertices * floatsPerVertex);
    }

    // Returns the index of the vertex.
    uint32_t add(const float* pVertex) {
      if ((size_t(m_count) + 1) * 2 > m_table.size()) {
        grow();
      }
      const size_t vertexSize = m_floatsPerVertex * sizeof(float);
      const uint32_t hash = static_cast<uint32_t>(XXH3_64bits(pVertex, vertexSize));
      for (size_t slot = hash & (m_table.size() - 1);; slot = (slot + 1) & (m_table.size() - 1)) {
        Entry& entry = m_table[slot];
        if (entry.index == kEmpty) {
          entry = { hash, m_count };
          m_vertices.insert(m_vertices.end(), pVertex, pVertex + m_floatsPerVertex);
          return m_count++;
        }
        if (entry.hash == hash && std::memcmp(&m_vertices[entry.index * m_floatsPerVertex], pVertex, vertexSize) == 0) {
          return entry.index;
        }
      }
    }

  private:
    static constexpr uint32_t kEmpty = ~0u;

    struct Entry {
      uint32_t hash = 0;
      uint32_t index = kEmpty;
    };

    void grow() {
      std::vector<Entry> old(m_table.size() * 2);
      old.swap(m_table);
      for (const Entry& entry : old) {
        if (entry.index == kEmpty) {
          continue;
        }
        size_t slot = entry.hash & (m_table.size() - 1);
        while (m_table[slot].index != kEmpty) {
          slot = (slot + 1) & (m_table.size() - 1);
        }
        m_table[slot] = entry;
      }
    }

    std::vector<float>& m_vertices;
    const size_t m_floatsPerVertex;
    // The size is a power of two, and at most half of the entries are used.
    std::vector<Entry> m_table;
    uint32_t m_count = 0;
  };

}
