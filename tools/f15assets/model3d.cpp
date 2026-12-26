#include "f15assets.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace f15assets {

namespace {

const uint16_t kSignature3d3 = 0x3333;
const int kNoColor = 0xFF; /* the game does not draw these */
const int kUnknownColor = -1;

const int kGltfArrayBuffer = 34962;
const int kGltfElementBuffer = 34963;
const int kGltfFloat = 5126;
const int kGltfUnsignedShort = 5123;
const int kGltfLines = 1;
const int kGltfTriangles = 4;

/* Part of a model stream. */
struct View {
    const uint8_t *data = nullptr;
    size_t size = 0;

    int operator[](size_t index) const { return data[index]; }
    View from(size_t offset) const { return offset >= size ? View() : View{data + offset, size - offset}; }
};

using Vertex = std::array<int, 3>;
using Edge = std::pair<int, int>;
using Triangle = std::array<int, 3>;
using Color = std::array<double, 3>;

struct Line {
    int a;
    int b;
    int color; /* or kUnknownColor */
};

struct Primitives {
    std::vector<Triangle> triangles;
    std::vector<int> triangleColors;
    std::vector<Line> lines;
    std::map<int, int> edgeColors; /* the color of a face that uses the edge */
    std::string error;
};

struct Shape {
    int renderMode = 0;
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;
    std::vector<int> triangleColors;
    std::vector<Line> lines;
    Json metadata = Json::object();
};

/* Polygons and triangles that are already there. */
struct Seen {
    std::set<std::vector<int>> faces;
    std::set<std::pair<Triangle, int>> triangles;
};

Edge sortedEdge(int a, int b) {
    return a < b ? Edge(a, b) : Edge(b, a);
}

/* The color of a face by day, in the same way as the game: through the first of
 * g_colorPalettes, which only changes color 5, and then the palette in flight. */
Color faceColor(int color) {
    static const Bytes palette = defaultPalette(8);
    const size_t base = static_cast<size_t>(color == 5 ? 0 : color) * 3;
    return {palette[base] / 255.0, palette[base + 1] / 255.0, palette[base + 2] / 255.0};
}

/* Every vertex, edge and line has a mask of the faces it is visible with. */
size_t skipVisibilityMask(const View &data, size_t offset, bool wide) {
    const size_t end = offset + (wide ? 4 : 2);
    if (end > data.size) throw std::runtime_error("truncated visibility mask");
    return end;
}

/* The order in which the game draws the groups of primitives if all of them are visible.
 * The stream has two links per group: what to draw before it and after it. */
std::vector<int> decodeDrawOrder(const View &links, int groupCount) {
    std::vector<int> order;
    if (groupCount <= 0 || links.size == 0) return order;

    enum Step { FirstLink,
                DrawThenSecondLink,
                HiddenFirstLink,
                HiddenDrawThenSecondLink,
                Return };
    std::vector<std::pair<int, int>> stack;
    int group = links[0];
    int step = group < groupCount ? FirstLink : HiddenFirstLink;
    for (;;) {
        if (step == Return) {
            if (stack.empty()) return order;
            std::tie(step, group) = stack.back();
            stack.pop_back();
            continue;
        }
        const bool second = step == DrawThenSecondLink || step == HiddenDrawThenSecondLink;
        if (second) order.push_back(group);
        step = second ? static_cast<int>(Return) : step + 1;
        const size_t at = static_cast<size_t>(group) * 2 + (second ? 1 : 0);
        if (at >= links.size) return order;
        const int next = links[at];
        if (next == 0xFF) continue;
        if (stack.size() >= 256) return order;
        stack.emplace_back(step, group);
        group = next;
        step = group < groupCount ? FirstLink : HiddenFirstLink;
    }
}

/* Faces refer to edges. Put these in order to get the vertices around the face. */
std::vector<int> edgeLoop(const std::vector<int> &indices, const std::vector<Edge> &edges) {
    if (indices.size() < 3) return {};
    std::vector<int> unique;
    for (const int index : indices) {
        if (static_cast<size_t>(index) < edges.size() && std::find(unique.begin(), unique.end(), index) == unique.end()) unique.push_back(index);
    }
    if (unique.empty()) return {};
    const auto edgeAt = [&edges](int index) { return edges[static_cast<size_t>(index)]; };

    std::vector<int> loop = {edgeAt(unique[0]).first, edgeAt(unique[0]).second};
    int previous = loop[0];
    int current = loop[1];
    std::vector<int> unused(unique.begin() + 1, unique.end());
    while (!unused.empty()) {
        int next = -1;
        const auto it = std::find_if(unused.begin(), unused.end(), [&](int index) {
            const Edge edge = edgeAt(index);
            if (edge.first == current && edge.second != previous)
                next = edge.second;
            else if (edge.second == current && edge.first != previous)
                next = edge.first;
            else
                return false;
            return true;
        });
        if (it == unused.end()) break;
        unused.erase(it);
        loop.push_back(next);
        previous = current;
        current = next;
        if (current == loop[0]) break;
    }
    if (loop.size() >= 3) return loop;

    /* The edges are not connected. */
    loop.clear();
    for (const int index : unique) {
        for (const int vertex : {edgeAt(index).first, edgeAt(index).second}) {
            if (std::find(loop.begin(), loop.end(), vertex) == loop.end()) loop.push_back(vertex);
        }
    }
    return loop;
}

/* The same for the same polygon, whatever its first vertex and direction are. */
std::vector<int> polygonSignature(const std::vector<int> &vertices) {
    std::vector<int> cycle = vertices;
    cycle.erase(std::unique(cycle.begin(), cycle.end()), cycle.end());
    if (!cycle.empty() && cycle.front() == cycle.back()) cycle.pop_back();
    if (cycle.size() < 3) return {};

    std::vector<int> best = cycle;
    for (int direction = 0; direction < 2; direction++) {
        for (size_t i = 0; i < cycle.size(); i++) {
            std::rotate(cycle.begin(), cycle.begin() + 1, cycle.end());
            best = std::min(best, cycle);
        }
        std::reverse(cycle.begin(), cycle.end());
    }
    return best;
}

Primitives decodeCommands(const View &stream, int commandCount, size_t vertexCount, const std::vector<Edge> &edges, bool wideMask, Seen &seen) {
    Primitives out;
    size_t cursor = 0;
    for (; commandCount > 0 && cursor < stream.size; commandCount--) {
        const int opcode = stream[cursor++];
        if ((opcode & 3) != 1) {
            /* A line. Some shapes are meant to be flat or one-sided, so there are no
             * back faces to add here; they would only cause z-fighting. */
            cursor = skipVisibilityMask(stream, cursor, wideMask);
            if (cursor + 2 > stream.size) break;
            const size_t edge = static_cast<size_t>(stream[cursor]);
            const int color = stream[cursor + 1];
            cursor += 2;
            if (color != kNoColor && edge < edges.size()) out.lines.push_back({edges[edge].first, edges[edge].second, color});
            continue;
        }

        if (cursor >= stream.size) break;
        const size_t edgeCount = static_cast<size_t>(stream[cursor++]);
        if (cursor + edgeCount + 1 > stream.size) break;
        std::vector<int> indices;
        for (size_t i = 0; i < edgeCount; i++) indices.push_back(stream[cursor + i]);
        const int color = stream[cursor + edgeCount];
        cursor += edgeCount + 1;
        if (color == kNoColor) continue;
        for (const int index : indices) out.edgeColors.emplace(index, color);

        std::vector<int> polygon = edgeLoop(indices, edges);
        polygon.erase(std::remove_if(polygon.begin(), polygon.end(), [&](int vertex) { return static_cast<size_t>(vertex) >= vertexCount; }), polygon.end());
        if (polygon.size() < 3) continue;
        const std::vector<int> signature = polygonSignature(polygon);
        if (!signature.empty() && !seen.faces.insert(signature).second) continue;

        for (size_t i = 1; i + 1 < polygon.size(); i++) {
            const Triangle triangle = {polygon[0], polygon[i], polygon[i + 1]};
            if (triangle[0] == triangle[1] || triangle[1] == triangle[2] || triangle[0] == triangle[2]) continue;
            Triangle key = triangle;
            std::sort(key.begin(), key.end());
            if (!seen.triangles.insert({key, color}).second) continue;
            out.triangles.push_back(triangle);
            out.triangleColors.push_back(color);
        }
    }
    return out;
}

void merge(Primitives &out, const Primitives &more) {
    out.triangles.insert(out.triangles.end(), more.triangles.begin(), more.triangles.end());
    out.triangleColors.insert(out.triangleColors.end(), more.triangleColors.begin(), more.triangleColors.end());
    out.lines.insert(out.lines.end(), more.lines.begin(), more.lines.end());
    for (const auto &entry : more.edgeColors) out.edgeColors[entry.first] = entry.second;
}

Primitives decodePrimitives(const View &stream, size_t cursor, size_t vertexCount, const std::vector<Edge> &edges, bool wideMask, int faceCount) {
    Primitives out;
    if (cursor >= stream.size) {
        out.error = "missing_primitive_payload";
        return out;
    }
    const int commandCount = stream[cursor];
    const View rest = stream.from(cursor + 1);
    Seen seen;
    try {
        if (commandCount != 0xFF) {
            merge(out, decodeCommands(rest, commandCount, vertexCount, edges, wideMask, seen));
            return out;
        }

        /* Groups of commands, one for each face normal, drawn in an order that depends on
         * the view: an unused byte, the links for the order, the offset of each group, the
         * number of commands in each group, and then the commands. */
        if (rest.size == 0) {
            out.error = "empty_rle_stream";
            return out;
        }
        const size_t groupCount = static_cast<size_t>(faceCount);
        const size_t offsets = groupCount * 2 + 1;
        const size_t counts = offsets + groupCount * 2;
        const size_t commands = counts + groupCount;
        if (commands > rest.size) {
            out.error = "truncated_rle_payload";
            return out;
        }

        /* The game skips groups that face away. All of them are needed here, also those
         * that are not in the order. */
        std::vector<int> groups;
        std::vector<int> order = decodeDrawOrder(rest.from(1), faceCount);
        order.erase(std::find(order.begin(), order.end(), 0xFF), order.end());
        for (int group = 0; group < faceCount; group++) order.push_back(group);
        for (const int group : order) {
            if (group < faceCount && std::find(groups.begin(), groups.end(), group) == groups.end()) groups.push_back(group);
        }
        const View commandData = rest.from(commands);
        for (const int group : groups) {
            const size_t at = offsets + static_cast<size_t>(group) * 2;
            const int offset = static_cast<int16_t>(rest[at] | rest[at + 1] << 8);
            if (offset < 0 || static_cast<size_t>(offset) >= commandData.size) continue;
            merge(out, decodeCommands(commandData.from(static_cast<size_t>(offset)), rest[counts + static_cast<size_t>(group)], vertexCount, edges, wideMask, seen));
        }
    } catch (const std::runtime_error &error) {
        out.error = std::string("decode_exception:") + error.what();
    }
    return out;
}

/* A way to read the edges, and where the data after them starts. */
struct EdgeTable {
    std::vector<Edge> edges;
    size_t end = 0;
    int score = 0;
    std::string error;
};

EdgeTable decodeEdges(const View &data, int count, bool wideMask) {
    EdgeTable table;
    for (int i = 0; i < count; i++) {
        const size_t endpoints = table.end + (wideMask ? 4 : 2);
        if (endpoints > data.size) {
            table.error = "truncated_visibility_mask";
            return table;
        }
        table.end = endpoints;
        if (endpoints + 2 > data.size) {
            table.error = "truncated_edge_endpoints";
            return table;
        }
        table.edges.emplace_back(data[endpoints], data[endpoints + 1]);
        table.end += 2;
    }
    return table;
}

/* Edges can be stored without their endpoints if they are not visible, and the stream does
 * not say for which edges that is. Find all positions where the edges can end, each with
 * the edges that have the most valid endpoints. */
std::vector<EdgeTable> guessEdges(const View &data, int count, bool wideMask, size_t vertexCount) {
    const size_t maskSize = wideMask ? 4 : 2;
    std::vector<EdgeTable> states(1);
    for (int i = 0; i < count && !states.empty(); i++) {
        const size_t minTail = static_cast<size_t>(count - i - 1) * maskSize + 1;
        std::vector<EdgeTable> next;
        std::unordered_map<size_t, size_t> byEnd;
        const auto offer = [&](const EdgeTable &from, Edge edge, size_t end, int score, bool replaceEqual) {
            const auto added = byEnd.emplace(end, next.size());
            if (added.second) {
                next.emplace_back();
            } else {
                const int current = next[added.first->second].score;
                if (score < current || (score == current && !replaceEqual)) return;
            }
            EdgeTable &table = next[added.first->second];
            table.edges = from.edges;
            table.edges.push_back(edge);
            table.end = end;
            table.score = score;
        };
        for (const EdgeTable &state : states) {
            const size_t end = state.end + maskSize;
            if (end + minTail > data.size) continue;
            offer(state, Edge(0, 0), end, state.score, true);
            if (end + 2 + minTail > data.size) continue;
            const Edge edge(data[end], data[end + 1]);
            const int valid = (static_cast<size_t>(edge.first) < vertexCount ? 1 : 0) + (static_cast<size_t>(edge.second) < vertexCount ? 1 : 0);
            offer(state, edge, end + 2, state.score + valid, false);
        }
        states = std::move(next);
    }
    states.erase(std::remove_if(states.begin(), states.end(), [&](const EdgeTable &table) { return table.end >= data.size; }), states.end());
    return states;
}

std::vector<int> intList(const Json &pool, const char *key) {
    std::vector<int> values;
    for (const Json &item : pool.at(key).items()) values.push_back(static_cast<int>(item.asInt()));
    return values;
}

/* The coordinates that several shapes in a file refer to. */
struct SharedPool {
    std::vector<int> indices[3];
    std::vector<int> values[3];

