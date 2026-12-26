#include "materials.hpp"
#include "viewport.hpp"
#include "iw3xo/iwi.hpp"
#include "iw3xo/text.hpp"
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QOpenGLShaderProgram>
#include <QTimer>
#include <cmath>
#include <set>
#include <zip.h>

using namespace iw3xo;
namespace fs = std::filesystem;
namespace {
using materials::Images;
bool hidden(const std::string &s) {
    static const std::set<std::string> tools = {
        "caulk",      "hint",   "portal",     "portal_nodraw", "lightgrid_volume",
        "shadow",     "origin", "trigger",    "collision",     "ladder",
        "structural", "skip",   "areaportal", "occluder",      "volume",
        "sky",        "skybox", "playerclip", "weapclip"};
    return tools.contains(s) || s.starts_with("clip") || s.starts_with("mantle") ||
           s.starts_with("nodraw") || s.starts_with("sky_") || s.starts_with("trigger_");
}
struct Placement {
    QMatrix4x4 model;
    int owner;
    bool prop;
};
struct Batch {
    GLuint buffer;
    int size;
    std::string material;
};
} // namespace

struct Viewport::Storage {
    std::unique_ptr<Images> images;
    std::unique_ptr<QOpenGLShaderProgram> shader;
    GLuint vao = 0;
    std::map<std::string, GLuint> colors;
    std::map<std::string, QVector2D> sizes;
    std::map<std::string, surfaces::Mesh> props;
    std::vector<std::pair<const surfaces::Mesh *, std::vector<Placement>>> objects;
    std::vector<std::vector<Batch>> batches;
    bool reported = false;
};
Viewport::Viewport() : data(std::make_unique<Storage>()) {
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    setFormat(fmt);
    setMinimumSize(160, 130);
    setFocusPolicy(Qt::StrongFocus);
}
Viewport::~Viewport() {
    if (context())
        disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Viewport::release);
    release();
}
void Viewport::release() {
    if (!data || !context() || !data->vao)
        return;
    makeCurrent();
    for (auto &list : data->batches)
        for (auto &b : list)
            glDeleteBuffers(1, &b.buffer);
    for (auto &[_, id] : data->colors)
        glDeleteTextures(1, &id);
    glDeleteVertexArrays(1, &data->vao);
    data->vao = 0;
    data->shader.reset();
    data->colors.clear();
    data->batches.clear();
    doneCurrent();
}
void Viewport::initializeGL() {
    if (!initializeOpenGLFunctions())
        return;
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Viewport::release,
            Qt::DirectConnection);
    glGenVertexArrays(1, &data->vao);
    auto program = std::make_unique<QOpenGLShaderProgram>();
    if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, R"(#version 330 core
