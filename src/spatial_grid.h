// Zero-allocation 2D CSR (Compressed Sparse Row) flat SpatialHashGrid.
// Default domain: 10m x 10m cells covering X[-420,+420], Z[-340,+340] (84x68 cells, Port Carverton V4 10-District 800m x 640m open world).
// Accelerates World::supportInfo, collideSphere, raycast (2D Amanatides-Woo DDA),
// and findNearestGrind from O(N) to O(1) with generation-stamp deduplication and zero heap allocs on query.
#pragma once

#include "math3d.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include <vector>

class SpatialHashGrid {
public:
    static constexpr float DEFAULT_MIN_X = -420.0f;
    static constexpr float DEFAULT_MAX_X =  420.0f;
    static constexpr float DEFAULT_MIN_Z = -340.0f;
    static constexpr float DEFAULT_MAX_Z =  340.0f;
    static constexpr float DEFAULT_CELL  =   10.0f;

    SpatialHashGrid() {
        configure(DEFAULT_MIN_X, DEFAULT_MIN_Z, DEFAULT_MAX_X, DEFAULT_MAX_Z, DEFAULT_CELL);
    }

    void configure(float minX, float minZ, float maxX, float maxZ, float cellSize = DEFAULT_CELL) {
        m_cfgMinX = minX;
        m_cfgMinZ = minZ;
        m_cfgMaxX = std::max(maxX, minX + 1.0f);
        m_cfgMaxZ = std::max(maxZ, minZ + 1.0f);
        m_cellSize = std::max(cellSize, 0.5f);
        m_invCell = 1.0f / m_cellSize;
        clear();
    }

    void clear() {
        m_pending.clear();
        m_offsets.clear();
        m_items.clear();
        m_stamp.clear();
        m_curStamp = 0;
        m_maxIdx = -1;
        m_minX = m_cfgMinX;
        m_minZ = m_cfgMinZ;
        m_maxX = m_cfgMaxX;
        m_maxZ = m_cfgMaxZ;
        m_nx = 0;
        m_nz = 0;
    }

    void reservePending(size_t n) {
        m_pending.reserve(n);
    }

    void addBox(int idx, float mnX, float mnZ, float mxX, float mxZ) {
        if (idx < 0) return;
        if (mnX > mxX) std::swap(mnX, mxX);
        if (mnZ > mxZ) std::swap(mnZ, mxZ);
        m_pending.push_back({idx, mnX, mnZ, mxX, mxZ});
        if (idx > m_maxIdx) m_maxIdx = idx;
    }

    void finalize() {
        m_offsets.clear();
        m_items.clear();
        m_curStamp = 0;

        if (m_pending.empty()) {
            m_nx = 0;
            m_nz = 0;
            m_stamp.clear();
            return;
        }

        // Start from configured open-world bounds and expand if any box lies beyond them
        m_minX = m_cfgMinX;
        m_minZ = m_cfgMinZ;
        m_maxX = m_cfgMaxX;
        m_maxZ = m_cfgMaxZ;
        for (const auto& b : m_pending) {
            if (b.mnX < m_minX) m_minX = b.mnX;
            if (b.mnZ < m_minZ) m_minZ = b.mnZ;
            if (b.mxX > m_maxX) m_maxX = b.mxX;
            if (b.mxZ > m_maxZ) m_maxZ = b.mxZ;
        }

        m_nx = std::max(1, (int)std::ceil((m_maxX - m_minX) * m_invCell));
        m_nz = std::max(1, (int)std::ceil((m_maxZ - m_minZ) * m_invCell));
        // Exact grid upper edge aligned with cell count
        m_maxX = m_minX + (float)m_nx * m_cellSize;
        m_maxZ = m_minZ + (float)m_nz * m_cellSize;

        const size_t numCells = (size_t)m_nx * (size_t)m_nz;
        m_offsets.assign(numCells + 1, 0u);

        // Pass 1: count items per cell
        for (const auto& b : m_pending) {
            int ix0 = clampCellX((int)std::floor((b.mnX - m_minX) * m_invCell));
            int ix1 = clampCellX((int)std::floor((b.mxX - m_minX) * m_invCell));
            int iz0 = clampCellZ((int)std::floor((b.mnZ - m_minZ) * m_invCell));
            int iz1 = clampCellZ((int)std::floor((b.mxZ - m_minZ) * m_invCell));
            for (int iz = iz0; iz <= iz1; ++iz) {
                size_t row = (size_t)iz * (size_t)m_nx;
                for (int ix = ix0; ix <= ix1; ++ix) {
                    m_offsets[row + (size_t)ix + 1]++;
                }
            }
        }

        // Prefix sum into CSR offsets
        for (size_t c = 0; c < numCells; ++c) {
            m_offsets[c + 1] += m_offsets[c];
        }

        m_items.resize(m_offsets[numCells]);
        std::vector<uint32_t> writeCursor(m_offsets.begin(), m_offsets.begin() + (ptrdiff_t)numCells);

        // Pass 2: scatter indices into contiguous CSR storage
        for (const auto& b : m_pending) {
            int ix0 = clampCellX((int)std::floor((b.mnX - m_minX) * m_invCell));
            int ix1 = clampCellX((int)std::floor((b.mxX - m_minX) * m_invCell));
            int iz0 = clampCellZ((int)std::floor((b.mnZ - m_minZ) * m_invCell));
            int iz1 = clampCellZ((int)std::floor((b.mxZ - m_minZ) * m_invCell));
            for (int iz = iz0; iz <= iz1; ++iz) {
                size_t row = (size_t)iz * (size_t)m_nx;
                for (int ix = ix0; ix <= ix1; ++ix) {
                    size_t cell = row + (size_t)ix;
                    m_items[writeCursor[cell]++] = b.idx;
                }
            }
        }

        m_stamp.assign((size_t)(m_maxIdx + 1), 0u);
        m_curStamp = 0;
        m_pending.clear();
        m_pending.shrink_to_fit();
    }