    explicit SharedPool(const Json &pool) {
        if (!pool.isObject()) return;
        static const char *const names[3][2] = {{"x_indices", "x_values"}, {"y_indices", "y_values"}, {"z_indices", "z_values"}};
        for (int axis = 0; axis < 3; axis++) {
            indices[axis] = intList(pool, names[axis][0]);
            values[axis] = intList(pool, names[axis][1]);
        }
    }

    bool lookup(size_t ref, Vertex &vertex) const {
        vertex = {0, 0, 0};
        if (ref >= indices[0].size() || ref >= indices[1].size() || ref >= indices[2].size()) return false;
        for (size_t axis = 0; axis < 3; axis++) {
            const size_t index = static_cast<size_t>(indices[axis][ref]);
            if (index < values[axis].size()) vertex[axis] = values[axis][index];
        }
        return true;
    }
};

Shape decodeShape(const View &stream, const SharedPool &pool) {
    Shape shape;
    size_t cursor = 0;
    shape.renderMode = stream[cursor++];

    std::vector<int> lodRecords;
    for (; cursor + 2 < stream.size && (stream[cursor] & 0x80); cursor += 3) lodRecords.push_back(stream[cursor]);
    std::vector<int> transformRecords;
    for (; cursor < stream.size && (stream[cursor] & 0x60) == 0x60; cursor++) transformRecords.push_back(stream[cursor]);
    const auto setRecords = [&] {
        shape.metadata.set("lod_records", Json::arrayOf(lodRecords));
        shape.metadata.set("transform_records", Json::arrayOf(transformRecords));
    };
    if (cursor >= stream.size) {
        setRecords();
        return shape;
    }

    /* Normals, against which the visibility masks are made. */
    const int faceCount = stream[cursor++] & 0x1F;
    const bool wideMask = faceCount > 0x10;
    cursor += static_cast<size_t>(faceCount) * 8;
    if (cursor > stream.size) throw std::runtime_error("truncated 3D3 face-normal block");
    shape.metadata.set("face_count", faceCount);
    if (cursor >= stream.size) {
        setRecords();
        return shape;
    }

    const int vertexHeader = stream[cursor++];
    int unresolved = 0;
    for (int i = 0; i < (vertexHeader & 0x7F) && cursor < stream.size; i++) {
        cursor = skipVisibilityMask(stream, cursor, wideMask);
        Vertex vertex;
        if (vertexHeader & 0x80) {
            if (cursor >= stream.size) break;
            if (!pool.lookup(static_cast<size_t>(stream[cursor++]), vertex)) unresolved++;
        } else {
            if (cursor + 6 > stream.size) break;
            for (int &value : vertex) {
                value = static_cast<int16_t>(stream[cursor] | stream[cursor + 1] << 8);
                cursor += 2;
            }
        }
        shape.vertices.push_back(vertex);
    }
    if (cursor >= stream.size) {
        setRecords();
        shape.metadata.set("unresolved_vertex_count", unresolved);
        return shape;
    }

    const int edgeCount = stream[cursor++];
    const View payload = stream.from(cursor);
    const size_t vertexCount = shape.vertices.size();
    EdgeTable table = decodeEdges(payload, edgeCount, wideMask);
    Primitives primitives = decodePrimitives(payload, table.end, vertexCount, table.edges, wideMask, faceCount);
    std::string error = primitives.error.empty() ? table.error : primitives.error;
    const char *mode = "fixed";

    const std::vector<EdgeTable> guesses = guessEdges(payload, edgeCount, wideMask, vertexCount);
    if (!error.empty() || primitives.triangles.empty()) {
        /* Not all endpoints are there. Take the guess that gives the most. */
        using Score = std::tuple<bool, std::ptrdiff_t, size_t, size_t, std::ptrdiff_t>;
        const EdgeTable *best = nullptr;
        Primitives bestPrimitives;
        Score bestScore;
        for (const EdgeTable &guess : guesses) {
            const auto usable = std::count_if(guess.edges.begin(), guess.edges.end(), [&](const Edge &edge) {
                return static_cast<size_t>(edge.first) < vertexCount && static_cast<size_t>(edge.second) < vertexCount && edge.first != edge.second;
            });
            Primitives result = decodePrimitives(payload, guess.end, vertexCount, guess.edges, wideMask, faceCount);
            const Score score(result.error.empty(), usable, result.triangles.size(), result.lines.size(), -static_cast<std::ptrdiff_t>(guess.end));
            if (!best || score > bestScore) {
                best = &guess;
                bestScore = score;
                bestPrimitives = std::move(result);
            }
        }
        if (best && bestPrimitives.error.empty() && !bestPrimitives.triangles.empty()) {
            table = *best;
            primitives = std::move(bestPrimitives);
            error.clear();
            mode = "adaptive";
        }
    }

    /* Also show the edges that the game does not draw as a line, in the color of a face
     * next to them. */
    std::map<Edge, int> colorByEdge;
    std::map<int, int> colorCounts;
    for (size_t i = 0; i < primitives.triangles.size(); i++) {
        const Triangle &t = primitives.triangles[i];
        const int color = primitives.triangleColors[i];
        colorCounts[color]++;
        colorByEdge.emplace(sortedEdge(t[0], t[1]), color);
        colorByEdge.emplace(sortedEdge(t[1], t[2]), color);
        colorByEdge.emplace(sortedEdge(t[2], t[0]), color);
    }
    int dominantColor = kUnknownColor;
    for (const auto &entry : colorCounts) {
        if (dominantColor == kUnknownColor || entry.second > colorCounts[dominantColor]) dominantColor = entry.first;
    }
    std::set<Edge> drawn;
    for (const Line &line : primitives.lines) drawn.insert(sortedEdge(line.a, line.b));
    for (size_t i = 0; i < table.edges.size(); i++) {
        const Edge &edge = table.edges[i];
        if (edge.first == edge.second || static_cast<size_t>(edge.first) >= vertexCount || static_cast<size_t>(edge.second) >= vertexCount) continue;
        const Edge key = sortedEdge(edge.first, edge.second);
        if (drawn.count(key)) continue;
        const auto byIndex = primitives.edgeColors.find(static_cast<int>(i));
        const auto byEdge = colorByEdge.find(key);
        const int color = byIndex != primitives.edgeColors.end() ? byIndex->second : byEdge != colorByEdge.end() ? byEdge->second
                                                                                                                 : dominantColor;
        primitives.lines.push_back({edge.first, edge.second, color});
    }

    shape.metadata.set("edge_count", edgeCount);
    setRecords();
    shape.metadata.set("unresolved_vertex_count", unresolved);
    shape.metadata.set("edge_decode_mode", mode);
    shape.metadata.set("edge_candidates", guesses.size());
    shape.metadata.set("edge_decode_error", error.empty() ? Json() : Json(error));
    shape.metadata.set("face_edge_color_count", primitives.edgeColors.size());
    shape.metadata.set("dominant_face_color", dominantColor == kUnknownColor ? Json() : Json(dominantColor));
    shape.triangles = std::move(primitives.triangles);
    shape.triangleColors = std::move(primitives.triangleColors);
    shape.lines = std::move(primitives.lines);
    return shape;
}

std::string shapeLabel(const Json *names, size_t index) {
    char number[32];
    snprintf(number, sizeof(number), "shape_%03u", static_cast<unsigned>(index));
    const Json *name = names ? names->find(std::to_string(index)) : nullptr;
    if (!name) return number;

    std::string safe;
    bool replaced = false;
    for (const char ch : name->asString()) {
        const bool keep = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || strchr("_.-", ch);
        if (keep)
            safe += ch;
        else if (!replaced)
            safe += '_';
        replaced = !keep;
    }
    const size_t first = safe.find_first_not_of('_');
    if (first == std::string::npos) return number;
    safe = safe.substr(first, safe.find_last_not_of('_') - first + 1).substr(0, 64);
    return std::string(number) + "_" + safe;
}

/* Builds a glTF with all its data in one buffer. */
class GltfWriter {
  public:
    Json accessors = Json::array();
    Json bufferViews = Json::array();
    Json materials = Json::array();
    Bytes buffer;

