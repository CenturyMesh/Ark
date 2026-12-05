// 089E measured scan reference (`scan_mesh`). See include/ark/scan_mesh.hpp for
// the package contract and docs/SCAN_REFERENCE_089E.md for scope and limits.
#include "ark/scan_mesh.hpp"
#include "ark/iteration_history.hpp"
#include "ark/mesh_analysis.hpp"
#include "ark/mesh_model.hpp"
#include "ark/sha256_074b.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace ark {
namespace {
using V = arkjson::Value;

static_assert(std::endian::native == std::endian::little, "scan payloads are little-endian binary channels");

[[noreturn]] void reject(const std::string& message) { throw std::runtime_error("scan_mesh: " + message); }

const V& need(const V& object, const char* key, V::Type type) {
    const V* value = object.find(key);
    if (!value || value->t != type) reject(std::string("package requires ") + key);
    return *value;
}

size_t integer(const V& object, const char* key, size_t minimum, size_t maximum) {
    const V& value = need(object, key, V::Num);
    if (!std::isfinite(value.num) || value.num != std::floor(value.num) || value.num < (double)minimum || value.num > (double)maximum)
        reject(std::string(key) + " must be an integer in " + std::to_string(minimum) + ".." + std::to_string(maximum));
    return (size_t)value.num;
}

bool lowerHex64(const std::string& text) {
    return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

int base64Digit(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

// Strict RFC 4648 base64: padded, no whitespace, canonical trailing bits.
std::vector<u8> decodeBase64(const std::string& text, size_t expectedBytes, const char* channel) {
    if (text.size() % 4) reject(std::string(channel) + " base64 length must be a multiple of 4");
    size_t padding = 0;
    if (!text.empty() && text.back() == '=') padding = text.size() >= 2 && text[text.size() - 2] == '=' ? 2 : 1;
    const size_t bytes = text.size() / 4 * 3 - padding;
    if (bytes != expectedBytes) reject(std::string(channel) + " has " + std::to_string(bytes) + " bytes; expected " + std::to_string(expectedBytes));
    std::vector<u8> out(bytes);
    size_t o = 0;
    for (size_t i = 0; i < text.size(); i += 4) {
        int d[4];
        for (int k = 0; k < 4; ++k) {
            const unsigned char c = (unsigned char)text[i + k];
            const bool pad = c == '=' && i + 4 == text.size() && k >= 4 - (int)padding;
            d[k] = pad ? 0 : base64Digit(c);
            if (d[k] < 0) reject(std::string(channel) + " contains a character outside strict base64");
        }
        const u32 n = (u32)d[0] << 18 | (u32)d[1] << 12 | (u32)d[2] << 6 | (u32)d[3];
        out[o++] = (u8)(n >> 16);
        if (o < bytes) out[o++] = (u8)(n >> 8); else if (n & 0xffff) reject(std::string(channel) + " has non-canonical base64 padding");
        if (o < bytes) out[o++] = (u8)n; else if (i + 4 == text.size() && padding && (n & 0xff)) reject(std::string(channel) + " has non-canonical base64 padding");
    }
    return out;
}

size_t base64Bytes(const std::string& text) {
    if (text.size() % 4) return std::numeric_limits<size_t>::max();
    size_t padding = 0;
    if (!text.empty() && text.back() == '=') padding = text.size() >= 2 && text[text.size() - 2] == '=' ? 2 : 1;
    return text.size() / 4 * 3 - padding;
}

std::string sha256Of(const std::vector<std::string_view>& segments) {
    std::string digest;
    if (segments.size() == 3 && platformSha256Segments078B({segments[0], segments[1], segments[2]}, digest)) return digest;
    std::string joined;
    size_t total = 0;
    for (auto s : segments) total += s.size();
    joined.reserve(total);
    for (auto s : segments) joined.append(s);
    return iterationSha256(joined);
}

std::string_view bytesView(const std::vector<u8>& bytes) {
    return bytes.empty() ? std::string_view{} : std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

constexpr const char* kPayloadKeys[] = {"positions_f32le_base64", "indices_u32le_base64", "colors_rgb8_base64"};

// Subdivision without positions: the connectivity alone decides vertex numbering.
template <class Midpoint>
void subdivideOnce(std::vector<u32>& indices, size_t& vertices, Midpoint&& midpoint) {
    std::unordered_map<u64, u32> between;
    between.reserve(indices.size());
    std::vector<u32> next;
    next.reserve(indices.size() * 4);
    const u32 first = (u32)vertices;
    u32 created = 0;
    auto middle = [&](u32 a, u32 b) -> u32 {
        const u32 lo = std::min(a, b), hi = std::max(a, b);
        const u64 key = (u64)lo << 32 | hi;
        auto found = between.find(key);
        if (found != between.end()) return found->second;
        const u32 index = first + created++;
        between.emplace(key, index);
        midpoint(lo, hi);
        return index;
    };
    for (size_t t = 0; t + 2 < indices.size(); t += 3) {
        const u32 a = indices[t], b = indices[t + 1], c = indices[t + 2];
        const u32 ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
        for (u32 index : {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca}) next.push_back(index);
    }
    indices.swap(next);
    vertices += created;
}

struct Decoded {
    std::vector<f32> positions;
    std::vector<u32> indices;
    std::vector<u8> colors;
    int levels = 0;
    std::string digest;
    size_t repeatedIndexTriangles = 0;
};

Decoded decodePackage(const V& scan) {
    validateScanPackage(scan);
    Decoded out;
    const size_t vertices = (size_t)need(scan, "vertices", V::Num).num, triangles = (size_t)need(scan, "triangles", V::Num).num;
    out.levels = scan.find("color_levels") ? (int)scan.find("color_levels")->num : 0;
    const auto positionBytes = decodeBase64(need(scan, kPayloadKeys[0], V::Str).str, vertices * 12, "positions");
    const auto indexBytes = decodeBase64(need(scan, kPayloadKeys[1], V::Str).str, triangles * 12, "indices");
    std::vector<u8> colorBytes;
    out.indices.resize(triangles * 3);
    std::memcpy(out.indices.data(), indexBytes.data(), indexBytes.size());
    for (size_t t = 0; t < out.indices.size(); t += 3) {
        for (int k = 0; k < 3; ++k)
            if (out.indices[t + k] >= vertices) reject("triangle " + std::to_string(t / 3) + " references vertex " + std::to_string(out.indices[t + k]) + " of " + std::to_string(vertices));
        if (out.indices[t] == out.indices[t + 1] || out.indices[t + 1] == out.indices[t + 2] || out.indices[t] == out.indices[t + 2]) ++out.repeatedIndexTriangles;
    }
    if (const V* colors = scan.find(kPayloadKeys[2])) {
        const size_t fine = scanMeshSubdividedVertexCount(vertices, out.indices, out.levels);
        colorBytes = decodeBase64(colors->str, fine * 3, "colors");
    }
    out.digest = sha256Of({bytesView(positionBytes), bytesView(indexBytes), bytesView(colorBytes)});
    if (out.digest != need(scan, "payload_sha256", V::Str).str) reject("payload_sha256 does not match the decoded positions, indices and colors");
    out.positions.resize(vertices * 3);
    std::memcpy(out.positions.data(), positionBytes.data(), positionBytes.size());
    for (f32 value : out.positions)
        if (!std::isfinite(value) || std::abs(value) > 1.0e6f) reject("positions must be finite millimetres within 1e6");
    out.colors = std::move(colorBytes);
    return out;
}

V boundsJson(const AABB& box) {
    V bounds = V::makeObj(), lo = V::makeArr(), hi = V::makeArr(), size = V::makeArr();
    for (double x : {box.mn.x, box.mn.y, box.mn.z}) lo.arr.push_back(V::makeNum(x));
    for (double x : {box.mx.x, box.mx.y, box.mx.z}) hi.arr.push_back(V::makeNum(x));
    for (double x : {box.mx.x - box.mn.x, box.mx.y - box.mn.y, box.mx.z - box.mn.z}) size.arr.push_back(V::makeNum(x));
    bounds.set("min", lo);
    bounds.set("max", hi);
    bounds.set("size", size);
    return bounds;
}

// ---------------------------------------------------------------------------
// Sampled nearest-surface distance for mesh_inspect scan comparisons.
struct NearestTriangles {
    const Mesh& mesh;
    struct Node { Vec3 lo, hi; u32 start = 0, count = 0, left = 0, right = 0; };
    std::vector<Node> nodes;
    std::vector<u32> order;
    std::vector<Vec3> centers;

    explicit NearestTriangles(const Mesh& m) : mesh(m) {
        const u32 count = (u32)m.triCount();
        order.resize(count);
        centers.resize(count);
        for (u32 t = 0; t < count; ++t) {
            order[t] = t;
            centers[t] = (corner(t, 0) + corner(t, 1) + corner(t, 2)) / 3.0;
        }
        nodes.reserve(count / 2 + 2);
        if (count) build(0, count);
    }
    Vec3 corner(u32 triangle, int k) const {
        const u32 v = mesh.idx[(size_t)triangle * 3 + k];
        return {mesh.pos[(size_t)v * 3], mesh.pos[(size_t)v * 3 + 1], mesh.pos[(size_t)v * 3 + 2]};
    }
    u32 build(u32 start, u32 count) {
        Node node;
        node.lo = {1e300, 1e300, 1e300};
        node.hi = {-1e300, -1e300, -1e300};
        for (u32 i = start; i < start + count; ++i)
            for (int k = 0; k < 3; ++k) {
                const Vec3 p = corner(order[i], k);
                node.lo = {std::min(node.lo.x, p.x), std::min(node.lo.y, p.y), std::min(node.lo.z, p.z)};
                node.hi = {std::max(node.hi.x, p.x), std::max(node.hi.y, p.y), std::max(node.hi.z, p.z)};
            }
        node.start = start;
        node.count = count;
        const u32 self = (u32)nodes.size();
        nodes.push_back(node);
        if (count <= 8) return self;
        const Vec3 extent = node.hi - node.lo;
        const int axis = extent.x >= extent.y && extent.x >= extent.z ? 0 : extent.y >= extent.z ? 1 : 2;
        auto key = [&](u32 t) { const Vec3& c = centers[t]; return axis == 0 ? c.x : axis == 1 ? c.y : c.z; };
        const u32 half = count / 2;
        std::nth_element(order.begin() + start, order.begin() + start + half, order.begin() + start + count, [&](u32 a, u32 b) { return key(a) < key(b); });
        const u32 left = build(start, half), right = build(start + half, count - half);
        nodes[self].left = left;
        nodes[self].right = right;
        nodes[self].count = 0;
        return self;
    }
    static double boxDistance2(const Node& n, const Vec3& p) {
        const double dx = std::max({n.lo.x - p.x, 0.0, p.x - n.hi.x});
        const double dy = std::max({n.lo.y - p.y, 0.0, p.y - n.hi.y});
        const double dz = std::max({n.lo.z - p.z, 0.0, p.z - n.hi.z});
        return dx * dx + dy * dy + dz * dz;
    }
    // Ericson, Real-Time Collision Detection 5.1.5.
    static Vec3 closestOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
        const Vec3 ab = b - a, ac = c - a, ap = p - a;
        const double d1 = ab.dot(ap), d2 = ac.dot(ap);
        if (d1 <= 0 && d2 <= 0) return a;
        const Vec3 bp = p - b;
        const double d3 = ab.dot(bp), d4 = ac.dot(bp);
        if (d3 >= 0 && d4 <= d3) return b;
        const double vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
        const Vec3 cp = p - c;
        const double d5 = ab.dot(cp), d6 = ac.dot(cp);
        if (d6 >= 0 && d5 <= d6) return c;
        const double vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
        const double va = d3 * d6 - d5 * d4;
        if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
        const double denominator = va + vb + vc;
        if (!(std::abs(denominator) > 0)) return a;
        const double v = vb / denominator, w = vc / denominator;
        return a + ab * v + ac * w;
    }
    double distance(const Vec3& p) const {
        if (nodes.empty()) return std::numeric_limits<double>::infinity();
        double best = std::numeric_limits<double>::infinity();
        std::vector<u32> stack{0};
        while (!stack.empty()) {
            const Node& n = nodes[stack.back()];
            stack.pop_back();
            if (boxDistance2(n, p) >= best) continue;
            if (n.count) {
                for (u32 i = n.start; i < n.start + n.count; ++i) {
                    const u32 t = order[i];
                    const Vec3 q = closestOnTriangle(p, corner(t, 0), corner(t, 1), corner(t, 2));
                    best = std::min(best, (q - p).lensq());
                }
                continue;
            }
            const double dl = boxDistance2(nodes[n.left], p), dr = boxDistance2(nodes[n.right], p);
            if (dl < dr) { stack.push_back(n.right); stack.push_back(n.left); }
            else { stack.push_back(n.left); stack.push_back(n.right); }
        }
        return std::sqrt(best);
    }
};

V deviation(const std::vector<Vec3>& samples, const NearestTriangles& target, const char* from, const char* to, size_t population) {
    std::vector<double> d;
    d.reserve(samples.size());
    for (const Vec3& p : samples) d.push_back(target.distance(p));
    V out = V::makeObj();
    out.set("from", V::makeStr(from));
    out.set("to", V::makeStr(to));
    out.set("samples", V::makeNum((double)d.size()));
    out.set("population", V::makeNum((double)population));
    if (d.empty()) return out;
    double sum = 0, squares = 0;
    for (double x : d) { sum += x; squares += x * x; }
    std::vector<double> sorted = d;
    std::sort(sorted.begin(), sorted.end());
    auto quantile = [&](double q) { return sorted[std::min(sorted.size() - 1, (size_t)std::floor(q * (double)(sorted.size() - 1) + 0.5))]; };
    out.set("mean_mm", V::makeNum(sum / (double)d.size()));
    out.set("rms_mm", V::makeNum(std::sqrt(squares / (double)d.size())));
    out.set("p50_mm", V::makeNum(quantile(0.50)));
    out.set("p90_mm", V::makeNum(quantile(0.90)));
    out.set("p95_mm", V::makeNum(quantile(0.95)));
    out.set("max_mm", V::makeNum(sorted.back()));
    V within = V::makeObj();
    for (double limit : {0.5, 1.0, 2.0, 5.0}) {
        const double share = (double)std::count_if(d.begin(), d.end(), [&](double x) { return x <= limit; }) / (double)d.size();
        std::ostringstream key;
        key << limit << "_mm";
        within.set(key.str(), V::makeNum(share));
    }
    out.set("fraction_within", within);
    return out;
}

std::vector<Vec3> strided(const Mesh& mesh, size_t vertexLimit, size_t maximum) {
    std::vector<Vec3> out;
    const size_t count = std::min(vertexLimit, mesh.vertCount());
    if (!count || !maximum) return out;
    const size_t stride = std::max<size_t>(1, (count + maximum - 1) / maximum);
    for (size_t i = 0; i < count; i += stride) out.push_back({mesh.pos[i * 3], mesh.pos[i * 3 + 1], mesh.pos[i * 3 + 2]});
    return out;
}

const Feature& scanFeature(const Document& document, const V& selector) {
    const Feature* feature = nullptr;
    if (selector.t == V::Num && selector.num >= 1 && selector.num == std::floor(selector.num)) feature = document.find((u64)selector.num);
    else if (selector.t == V::Str) {
        for (const auto& f : document.features)
            if (f.name == selector.str) { if (feature) reject("scan name is ambiguous; use the feature id"); feature = &f; }
    } else reject("id must be a feature id or unique name");
    if (!feature) reject("feature not found");
    return *feature;
}

const Body* evaluated(const Document& document, u64 id) {
    for (const Body& body : document.evalBodies) if (body.id == id) return &body;
    return nullptr;
}
} // namespace

// ---------------------------------------------------------------------------
void scanMeshSubdivide(std::vector<f32>& positions, std::vector<u32>& indices, int levels) {
    if (levels < 0 || levels > kScanMaxColorLevels) reject("color_levels must be 0..3");
    for (int level = 0; level < levels; ++level) {
        size_t vertices = positions.size() / 3;
        // A closed mesh has 1.5 edges per triangle; boundary edges add at most 1.5 more.
        positions.reserve(positions.size() + indices.size() * 3);
        subdivideOnce(indices, vertices, [&](u32 a, u32 b) {
            for (int k = 0; k < 3; ++k) positions.push_back((positions[(size_t)a * 3 + k] + positions[(size_t)b * 3 + k]) * 0.5f);
        });
    }
}

size_t scanMeshSubdividedVertexCount(size_t vertices, const std::vector<u32>& indices, int levels) {
    if (levels < 0 || levels > kScanMaxColorLevels) reject("color_levels must be 0..3");
    std::vector<u32> working = indices;
    for (int level = 0; level < levels; ++level) subdivideOnce(working, vertices, [](u32, u32) {});
    return vertices;
}

void validateScanPackage(const V& scan) {
    if (scan.t != V::Obj) reject("scan must be an object");
    static const char* allowed[] = {"format", "version", "generator", "vertices", "triangles", "positions_f32le_base64", "indices_u32le_base64",
                                    "color_levels", "colors_rgb8_base64", "payload_sha256", "measured"};
    for (const auto& [key, value] : scan.obj)
        if (std::find_if(std::begin(allowed), std::end(allowed), [&](const char* name) { return key == name; }) == std::end(allowed)) reject("unknown package field " + key);
    if (need(scan, "format", V::Str).str != "ark-scan-mesh") reject("format must be ark-scan-mesh");
    if (integer(scan, "version", 1, 1) != 1) reject("unsupported package version");
    const size_t vertices = integer(scan, "vertices", 3, kScanMaxVertices);
    const size_t triangles = integer(scan, "triangles", 1, kScanMaxTriangles);
    const size_t levels = scan.find("color_levels") ? integer(scan, "color_levels", 0, kScanMaxColorLevels) : 0;
    if (triangles << (2 * levels) > kScanMaxTriangles) reject("subdivided colour mesh exceeds " + std::to_string(kScanMaxTriangles) + " triangles");
    if (base64Bytes(need(scan, kPayloadKeys[0], V::Str).str) != vertices * 12) reject("positions must hold 12 bytes per vertex");
    if (base64Bytes(need(scan, kPayloadKeys[1], V::Str).str) != triangles * 12) reject("indices must hold 12 bytes per triangle");
    if (const V* colors = scan.find(kPayloadKeys[2])) {
        if (colors->t != V::Str) reject("colors_rgb8_base64 must be text");
        const size_t bytes = base64Bytes(colors->str);
        if (bytes == std::numeric_limits<size_t>::max() || bytes % 3 || bytes / 3 > kScanMaxVertices) reject("colors must hold 3 bytes per subdivided vertex within capacity");
    } else if (levels) reject("color_levels requires colors_rgb8_base64");
    if (!lowerHex64(need(scan, "payload_sha256", V::Str).str)) reject("payload_sha256 must be lowercase hexadecimal SHA-256");
    if (const V* generator = scan.find("generator"); generator && (generator->t != V::Str || generator->str.empty() || generator->str.size() > 128)) reject("generator must be 1..128 characters");
    if (const V* measured = scan.find("measured")) {
        if (measured->t != V::Obj) reject("measured must be an object of producer evidence");
        if (measured->dump().size() > kScanMaxMeasuredBytes) reject("measured evidence exceeds 1 MiB");
    }
}

V scanPackageSummary(const V& scan) {
    V summary = V::makeObj();
    for (const auto& [key, value] : scan.obj) {
        const bool payload = std::any_of(std::begin(kPayloadKeys), std::end(kPayloadKeys), [&](const char* name) { return key == name; });
        if (payload) summary.set(key.substr(0, key.size() - 7) + "_bytes", V::makeNum(value.t == V::Str ? (double)base64Bytes(value.str) : 0.0));
        else summary.set(key, value);
    }
    return summary;
}

Body evaluateScanMesh(const Feature& feature) {
    Decoded decoded = decodePackage(feature.sourceData);
    const size_t measuredVertices = decoded.positions.size() / 3, measuredTriangles = decoded.indices.size() / 3;
    auto mesh = std::make_unique<Mesh>();
    mesh->pos = std::move(decoded.positions);
    mesh->idx = std::move(decoded.indices);
    if (!decoded.colors.empty()) scanMeshSubdivide(mesh->pos, mesh->idx, decoded.levels);
    if (!decoded.colors.empty() && decoded.colors.size() != mesh->pos.size()) reject("colour count does not match the subdivided mesh");
    mesh->rgb = std::move(decoded.colors);
    mesh->computeNormals();
    const MeshReport audit = analyzeMesh(*mesh);
    V report = V::makeObj();
    const V& scan = feature.sourceData;
    report.set("mesh_operation", V::makeStr("scan_mesh"));
    report.set("geometric_authority", V::makeStr("measured_reference"));
    report.set("mesh_authoritative", V::makeBool(true));
    report.set("exact_geometry", V::makeBool(false));
    report.set("self_intersections_checked", V::makeBool(false));
    report.set("sampled_from_brep", V::makeBool(false));
    report.set("bom_counted", V::makeBool(false));
    report.set("package_format", V::makeStr("ark-scan-mesh"));
    report.set("package_version", V::makeNum(1));
    if (const V* generator = scan.find("generator")) report.set("generator", *generator);
    report.set("payload_sha256", V::makeStr(decoded.digest));
    report.set("measured_vertices", V::makeNum((double)measuredVertices));
    report.set("measured_triangles", V::makeNum((double)measuredTriangles));
    report.set("repeated_index_triangles", V::makeNum((double)decoded.repeatedIndexTriangles));
    report.set("color_levels", V::makeNum(mesh->rgb.empty() ? 0 : decoded.levels));
    report.set("vertex_colors", V::makeBool(!mesh->rgb.empty()));
    report.set("display_vertices", V::makeNum((double)mesh->vertCount()));
    report.set("display_triangles", V::makeNum((double)mesh->triCount()));
    report.set("input_vertices", V::makeNum((double)measuredVertices));
    report.set("input_triangles", V::makeNum((double)measuredTriangles));
    report.set("output_vertices", V::makeNum((double)audit.vertices));
    report.set("output_triangles", V::makeNum((double)audit.triangles));
    report.set("boundary_edges", V::makeNum((double)audit.boundaryEdges));
    report.set("closed_oriented_edges", V::makeBool(audit.closedOriented()));
    report.set("bounds_mm", boundsJson(audit.bounds));
    report.set("topology_fingerprint", V::makeStr(meshTopologyFingerprint(*mesh)));
    report.set("subdivision", V::makeStr("midpoint_flat: colour subdivision does not move the measured surface"));
    Body body;
    body.id = feature.id;
    body.nativeData = std::move(report);
    body.baked = std::move(mesh);
    return body;
}

u64 rawScanFeature(const Document& document) {
    if (document.features.empty() || !document.sketches.empty() || !document.planes.empty() || !document.assembly.empty() || !document.mates.empty()) return 0;
    for (const auto& feature : document.features)
        if (feature.type != FeatureType::ScanMesh || feature.suppressed) return 0;
    return document.features.front().id;
}

std::string scanPolishPrompt(const Document& document, u64 featureId) {
    const Feature* feature = document.find(featureId);
    if (!feature || feature->type != FeatureType::ScanMesh) reject("Polish requires a scan_mesh feature");
    V evidence = V::makeObj();
    evidence.set("feature", V::makeNum((double)featureId));
    evidence.set("name", V::makeStr(feature->name));
    V package = scanPackageSummary(feature->sourceData);
    std::string measured;
    if (const V* fits = package.find("measured")) {
        measured = fits->dump();
        package.obj.erase(std::remove_if(package.obj.begin(), package.obj.end(), [](const auto& item) { return item.first == "measured"; }), package.obj.end());
    }
    evidence.set("package", package);
    if (const Body* body = evaluated(document, featureId)) {
        for (const char* key : {"bounds_mm", "measured_vertices", "measured_triangles", "display_triangles", "vertex_colors", "boundary_edges", "closed_oriented_edges"})
            if (const V* value = body->nativeData.find(key)) evidence.set(key, *value);
    }
    std::ostringstream prompt;
    prompt << "Polish the measured scan reference feature " << featureId << " into an editable ARK parametric model. The user chose \"Polish model with ARK\", authorizing reconstruction. "
              "The scan is a measured triangle mesh in millimetres, +Z up, with the origin on the support plane it stood on, plus measured photo colour. It is immutable reference evidence: it has no B-rep, it never becomes production geometry and it is excluded from the BOM.\n";
    prompt << "First read agent_onboard overview and agent_onboard{topic:\"mesh\"}, then mesh_inspect{id:" << featureId << "} for topology, bounds, scan provenance and the producer's fitted planes, cylinders, edges and envelope. Fit residuals and coverage are measurement evidence, not design intent. Use mesh_raycast on the scan and snapshot views to probe sections and details. Scan summary:\n" << evidence.dump() << "\n";
    if (!measured.empty() && measured.size() <= 24576) prompt << "Producer fit evidence (mm, document frame):\n" << measured << "\n";
    else if (!measured.empty()) prompt << "Producer fit evidence is " << measured.size() << " bytes; read it through mesh_inspect{id:" << featureId << ",include_measured:true}.\n";
    prompt << "Build coherent design intent: meaningful datums, named driving parameters, minimal fully driven sketches and native exact features (extrude, revolve, loft, shell, fillet; hole features only where an opening is measured). Prefer simple stock shapes that the measured fits support, and round a measured value only as a stated assumption. "
              "The underside on the support, occluded cavities and thin or shiny regions are not measured: treat any geometry there as an explicit hypothesis and never invent hidden detail. Keep one physical body per real part.\n";
    prompt << "Use doc_preview and atomic doc_apply with a freshly observed expected_revision. After each reconstruction step call mesh_inspect{id:" << featureId << ",compare_id:<your feature>} to measure sampled deviation in both directions (scan to model shows missing or misplaced geometry; model to scan shows invented geometry). Report mean, p95, max and the fraction within 1 mm, and iterate where they show real disagreement. "
              "Sampled vertex distances are not a Hausdorff bound, an exact equivalence or a manufacturing qualification.\n";
    prompt << "Never edit, replace or delete the scan feature, never widen tolerances and never present the scan mesh, its colours or screenshots as exact geometry. No drawings are authorized. Report the editable features created, the measured deviation evidence, the assumptions made and the regions that remain unmeasured.";
    return prompt.str();
}

V scanInspect(const Document& document, const V& args) {
    for (const auto& [key, value] : args.obj)
        if (key != "id" && key != "compare_id" && key != "max_samples" && key != "include_measured") reject("scan inspection does not accept " + key);
    const V* selector = args.find("id");
    if (!selector) reject("scan inspection requires id");
    const Feature& feature = scanFeature(document, *selector);
    if (feature.type != FeatureType::ScanMesh) reject("feature " + std::to_string(feature.id) + " is not a scan_mesh");
    V out = V::makeObj();
    out.set("id", V::makeNum((double)feature.id));
    out.set("name", V::makeStr(feature.name));
    out.set("suppressed", V::makeBool(feature.suppressed));
    V package = scanPackageSummary(feature.sourceData);
    const V* include = args.find("include_measured");
    if (include && include->t != V::Bool) reject("include_measured must be boolean");
    if (include && !include->b) package.obj.erase(std::remove_if(package.obj.begin(), package.obj.end(), [](const auto& item) { return item.first == "measured"; }), package.obj.end());
    out.set("package", package);
    const Body* body = evaluated(document, feature.id);
    if (!body || !body->baked) {
        out.set("evaluated", V::makeBool(false));
        return out;
    }
    out.set("evaluated", V::makeBool(true));
    out.set("report", body->nativeData.copyValue());
    out.set("coordinate_frame", V::makeStr("feature_local_mm_z_up"));
    if (const V* compare = args.find("compare_id")) {
        size_t maximum = 20000;
        if (const V* limit = args.find("max_samples")) {
            if (limit->t != V::Num || limit->num != std::floor(limit->num) || limit->num < 100 || limit->num > 200000) reject("max_samples must be an integer in 100..200000");
            maximum = (size_t)limit->num;
        }
        const Feature& candidate = [&]() -> const Feature& {
            if (compare->t == V::Num && compare->num >= 1 && compare->num == std::floor(compare->num)) {
                if (const Feature* f = document.find((u64)compare->num)) return *f;
            } else if (compare->t == V::Str) {
                const Feature* match = nullptr;
                for (const auto& f : document.features) if (f.name == compare->str) { if (match) reject("compare_id name is ambiguous"); match = &f; }
                if (match) return *match;
            }
            reject("compare_id feature not found");
        }();
        if (candidate.id == feature.id) reject("compare_id must name a different feature");
        const Body* other = evaluated(document, candidate.id);
        if (!other) reject("compare_id has no evaluated body at this revision");
        const Mesh candidateMesh = other->baked ? *other->baked : other->tessellate(document.tessOpt);
        if (!candidateMesh.triCount()) reject("compare_id has no display triangles");
        const Mesh& scanMesh = *body->baked;
        const size_t measured = (size_t)body->nativeData.find("measured_vertices")->num;
        const NearestTriangles toCandidate(candidateMesh), toScan(scanMesh);
        V comparison = V::makeObj();
        comparison.set("compare_id", V::makeNum((double)candidate.id));
        comparison.set("compare_name", V::makeStr(candidate.name));
        comparison.set("candidate_authority", V::makeStr(other->nativeData.find("brep_base64") ? "exact_brep_display_tessellation" : "mesh"));
        comparison.set("candidate_triangles", V::makeNum((double)candidateMesh.triCount()));
        comparison.set("scan_to_model", deviation(strided(scanMesh, measured, maximum), toCandidate, "measured scan vertices", "candidate display triangles", measured));
        comparison.set("model_to_scan", deviation(strided(candidateMesh, candidateMesh.vertCount(), maximum), toScan, "candidate display vertices", "scan triangles", candidateMesh.vertCount()));
        comparison.set("frame", V::makeStr("both features in their own local coordinates; assembly placements are not applied"));
        comparison.set("method", V::makeStr("unsigned nearest-triangle distance from stride-sampled vertices, both directions"));
        comparison.set("hausdorff_bound", V::makeBool(false));
        comparison.set("exact_equivalence", V::makeBool(false));
        comparison.set("manufacturing_qualified", V::makeBool(false));
        out.set("comparison", comparison);
    }
    return out;
}

} // namespace ark