    bool empty() const { return m_items.empty() || m_nx <= 0 || m_nz <= 0; }
    int cols() const { return m_nx; }
    int rows() const { return m_nz; }
    size_t entryCount() const { return m_items.size(); }

    // Point query in XZ: single cell lookup with generation-stamp dedup, zero heap allocs.
    // Callback signature: void(int idx) OR bool(int idx) (return false to stop early).
    template <typename Fn>
    void queryPoint(float x, float z, Fn&& cb) const {
        if (empty()) return;
        int ix = (int)std::floor((x - m_minX) * m_invCell);
        int iz = (int)std::floor((z - m_minZ) * m_invCell);
        if (ix < 0 || ix >= m_nx || iz < 0 || iz >= m_nz) return;

        const size_t cell = (size_t)iz * (size_t)m_nx + (size_t)ix;
        const uint32_t beg = m_offsets[cell];
        const uint32_t end = m_offsets[cell + 1];
        if (beg == end) return;

        const uint32_t s = nextStamp();
        for (uint32_t k = beg; k < end; ++k) {
            int id = m_items[k];
            if (m_stamp[(size_t)id] == s) continue;
            m_stamp[(size_t)id] = s;
            if (!invokeCb(cb, id)) return;
        }
    }

    // AABB query in XZ: iterates overlapping cells, deduped via generation stamp, zero heap allocs.
    template <typename Fn>
    void queryAABB(float mnX, float mnZ, float mxX, float mxZ, Fn&& cb) const {
        if (empty()) return;
        if (mnX > mxX) std::swap(mnX, mxX);
        if (mnZ > mxZ) std::swap(mnZ, mxZ);
        if (mxX < m_minX || mnX > m_maxX || mxZ < m_minZ || mnZ > m_maxZ) return;

        int ix0 = clampCellX((int)std::floor((mnX - m_minX) * m_invCell));
        int ix1 = clampCellX((int)std::floor((mxX - m_minX) * m_invCell));
        int iz0 = clampCellZ((int)std::floor((mnZ - m_minZ) * m_invCell));
        int iz1 = clampCellZ((int)std::floor((mxZ - m_minZ) * m_invCell));

        const uint32_t s = nextStamp();
        for (int iz = iz0; iz <= iz1; ++iz) {
            size_t row = (size_t)iz * (size_t)m_nx;
            for (int ix = ix0; ix <= ix1; ++ix) {
                size_t cell = row + (size_t)ix;
                uint32_t beg = m_offsets[cell];
                uint32_t end = m_offsets[cell + 1];
                for (uint32_t k = beg; k < end; ++k) {
                    int id = m_items[k];
                    if (m_stamp[(size_t)id] == s) continue;
                    m_stamp[(size_t)id] = s;
                    if (!invokeCb(cb, id)) return;
                }
            }
        }
    }