    int addAccessor(const Bytes &data, int target, int componentType, const char *type, size_t count, Json min, Json max) {
        while (buffer.size() % 4 != 0) buffer.push_back(0);
        bufferViews.push(Json::object().set("buffer", 0).set("byteOffset", buffer.size()).set("byteLength", data.size()).set("target", target));
        append(buffer, data);
        accessors.push(Json::object()
                           .set("bufferView", bufferViews.size() - 1)
                           .set("byteOffset", 0)
                           .set("componentType", componentType)
                           .set("count", count)
                           .set("type", type)
                           .set("min", std::move(min))
                           .set("max", std::move(max)));
        return static_cast<int>(accessors.size()) - 1;
    }

    int addPositions(const std::vector<Vertex> &vertices) {
        Bytes data;
        Vertex low = vertices[0];
        Vertex high = vertices[0];
        for (const Vertex &vertex : vertices) {
            for (size_t axis = 0; axis < 3; axis++) {
                const float value = static_cast<float>(vertex[axis]);
                uint32_t bits;
                static_assert(sizeof(bits) == sizeof(value), "glTF needs 32-bit floats");
                memcpy(&bits, &value, sizeof(bits));
                writeU16(data, bits & 0xFFFF);
                writeU16(data, bits >> 16);
                low[axis] = std::min(low[axis], vertex[axis]);
                high[axis] = std::max(high[axis], vertex[axis]);
            }
        }
        const auto bounds = [](const Vertex &v) { return Json::arrayOf(std::vector<double>(v.begin(), v.end())); };
        return addAccessor(data, kGltfArrayBuffer, kGltfFloat, "VEC3", vertices.size(), bounds(low), bounds(high));
    }

