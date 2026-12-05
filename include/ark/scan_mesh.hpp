#pragma once
// 089E measured scan reference: a large indexed triangle mesh with optional
// measured colour, embedded natively in a document as `scan_mesh`.
//
// Package contract `ark-scan-mesh` version 1 (feature key `scan`):
//   format "ark-scan-mesh", version 1,
//   vertices V, triangles T                      counts of the measured mesh
//   positions_f32le_base64                       12*V bytes, mm, document frame (+Z up)
//   indices_u32le_base64                         12*T bytes, counter-clockwise triangles
//   color_levels L (0..3, default 0)             colours are given for the mesh after L
//                                                midpoint subdivisions (scanMeshSubdivide)
//   colors_rgb8_base64 (optional)                3 sRGB bytes per subdivided vertex
//   payload_sha256                               SHA-256 of positions || indices || colors bytes
//   generator (optional), measured (optional object: producer fit evidence)
// Unknown keys reject. The scan is measured reference data: it has no B-rep,
// never selects production geometry and is excluded from BOM counting.
#include "ark/model.hpp"
#include <string>
#include <vector>

namespace ark {

constexpr size_t kScanMaxVertices = 2097152;        // measured and subdivided display vertices
constexpr size_t kScanMaxTriangles = 4194304;       // measured and subdivided display triangles
constexpr int kScanMaxColorLevels = 3;
constexpr size_t kScanMaxMeasuredBytes = 1048576;   // producer evidence object, serialized

// Cheap structural validation without decoding the payload. Throws on failure.
void validateScanPackage(const arkjson::Value& scan);
// The authored package without its binary payload strings, for cache keys and agents.
arkjson::Value scanPackageSummary(const arkjson::Value& scan);
// Decodes, verifies payload_sha256, subdivides and returns the coloured display body.
Body evaluateScanMesh(const Feature& feature);

// Midpoint subdivision every package producer must reproduce. Existing vertices keep
// their order; one vertex per undirected edge follows, numbered in the order the
// triangles (edges a-b, b-c, c-a) first reach it; each triangle (a,b,c) becomes
// (a,ab,ca)(ab,b,bc)(ca,bc,c)(ab,bc,ca). Positions are edge midpoints.
void scanMeshSubdivide(std::vector<f32>& positions, std::vector<u32>& indices, int levels);
// Vertex count after `levels` subdivisions, from the connectivity alone.
size_t scanMeshSubdividedVertexCount(size_t vertices, const std::vector<u32>& indices, int levels);

// A document is a raw scan when every feature is an active scan_mesh and nothing
// else has been authored yet. Returns the first scan feature id, or 0.
u64 rawScanFeature(const Document& document);
// The reconstruction brief Studio sends when the user chooses "Polish model with ARK".
std::string scanPolishPrompt(const Document& document, u64 featureId);

// Scan evidence for `mesh_inspect{id, compare_id?, max_samples?, include_measured?}` on a scan id.
arkjson::Value scanInspect(const Document& document, const arkjson::Value& args);

} // namespace ark
