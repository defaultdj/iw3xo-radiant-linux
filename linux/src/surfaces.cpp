#include "iw3xo/surfaces.hpp"
#include "iw3xo/text.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <sstream>

namespace iw3xo::surfaces {
namespace {
using namespace math;
Vec3 sub(Vec3 a, Vec3 b) {
    for (int k = 0; k < 3; k++)
        a[k] -= b[k];
    return a;
}
void grid(Mesh &mesh, const brushes::Brush &b) {
    auto &out = mesh[b.mesh_material];
    auto get = [&](size_t i, size_t j) {
        Vertex v{b.mesh_rows[i][j], {}};
        if (i < b.mesh_uv.size() && j < b.mesh_uv[i].size())
            for (int k = 0; k < 2; k++)
                v.texels[k] = b.mesh_uv[i][j][k];
        return v;
    };
    auto quad = [&](Vertex a, Vertex b, Vertex c, Vertex d) {
        out.insert(out.end(), {a, b, c, c, d, a});
    };
    const auto &rows = b.mesh_rows;
    if (rows.empty())
        return;
    if (b.kind == "curve" && rows.size() % 2 == 1 && rows[0].size() % 2 == 1 &&
        std::all_of(rows.begin(), rows.end(),
                    [&](auto &row) { return row.size() == rows[0].size(); })) {
        auto weights = [](float t) { return Vec3{(1 - t) * (1 - t), 2 * t * (1 - t), t * t}; };
        for (size_t i = 2; i < rows.size(); i += 2)
            for (size_t j = 2; j < rows[0].size(); j += 2) {
                Vertex patch[5][5]{};
                for (int x = 0; x <= 4; x++)
                    for (int y = 0; y <= 4; y++) {
                        auto &v = patch[x][y];
                        for (int a = 0; a < 3; a++)
                            for (int h = 0; h < 3; h++) {
                                auto p = get(i - 2 + a, j - 2 + h);
                                float w = weights(x * .25f)[a] * weights(y * .25f)[h];
                                for (int k = 0; k < 3; k++)
                                    v.point[k] += p.point[k] * w;
                                for (int k = 0; k < 2; k++)
                                    v.texels[k] += p.texels[k] * w;
                            }
                        if (x && y)
                            quad(patch[x - 1][y - 1], patch[x][y - 1], v, patch[x - 1][y]);
                    }
            }
        return;
    }
    for (size_t i = 1; i < rows.size(); i++)
        for (size_t j = 1; j < std::min(rows[i].size(), rows[i - 1].size()); j++)
            quad(get(i - 1, j - 1), get(i, j - 1), get(i, j), get(i - 1, j));
}

// Little-endian, bounded reads for the IW3 raw asset formats.
struct Reader {
    const std::string &data;
    size_t pos = 0;
    void skip(size_t n) {
        if (pos > data.size() || n > data.size() - pos)
            throw std::runtime_error("truncated asset");
        pos += n;
    }
    unsigned read(unsigned n) {
        skip(n);
        unsigned v = 0;
        for (unsigned i = 0; i < n; i++)
            v |= unsigned((unsigned char)data[pos - n + i]) << (8 * i);
        return v;
    }
    float scalar() {
        float f = std::bit_cast<float>(read(4));
        if (!std::isfinite(f))
            throw std::runtime_error("invalid vertex");
        return f;
    }
    std::string name() {
        auto end = data.find('\0', pos);
        if (end == std::string::npos || end - pos > 512)
            throw std::runtime_error("bad asset string");
        auto s = data.substr(pos, end - pos);
        pos = end + 1;
        return s;
    }
};
std::string asset(const std::filesystem::path &dir, const std::string &name) {
    if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\") != std::string::npos)
        throw std::runtime_error("invalid asset name");
    return text::read_file((dir / name).string());
}
} // namespace

void append(Mesh &mesh, const brushes::Brush &b, const std::vector<brushes::Edge> &edges) {
    if (!b.mesh_rows.empty())
        return grid(mesh, b);
    for (const auto &plane : b.planes) {
        auto n = plane.normal();
        std::vector<Vec3> face;
        for (auto &edge : edges)
            for (auto p : edge) {
                if (std::abs(dot(n, sub(p, plane.points[0]))) < .005f &&
                    std::find(face.begin(), face.end(), p) == face.end())
                    face.push_back(p);
            }
        if (face.size() < 3)
            continue;
        Vec3 center{};
        for (auto p : face)
            for (int k = 0; k < 3; k++)
                center[k] += p[k] / face.size();
        auto u = normalized(sub(face[0], center)), v = cross(n, u);
        auto angle = [&](Vec3 p) {
            auto d = sub(p, center);
            return std::atan2(dot(d, v), dot(d, u));
        };
        std::sort(face.begin(), face.end(), [&](Vec3 a, Vec3 b) { return angle(a) < angle(b); });
        float w = 128, h = 128, s = 0, t = 0, r = 0;
        std::istringstream args(plane.arguments);
        args.imbue(std::locale::classic());
        args >> w >> h >> s >> t >> r;
        float c = std::cos(radians(r)), sn = std::sin(radians(r));
        auto vertex = [&](Vec3 p) {
            bool floor = std::abs(n[2]) >= std::max(std::abs(n[0]), std::abs(n[1]));
            float x = (!floor && std::abs(n[0]) > std::abs(n[1])) ? p[1] : p[0];
            float y = floor ? -p[1] : -p[2];
            return Vertex{
                p, {(c * x - sn * y) / (w ? w : 128), (sn * x + c * y) / (h ? h : 128)}, {s, t}};
        };
        auto &out = mesh[plane.material];
        for (size_t i = 2; i < face.size(); i++)
            out.insert(out.end(), {vertex(face[0]), vertex(face[i - 1]), vertex(face[i])});
    }
}

std::string color_map(const std::string &material) {
    Reader m{material, 48};
    auto count = m.read(2);
    m.skip(6);
    m.pos = m.read(4);
    for (unsigned i = 0; i < count; i++) {
        Reader key{material, m.read(4)};
        m.skip(4);
        Reader image{material, m.read(4)};
        if (key.name() == "colorMap")
            return image.name();
    }
    return {};
}

Mesh model(const std::filesystem::path &raw, const std::string &name) {
    auto bytes = asset(raw / "xmodel", name);
    Reader m{bytes};
    if (m.read(2) != 25)
        throw std::runtime_error("unsupported XModel version");
    m.skip(25);
    m.name();
    std::string lod;
    for (int i = 0; i < 4; i++) {
        m.skip(4);
        auto s = m.name();
        if (!i)
            lod = s;
    }
    m.skip(4);
    auto collisions = m.read(4);
    for (unsigned i = 0; i < collisions; i++) {
        auto triangles = m.read(4);
        m.skip(36 + size_t(triangles) * 48);
    }
    auto data = asset(raw / "xmodelsurfs", lod);
    Reader a{data};
    if (a.read(2) != 25)
        throw std::runtime_error("unsupported surface version");
    auto count = a.read(2);
    if (count != m.read(2))
        throw std::runtime_error("material count mismatch");
    Mesh mesh;
    for (unsigned i = 0; i < count; i++) {
        auto &out = mesh[m.name()];
        auto type = a.read(1);
        a.skip(2);
        auto nv = a.read(2), nt = a.read(2);
        if ((type != 0 && type != 2) || a.read(2) != nv || a.read(4) != 0)
            throw std::runtime_error("non-rigid surface");
        std::vector<Vertex> verts(nv);
        for (auto &vertex : verts) {
            a.skip(16);
            for (float &n : vertex.uv)
                n = a.scalar();
            a.skip(24);
            for (float &n : vertex.point)
                n = a.scalar();
        }
        for (unsigned k = 0; k < nt * 3; k++)
            out.push_back(verts.at(a.read(2)));
    }
    if (a.pos != data.size())
        throw std::runtime_error("unexpected surface data");
    return mesh;
}
} // namespace iw3xo::surfaces