layout(location=0) in vec3 p;
layout(location=1) in vec2 uv;
uniform mat4 vp, model;
layout(location=2) in vec2 texels;
uniform vec2 dimensions;
out vec3 pos;
out vec2 tex;
void main(){pos=(model*vec4(p,1)).xyz;tex=uv+texels/max(dimensions,vec2(1.));gl_Position=vp*vec4(pos,1);}
)") || !program->addShaderFromSourceCode(QOpenGLShader::Fragment, R"(#version 330 core
in vec3 pos;
in vec2 tex;
uniform sampler2D diffuse;
uniform int textured,selected,id;
out vec4 color;
void main(){
 vec4 albedo=textured==1?texture(diffuse,tex):vec4(.67,.7,.73,1);
 if(albedo.a<.35)discard;
 if(id>0){color=vec4(id&255,(id>>8)&255,(id>>16)&255,255)/255.;return;}
 vec3 n=normalize(cross(dFdx(pos),dFdy(pos)));
 float light=.55+.55*max(dot(n,normalize(vec3(.35,-.6,.75))),0.);
 color=vec4(mix(albedo.rgb*light,vec3(1,.58,.12),selected==1?.42:0.),1);
}
)") || !program->link())
        return;
    data->shader = std::move(program);
    dirty = true;
}
void Viewport::scene(const fs::path &root, const std::map<int, surfaces::Mesh> &world,
                     const std::vector<prefabs::Draw> &draws, bool prefabs, bool reset) {
    data->objects.clear();
    if (!data->images || data->images->root != root) {
        if (data->vao) {
            makeCurrent();
            for (auto &[_, id] : data->colors)
                glDeleteTextures(1, &id);
            doneCurrent();
        }
        data->colors.clear();
        data->props.clear();
        data->images = std::make_unique<Images>(root);
    }
    // Preserve file order for depth ties even when Undo reallocates the meshes.
    for (auto &[id, mesh] : world)
        data->objects.emplace_back(&mesh, std::vector<Placement>{{{}, id, false}});
    std::map<const surfaces::Mesh *, size_t> groups;
    size_t props = 0, missing = 0;
    for (auto &d : draws) {
        if (d.nested && !prefabs)
            continue;
        auto &t = d.transform;
        auto mesh = d.geometry;
        if (!mesh) {
            auto [it, added] = data->props.try_emplace(t.path);
            if (added) {
                try {
                    it->second = surfaces::model(root / "raw", t.path);
                } catch (const std::exception &) { /* Keep the 2D entity marker. */
                }
            }
            if (it->second.empty()) {
                ++missing;
                continue;
            }
            mesh = &it->second;
            ++props;
        }
        auto &a = t.pose.axis;
        auto &o = t.pose.origin;
        QMatrix4x4 m(a[0], a[3], a[6], o[0], a[1], a[4], a[7], o[1], a[2], a[5], a[8], o[2], 0, 0, 0,
                     1);
        m.scale(t.scale);
        auto [it, added] = groups.emplace(mesh, data->objects.size());
        if (added)
            data->objects.emplace_back(mesh, std::vector<Placement>{});
        data->objects[it->second].second.push_back({m, d.owner, !d.geometry});
    }
    if (reset) {
        QVector3D lo(1e20, 1e20, 1e20), hi = -lo;
        for (auto &[mesh, instances] : data->objects)
            for (auto &[name, verts] : *mesh) {
                if (hidden(name) || verts.empty())
                    continue;
                QVector3D a(1e20, 1e20, 1e20), b = -a;
                for (auto &v : verts)
                    for (int i = 0; i < 3; i++) {
                        a[i] = std::min(a[i], v.point[i]);
                        b[i] = std::max(b[i], v.point[i]);
                    }
                for (auto &o : instances)
                    for (int k = 0; k < 8; ++k) {
                        auto p = o.model.map(QVector3D(k & 1 ? a.x() : b.x(), k & 2 ? a.y() : b.y(),
                                                       k & 4 ? a.z() : b.z()));
                        for (int i = 0; i < 3; i++) {
                            lo[i] = std::min(lo[i], p[i]);
                            hi[i] = std::max(hi[i], p[i]);
                        }
                    }
            }
        home = (hi + lo) * .5f;
        radius = hi.x() >= lo.x() ? std::max(32.f, (hi - lo).length() * .5f) : 500;
        fit();
    }
    std::fprintf(stderr, "3D: %zu rigid models, %zu unresolved model references\n", props, missing);
    dirty = true;
    data->reported = false;
    update();
}
void Viewport::fit() {
    target = home;
    distance = radius * 1.22f;
    pitch = .68f;
    yaw = .7f;
    update();
}
void Viewport::paintGL() {
    if (!data->shader)
        return;
    auto &shader = *data->shader;
    glBindVertexArray(data->vao);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_DITHER);
    // Clones can share planes with their originals. Give selected faces the
    // same small depth bias in both the picking and the visible pass.
    glPolygonOffset(0.f, -4.f);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    if (dirty) {
        for (auto &batches : data->batches)
            for (auto &b : batches)
                glDeleteBuffers(1, &b.buffer);
        data->batches.clear();
        for (auto &[mesh, instances] : data->objects) {
            auto &batches = data->batches.emplace_back();
            for (auto &[material, verts] : *mesh) {
                if (verts.empty() || hidden(material))
                    continue;
                GLuint vbo;
                glGenBuffers(1, &vbo);
                glBindBuffer(GL_ARRAY_BUFFER, vbo);
                glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(surfaces::Vertex), verts.data(),
                             GL_STATIC_DRAW);
                batches.push_back({vbo, int(verts.size()), material});
            }
        }
        dirty = false;
    }
    QMatrix4x4 vp;
    vp.perspective(56.f, float(width()) / std::max(height(), 1), std::max(.5f, distance * .0005f),
                   distance + radius * 6 + 10000);
    QVector3D dir(std::sin(yaw) * std::cos(pitch), -std::cos(yaw) * std::cos(pitch), std::sin(pitch));
    vp.lookAt(target + dir * distance, target, {0, 0, 1});
    shader.bind();
    shader.setUniformValue("vp", vp);
    shader.setUniformValue("diffuse", 0);
    glActiveTexture(GL_TEXTURE0);
    int budget = 24;
    bool pending = false;
    auto draw = [&](bool picking) {
        if (picking)
            glClearColor(0, 0, 0, 1);
        else
            glClearColor(.13, .175, .22, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        for (size_t i = 0; i < data->batches.size(); ++i) {
            auto &batches = data->batches[i];
            auto &instances = data->objects[i].second;
            if (!models && instances.front().prop)
                continue;
            for (auto &batch : batches) {
                auto &colors = data->colors;
                if (textures && !colors.contains(batch.material)) {
                    if (budget <= 0)
                        pending = true;
                    else {
                        --budget;
                        auto &id = colors[batch.material];
                        try {
                            auto tex = data->images->load(batch.material);
                            if (!tex.volume && !tex.cubemap && !tex.mip_levels.empty()) {
                                data->sizes[batch.material] = QVector2D(tex.width, tex.height);
                                auto mip = tex.mip_levels.begin();
                                while ((mip->width > 512 || mip->height > 512) &&
                                       std::next(mip) != tex.mip_levels.end())
                                    ++mip;
                                glGenTextures(1, &id);
                                glBindTexture(GL_TEXTURE_2D, id);
                                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, mip->width, mip->height, 0,
                                             GL_BGRA, GL_UNSIGNED_BYTE, mip->pixels.data());
                                glGenerateMipmap(GL_TEXTURE_2D);
                                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                                                GL_LINEAR_MIPMAP_LINEAR);
                            }
                        } catch (const std::exception &) {
                        }
                    }
                }
                GLuint id =
                    textures && colors.contains(batch.material) ? colors.at(batch.material) : 0;
                glBindTexture(GL_TEXTURE_2D, id);
                shader.setUniformValue("textured", int(id != 0));
                shader.setUniformValue("dimensions", data->sizes[batch.material]);
                glBindBuffer(GL_ARRAY_BUFFER, batch.buffer);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(surfaces::Vertex), nullptr);
                glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(surfaces::Vertex),
                                      reinterpret_cast<void *>(offsetof(surfaces::Vertex, uv)));
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(surfaces::Vertex),
                                      reinterpret_cast<void *>(offsetof(surfaces::Vertex, texels)));
                for (auto &obj : instances) {
                    shader.setUniformValue("model", obj.model);
                    const bool active = highlighted && highlighted(obj.owner);
                    shader.setUniformValue("selected", int(active));
                    shader.setUniformValue("id", picking ? obj.owner + 1 : 0);
                    if (active)
                        glEnable(GL_POLYGON_OFFSET_FILL);
                    glDrawArrays(GL_TRIANGLES, 0, batch.size);
                    if (active)
                        glDisable(GL_POLYGON_OFFSET_FILL);
                }
            }
        }
    };
    if (pick.x() >= 0) {
        draw(true);
        unsigned char pixel[4]{};
        int x = pick.x() * devicePixelRatioF(), y = (height() - pick.y() - 1) * devicePixelRatioF();
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        int id = pixel[0] + 256 * pixel[1] + 65536 * pixel[2];
        if (select)
            select(id - 1, togglePick);
        pick = {-1, -1};
    }
    draw(false);
    shader.release();
    glBindVertexArray(0);
    if (pending)
        QTimer::singleShot(1, this, [this] { update(); });
    else if (!data->reported && !data->batches.empty() && textures) {
        size_t loaded = 0;
        for (auto &[_, id] : data->colors)
            if (id)
                ++loaded;
        std::fprintf(stderr, "3D: %zu/%zu color maps loaded, GL error %x\n", loaded,
                     data->colors.size(), glGetError());
        data->reported = true;
    }
}
void Viewport::mousePressEvent(QMouseEvent *e) {
    setFocus();
    last = e->pos();
    if (e->button() == Qt::LeftButton) {
        togglePick = e->modifiers().testFlag(Qt::ShiftModifier);
        pick = last;
        update();
    }
}
void Viewport::mouseMoveEvent(QMouseEvent *e) {
    auto d = e->pos() - last;
    last = e->pos();
    if (e->buttons() & Qt::RightButton) {
        yaw -= d.x() * .008f;
        pitch = std::clamp(pitch + d.y() * .008f, -1.54f, 1.54f);
    } else if (e->buttons() & Qt::MiddleButton) {
        QVector3D right(std::cos(yaw), std::sin(yaw), 0);
        QVector3D up(-std::sin(yaw) * std::sin(pitch), std::cos(yaw) * std::sin(pitch),
                     std::cos(pitch));
        target += (up * d.y() - right * d.x()) * distance / height();
    }
    update();
}
void Viewport::wheelEvent(QWheelEvent *e) {
    distance = std::clamp(distance * std::pow(1.2f, -e->angleDelta().y() / 120.f), 2.f, 1000000.f);
    update();
}

void Viewport::keyPressEvent(QKeyEvent *event) {
    QVector3D right(std::cos(yaw), std::sin(yaw), 0);
    QVector3D forward(-std::sin(yaw), std::cos(yaw), 0);
    float step = std::clamp(distance * .025f, 2.f, 160.f);
    if (event->modifiers() & Qt::ShiftModifier)
        step *= 4;
    switch (event->key()) {
    case Qt::Key_W:
        target += step * forward;
        break;
    case Qt::Key_S:
        target -= step * forward;
        break;
    case Qt::Key_A:
        target -= step * right;
        break;
    case Qt::Key_D:
        target += step * right;
        break;
    case Qt::Key_Q:
        target.setZ(target.z() - step);
        break;
    case Qt::Key_E:
        target.setZ(target.z() + step);
        break;
    default:
        QOpenGLWidget::keyPressEvent(event);
        return;
    }
    update();
}
