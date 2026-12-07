#pragma once
#include "project/json_io.hpp"
#include "rendering/mesh.hpp"
#include <cstring>
#include <limits>

// Portable wire layout: little-endian IEEE754 float32, never native struct dumps.
// CBOR preserves these as byte strings, without one DOM node per scalar.
namespace ModelBuffers {
inline constexpr std::size_t maxVertices = 1500000;
inline std::uint32_t uint32(const unsigned char* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
           (std::uint32_t(p[3]) << 24);
}
inline void append(DocumentBytes& bytes, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes.push_back(static_cast<unsigned char>(value >> (8 * i)));
    }
}
inline void setUint32(DocumentBytes& bytes, std::size_t offset, std::uint32_t value) {
    if (offset > bytes.size() || bytes.size() - offset < 4) {
        throw std::out_of_range("Model buffer offset");
    }
    for (unsigned i = 0; i < 4; ++i) {
        bytes[offset + i] = static_cast<unsigned char>(value >> (8 * i));
    }
}
inline float scalar(const unsigned char* p) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                  "Model buffers require IEEE754 float32");
    auto bits = uint32(p);
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}
inline void appendFloat(DocumentBytes& bytes, float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    append(bytes, bits);
}
inline void appendVertex(DocumentBytes& bytes, const Vertex& v) {
    for (float value :
         {v.position.x, v.position.y, v.position.z, v.normal.x, v.normal.y, v.normal.z, v.u, v.v}) {
        appendFloat(bytes, value);
    }
}
class Vertices {
    const Json& data_;
    std::size_t count_, stored_ = 0;
    const Json* indices_ = nullptr;

  public:
    explicit Vertices(const Json& part) : data_(part.at("vertices")), count_(0) {
        if (data_.is_binary()) {
            if (part.value("vertexEncoding", "") != "f32le-p3n3uv2" ||
                data_.get_binary().size() % 32) {
                throw std::runtime_error("Invalid binary vertices");
            }
            count_ = data_.get_binary().size() / 32;
        } else if (data_.is_array()) {
            count_ = data_.size();
        } else {
            throw std::runtime_error("Invalid model vertices");
        }
        stored_ = count_;
        if (!stored_ || stored_ > maxVertices) {
            throw std::runtime_error("Invalid stored vertex count");
        }
        if (part.contains("indices")) {
            indices_ = &part.at("indices");
            if (part.value("indexEncoding", "") != "u32le" || !indices_->is_binary() ||
                indices_->get_binary().size() % 4) {
                throw std::runtime_error("Invalid model indices");
            }
            count_ = indices_->get_binary().size() / 4;
            if (count_ > maxVertices) {
                throw std::runtime_error("Model index limit exceeded");
            }
            for (std::size_t i = 0; i < count_; ++i) {
                if (uint32(indices_->get_binary().data() + i * 4) >= stored_) {
                    throw std::runtime_error("Model index out of range");
                }
            }
        }
        if (!count_ || count_ % 3 || count_ > maxVertices) {
            throw std::runtime_error("Invalid model vertex count");
        }
    }
    std::size_t size() const {
        return count_;
    }
    Vertex at(std::size_t i) const {
        if (i >= count_) {
            throw std::out_of_range("Model vertex index");
        }
        if (indices_) {
            i = uint32(indices_->get_binary().data() + i * 4);
        }
        if (data_.is_binary()) {
            const auto* p = data_.get_binary().data() + i * 32;
            return {{scalar(p), scalar(p + 4), scalar(p + 8)},
                    {scalar(p + 12), scalar(p + 16), scalar(p + 20)},
                    scalar(p + 24),
                    scalar(p + 28)};
        }
        const auto& v = data_.at(i);
        if (!v.is_array() || v.size() != 8) {
            throw std::runtime_error("Invalid model vertex");
        }
        return {{v[0].get<float>(), v[1].get<float>(), v[2].get<float>()},
                {v[3].get<float>(), v[4].get<float>(), v[5].get<float>()},
                v[6].get<float>(),
                v[7].get<float>()};
    }
};
// CSR offsets (count+1 u32), followed by (bone u32, weight f32) pairs.
// A rigid mesh uses no offsets or per-vertex empty arrays.
class Weights {
    const Json& data_;
    std::size_t count_, base_ = 0;
    bool rigid_;
    std::size_t offset(std::size_t i) const {
        return uint32(data_.get_binary().data() + i * 4);
    }

  public:
    Weights(const Json& part, std::size_t count)
        : data_(part.at("weights")), count_(count), rigid_(part.value("rigidWeights", false)) {
        if (!count_ || count_ > maxVertices) {
            throw std::runtime_error("Invalid skin vertex count");
        }
        if (rigid_) {
            if (!part.at("bones").is_array() || !part.at("bones").empty() || !data_.is_array() ||
                !data_.empty()) {
                throw std::runtime_error("Invalid rigid skin");
            }
        } else if (data_.is_binary()) {
            base_ = (count_ + 1) * 4;
            const auto bytes = data_.get_binary().size();
            if (part.value("weightEncoding", "") != "csr-u32-f32le" || bytes < base_ ||
                (bytes - base_) % 8 || offset(0) != 0 || offset(count_) != (bytes - base_) / 8) {
                throw std::runtime_error("Invalid binary skin");
            }
            for (std::size_t i = 0; i < count_; ++i) {
                if (offset(i + 1) < offset(i) || offset(i + 1) - offset(i) > 4096) {
                    throw std::runtime_error("Invalid skin offsets");
                }
            }
        } else if (!data_.is_array() || data_.size() != count_) {
            throw std::runtime_error("Invalid skin weights");
        }
    }
    std::size_t size(std::size_t i) const {
        if (i >= count_) {
            throw std::out_of_range("Skin vertex index");
        }
        if (rigid_) {
            return 0;
        }
        if (data_.is_binary()) {
            return offset(i + 1) - offset(i);
        }
        const auto& row = data_.at(i);
        if (!row.is_array() || row.size() > 4096) {
            throw std::runtime_error("Invalid influences");
        }
        return row.size();
    }
    std::pair<int, float> at(std::size_t i, std::size_t j) const {
        if (j >= size(i)) {
            throw std::out_of_range("Skin influence index");
        }
        if (data_.is_binary()) {
            const auto* p = data_.get_binary().data() + base_ + (offset(i) + j) * 8;
            const auto bone = uint32(p);
            if (bone > 4095) {
                throw std::runtime_error("Invalid bone index");
            }
            return {int(bone), scalar(p + 4)};
        }
        const auto& w = data_.at(i).at(j);
        if (!w.is_array() || w.size() != 2) {
            throw std::runtime_error("Invalid influence");
        }
        return {w.at(0).get<int>(), w.at(1).get<float>()};
    }
};
} // namespace ModelBuffers