    Json addPrimitive(int positions, const std::vector<int> &indices, size_t vertexCount, int mode, int material) {
        Bytes data;
        for (const int index : indices) writeU16(data, index);
        const int accessor = addAccessor(data, kGltfElementBuffer, kGltfUnsignedShort, "SCALAR", indices.size(),
                                         Json::array().push(0), Json::array().push(vertexCount - 1));
        return Json::object()
            .set("attributes", Json::object().set("POSITION", positions))
            .set("indices", accessor)
            .set("mode", mode)
            .set("material", material);
    }

    int addMaterial(const char *prefix, int color) {
        char name[40];
        snprintf(name, sizeof(name), "%s_color_0x%02x", prefix, static_cast<unsigned>(color));
        Json factor = Json::arrayOf(faceColor(color));
        factor.push(1.0);
        materials.push(Json::object()
                           .set("name", name)
                           .set("doubleSided", true)
                           .set("pbrMetallicRoughness", Json::object()
                                                            .set("baseColorFactor", std::move(factor))
                                                            .set("metallicFactor", 0.0)
                                                            .set("roughnessFactor", 1.0)));
        return static_cast<int>(materials.size()) - 1;
    }

    Json addShape(const Shape &shape) {
        Json primitives = Json::array();
        if (shape.vertices.empty()) return primitives;
        const int positions = addPositions(shape.vertices);

        std::vector<std::pair<int, std::vector<int>>> trianglesByColor;
        for (size_t i = 0; i < shape.triangles.size(); i++) {
            const int color = shape.triangleColors[i];
            auto it = std::find_if(trianglesByColor.begin(), trianglesByColor.end(), [color](const auto &entry) { return entry.first == color; });
            if (it == trianglesByColor.end()) it = trianglesByColor.insert(it, {color, {}});
            it->second.insert(it->second.end(), shape.triangles[i].begin(), shape.triangles[i].end());
        }
        for (const auto &entry : trianglesByColor) {
            primitives.push(addPrimitive(positions, entry.second, shape.vertices.size(), kGltfTriangles, addMaterial("faces", entry.first)));
        }

        std::map<int, std::set<Edge>> linesByColor;
        for (const Line &line : shape.lines) {
            if (line.a != line.b) linesByColor[line.color].insert(sortedEdge(line.a, line.b));
        }
        for (const auto &entry : linesByColor) {
            std::vector<int> indices;
            for (const Edge &edge : entry.second) {
                indices.push_back(edge.first);
                indices.push_back(edge.second);
            }
            const int material = entry.first == kUnknownColor ? 0 : addMaterial("lines", entry.first);
            primitives.push(addPrimitive(positions, indices, shape.vertices.size(), kGltfLines, material));
        }
        return primitives;
    }
};

/* The glTF without its buffer, which goes into buffer. */
Json buildGltf(const Json &models, Bytes &buffer) {
    if (models.at("format").asString() != "3D3") throw std::runtime_error("invalid payload format");
    const Bytes modelData = fromBase64(models.at("model_data").asString());
    const size_t modelSize = std::min(modelData.size(), static_cast<size_t>(models.at("model_data_size").asInt()));
    const std::vector<int> offsets = intList(models, "shape_offsets");
    const Json *names = models.find("shape_names");
    const Json &poolJson = models.at("shared_vertex_pool");
    const SharedPool pool(poolJson);

    GltfWriter writer;
    writer.materials.push(Json::object().set("name", "wireframe").set("doubleSided", true));
    writer.materials.push(Json::object().set("name", "faces").set("doubleSided", true));
    Json meshes = Json::array();
    Json nodes = Json::array();
    Json sceneNodes = Json::array();
    Json skipped = Json::array();

    for (size_t index = 0; index < offsets.size(); index++) {
        const size_t start = static_cast<size_t>(offsets[index]);
        if (start >= modelSize) continue;
        size_t end = modelSize;
        if (index + 1 < offsets.size()) end = std::max(start, std::min(modelSize, static_cast<size_t>(offsets[index + 1])));

        Shape shape;
        if (start == end) {
            shape.metadata.set("render_error", "empty_shape_payload").set("shape_index", index);
        } else {
            try {
                shape = decodeShape(View{modelData.data() + start, end - start}, pool);
            } catch (const std::runtime_error &error) {
                shape = Shape();
                shape.metadata.set("render_error", error.what()).set("shape_index", index).set("shape_offset", start).set("shape_end", end);
            }
        }

        const std::string label = shapeLabel(names, index);
        Json primitives = writer.addShape(shape);
        if (primitives.size() == 0) {
            /* Slots that the game never draws. A mesh without primitives is not valid. */
            skipped.push(Json::object()
                             .set("shape_index", index)
                             .set("shape_name", label)
                             .set("shape_offset", start)
                             .set("shape_end", end)
                             .set("render_mode", shape.renderMode)
                             .set("shape_payload", shape.metadata));
            continue;
        }
        sceneNodes.push(nodes.size());
        nodes.push(Json::object().set("name", label).set("mesh", meshes.size()));
        meshes.push(Json::object()
                        .set("name", label)
                        .set("primitives", std::move(primitives))
                        .set("extras", Json::object()
                                           .set("shape_index", index)
                                           .set("shape_name", label)
                                           .set("render_mode", shape.renderMode)
                                           .set("shape_offset", start)
                                           .set("shape_end", end)
                                           .set("shape_payload", shape.metadata)));
    }

    Json poolSummary;
    if (poolJson.isObject()) {
        poolSummary = Json::object()
                          .set("index_count", pool.indices[0].size())
                          .set("x_value_count", pool.values[0].size())
                          .set("y_value_count", pool.values[1].size())
                          .set("z_value_count", pool.values[2].size());
    }
    buffer = std::move(writer.buffer);
    return Json::object()
        .set("asset", Json::object().set("version", "2.0").set("generator", "f15assets"))
        .set("scenes", Json::array().push(Json::object().set("name", "default").set("nodes", std::move(sceneNodes))))
        .set("nodes", std::move(nodes))
        .set("meshes", std::move(meshes))
        .set("materials", std::move(writer.materials))
        .set("accessors", std::move(writer.accessors))
        .set("bufferViews", std::move(writer.bufferViews))
        .set("buffers", Json::array().push(Json::object().set("byteLength", buffer.size())))
        .set("extras", Json::object()
                           .set("format", "3D3")
                           .set("model_data_size", models.at("model_data_size"))
                           .set("shape_offsets", models.at("shape_offsets"))
                           .set("shape_names", names ? *names : Json::object())
                           .set("has_shared_vertex_pool", poolJson.isObject())
                           .set("shared_vertex_pool", std::move(poolSummary))
                           .set("skipped_shapes", std::move(skipped)));
}

} // namespace