    // 2D Amanatides-Woo DDA grid ray traversal in XZ over [0, tMax], deduped via generation stamp.
    template <typename Fn>
    void queryRay(const Vec3& ro, const Vec3& rd, float tMax, Fn&& cb) const {
        if (empty() || tMax <= 0.0f) return;

        // Clip ray against grid XZ bounds [m_minX, m_maxX] x [m_minZ, m_maxZ]
        float tEnter = 0.0f;
        float tExit = tMax;
        auto clipAxis = [&](float o, float d, float lo, float hi) -> bool {
            if (std::fabs(d) < 1e-8f) {
                return (o >= lo && o <= hi);
            }
            float invD = 1.0f / d;
            float t0 = (lo - o) * invD;
            float t1 = (hi - o) * invD;
            if (t0 > t1) std::swap(t0, t1);
            if (t0 > tEnter) tEnter = t0;
            if (t1 < tExit)  tExit  = t1;
            return tEnter <= tExit;
        };
        if (!clipAxis(ro.x, rd.x, m_minX, m_maxX)) return;
        if (!clipAxis(ro.z, rd.z, m_minZ, m_maxZ)) return;

        // Near-vertical ray in XZ -> single cell query
        if (std::fabs(rd.x) < 1e-7f && std::fabs(rd.z) < 1e-7f) {
            queryPoint(ro.x, ro.z, cb);
            return;
        }

        float sx = ro.x + rd.x * tEnter;
        float sz = ro.z + rd.z * tEnter;
        int ix = clampCellX((int)std::floor((sx - m_minX) * m_invCell));
        int iz = clampCellZ((int)std::floor((sz - m_minZ) * m_invCell));

        int stepX = (rd.x > 0.0f) ? 1 : ((rd.x < 0.0f) ? -1 : 0);
        int stepZ = (rd.z > 0.0f) ? 1 : ((rd.z < 0.0f) ? -1 : 0);

        float tDeltaX = (stepX != 0) ? (m_cellSize / std::fabs(rd.x)) : 1e30f;
        float tDeltaZ = (stepZ != 0) ? (m_cellSize / std::fabs(rd.z)) : 1e30f;

        float nextBoundX = m_minX + (float)(ix + (stepX > 0 ? 1 : 0)) * m_cellSize;
        float nextBoundZ = m_minZ + (float)(iz + (stepZ > 0 ? 1 : 0)) * m_cellSize;

        float tMaxX = (stepX != 0) ? (tEnter + (nextBoundX - sx) / rd.x) : 1e30f;
        float tMaxZ = (stepZ != 0) ? (tEnter + (nextBoundZ - sz) / rd.z) : 1e30f;

        const uint32_t s = nextStamp();
        const int maxSteps = m_nx + m_nz + 4;
        for (int iter = 0; iter < maxSteps; ++iter) {
            if (ix < 0 || ix >= m_nx || iz < 0 || iz >= m_nz) break;

            size_t cell = (size_t)iz * (size_t)m_nx + (size_t)ix;
            uint32_t beg = m_offsets[cell];
            uint32_t end = m_offsets[cell + 1];
            for (uint32_t k = beg; k < end; ++k) {
                int id = m_items[k];
                if (m_stamp[(size_t)id] == s) continue;
                m_stamp[(size_t)id] = s;
                if (!invokeCb(cb, id)) return;
            }

            if (tMaxX < tMaxZ) {
                if (tMaxX > tExit) break;
                ix += stepX;
                tMaxX += tDeltaX;
            } else {
                if (tMaxZ > tExit) break;
                iz += stepZ;
                tMaxZ += tDeltaZ;
            }
        }
    }

private:
    struct PendingBox {
        int idx;
        float mnX, mnZ, mxX, mxZ;
    };

    int clampCellX(int ix) const { return (ix < 0) ? 0 : ((ix >= m_nx) ? (m_nx - 1) : ix); }
    int clampCellZ(int iz) const { return (iz < 0) ? 0 : ((iz >= m_nz) ? (m_nz - 1) : iz); }

    uint32_t nextStamp() const {
        ++m_curStamp;
        if (m_curStamp == 0u) {
            std::fill(m_stamp.begin(), m_stamp.end(), 0u);
            m_curStamp = 1u;
        }
        return m_curStamp;
    }

    template <typename Fn>
    static inline bool invokeCb(Fn&& cb, int id) {
        if constexpr (std::is_convertible_v<decltype(cb(id)), bool>) {
            return cb(id);
        } else {
            cb(id);
            return true;
        }
    }

    float m_cfgMinX = DEFAULT_MIN_X;
    float m_cfgMinZ = DEFAULT_MIN_Z;
    float m_cfgMaxX = DEFAULT_MAX_X;
    float m_cfgMaxZ = DEFAULT_MAX_Z;
    float m_cellSize = DEFAULT_CELL;
    float m_invCell  = 1.0f / DEFAULT_CELL;

    float m_minX = DEFAULT_MIN_X;
    float m_minZ = DEFAULT_MIN_Z;
    float m_maxX = DEFAULT_MAX_X;
    float m_maxZ = DEFAULT_MAX_Z;
    int m_nx = 0;
    int m_nz = 0;
    int m_maxIdx = -1;

    std::vector<PendingBox> m_pending;
    std::vector<uint32_t> m_offsets;
    std::vector<int> m_items;
    mutable std::vector<uint32_t> m_stamp;
    mutable uint32_t m_curStamp = 0;
};