Json parse3d3(const Bytes &data) {
    size_t offset = 0;
    const auto need = [&](size_t size, const char *what) {
        if (offset + size > data.size()) throw std::runtime_error(std::string("truncated .3D3 ") + what);
    };
    need(6, "header");
    if (readU16(data, 0) != kSignature3d3) throw std::runtime_error("bad .3D3 signature");
    const size_t shapeCount = readU16(data, 2);
    offset = 4;
    need(shapeCount * 2, "shape table");
    Json shapeOffsets = Json::array();
    for (size_t i = 0; i < shapeCount; i++, offset += 2) shapeOffsets.push(readU16(data, offset));

    need(2, "model size");
    const size_t modelSize = readU16(data, offset);
    offset += 2;
    need(modelSize, "model payload");
    const Bytes modelData = slice(data, offset, modelSize);
    offset += modelSize;

    Json pool;
    if (offset < data.size() && data[offset] != 0) {
        pool = Json::object();
        const size_t refCount = data[offset++];
        for (const char *key : {"x_indices", "y_indices", "z_indices"}) {
            need(refCount, "shared index arrays");
            pool.set(key, Json::arrayOf(slice(data, offset, refCount)));
            offset += refCount;
        }
        for (const char *key : {"x_values", "y_values", "z_values"}) {
            need(1, "coordinate count");
            const size_t valueCount = data[offset++];
            need(valueCount * 2, "coordinate values");
            Json values = Json::array();
            for (size_t i = 0; i < valueCount; i++, offset += 2) values.push(readS16(data, offset));
            pool.set(key, std::move(values));
        }
    }

    return Json::object()
        .set("format", "3D3")
        .set("version", 1)
        .set("signature", kSignature3d3)
        .set("shape_offsets", std::move(shapeOffsets))
        .set("model_data", toBase64(modelData))
        .set("model_data_size", modelSize)
        .set("shared_vertex_pool", std::move(pool))
        .set("trailing_bytes", toBase64(slice(data, offset, data.size())));
}

Json exportGltf(const Json &models) {
    Bytes buffer;
    Json gltf = buildGltf(models, buffer);
    gltf.at("buffers").items()[0].set("uri", "data:application/octet-stream;base64," + toBase64(buffer));
    return gltf;
}

Bytes exportGlb(const Json &models) {
    Bytes buffer;
    std::string json = buildGltf(models, buffer).dump(Json::Style::Compact);
    json.resize((json.size() + 3) / 4 * 4, ' ');
    buffer.resize((buffer.size() + 3) / 4 * 4);

    Bytes out;
    const auto text = [&out](const char *tag) { out.insert(out.end(), tag, tag + 4); };
    const auto u32 = [&out](size_t value) {
        writeU16(out, static_cast<int64_t>(value & 0xFFFF));
        writeU16(out, static_cast<int64_t>(value >> 16));
    };
    text("glTF");
    u32(2);
    u32(12 + 8 + json.size() + 8 + buffer.size());
    u32(json.size());
    text("JSON");
    out.insert(out.end(), json.begin(), json.end());
    u32(buffer.size());
    out.insert(out.end(), {'B', 'I', 'N', 0});
    append(out, buffer);
    return out;
}

} // namespace f15assets
