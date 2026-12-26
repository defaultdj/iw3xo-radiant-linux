#include "iw3xo/brushes.hpp"
#include "iw3xo/entities.hpp"
#include "iw3xo/geometry_edit.hpp"
#include "iw3xo/prefabs.hpp"
#include "iw3xo/text.hpp"
#include "materials.hpp"
#include "viewport.hpp"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QSet>
#include <QStackedWidget>
#include <cstdio>
#include <span>

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QTableWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <cmath>
#include <memory>
#include <sstream>

namespace {
using namespace iw3xo;
using geometry_edit::Action;
using math::Vec3;
using prefabs::Line;
struct Marker {
    Vec3 point;
    int owner;
};
struct Scene {
    std::vector<Line> lines;
    std::map<int, surfaces::Mesh> world;
    std::vector<prefabs::Draw> draws;
    std::vector<Marker> markers;
    int entityCount = 0;
    // Entity IDs identify whole instances. Local brush IDs start after the entities.
    QSet<int> selected;
    std::vector<brushes::Brush> blocks;
    int brush() const {
        if (selected.size() != 1 || *selected.begin() < entityCount)
            return -1;
        return *selected.begin() - entityCount;
    }
    bool editableBrushes() const {
        return !selected.empty() && std::all_of(selected.begin(), selected.end(), [&](int id) {
            const int i = id - entityCount;
            return i >= 0 && i < int(blocks.size()) && blocks[i].kind == "legacy";
        });
    }
    bool highlighted(int id) const {
        if (id <= 0)
            return false;
        if (selected.contains(id))
            return true;
        if (id < entityCount)
            return false;
        const int owner = blocks.at(id - entityCount).entity_index;
        return owner > 0 && selected.contains(owner);
    }
    void geometry(std::vector<brushes::Brush> parsed, int count) {
        entityCount = count;
        blocks = std::move(parsed);
        lines.clear();
        world.clear();
        skipped = 0;
        for (int i = 0; i < int(blocks.size()); i++) {
            auto &block = blocks[i];
            auto edges = brushes::edges(block);
            surfaces::append(world[count + i], block, edges);
            if (edges.empty())
                ++skipped;
            for (auto &edge : edges)
                lines.push_back({edge, count + i, !block.mesh_rows.empty()});
        }
        baseLines = lines.size();
    }
    bool showMarkers = true;
    bool showPrefabs = true;
    std::unique_ptr<prefabs::Library> library;
    std::size_t baseLines = 0, skipped = 0, prefabSkipped = 0, instances = 0, missing = 0;

    std::span<const Line> visible() const {
        return {lines.data(), showPrefabs ? lines.size() : baseLines};
    }
    void expand(const entities::Document &doc) {
        if (!library)
            return;
        auto preview = library->expand(doc);
        draws = std::move(preview.draws);
        lines.resize(baseLines);
        lines.insert(lines.end(), preview.lines.begin(), preview.lines.end());
        instances = preview.instances;
        missing = preview.missing;
        prefabSkipped = preview.skipped;
    }

    void updateMarkers(const entities::Document &doc) {
        markers.clear();
        int index = 0;
        for (const auto &entity : doc.entities) {
            const auto origin = entities::property(entity, "origin");
            Vec3 v{};
            if (!origin.empty() && (std::istringstream(origin) >> v[0] >> v[1] >> v[2]) &&
                std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]))
                markers.push_back({v, index});
            ++index;
        }
    }
};

class View : public QWidget {
    const Scene &scene;
    QPointF pan, last;
    double zoom = 1;
    double yaw = .7, pitch = .6;
    int mode;
    bool fitted = false;
    enum class Drag { None, Draw, Move, Click };
    int pressed = -1;
    Drag drag = Drag::None;
    QPointF start;
    Vec3 snapped(QPointF p) const {
        Vec3 v{};
        v[mode == 2 ? 1 : 0] = float(std::round(p.x() / zoom / grid) * grid);
        v[mode == 0 ? 1 : 2] = float(std::round(-p.y() / zoom / grid) * grid);
        return v;
    }
    Vec3 anchor() const { return snapped(start - center() - pan); }
    Vec3 cursorPoint() const { return snapped(last - center() - pan); }
    Vec3 delta() const { return snapped(last - start); }

    QPointF project(const Vec3 &v) const {
        if (mode == 0)
            return {v[0], -v[1]};
        if (mode == 1)
            return {v[0], -v[2]};
        if (mode == 2)
            return {v[1], -v[2]};
        return {v[0] * cos(yaw) - v[1] * sin(yaw),
                -(v[0] * sin(yaw) + v[1] * cos(yaw)) * sin(pitch) - v[2] * cos(pitch)};
    }
    QPointF center() const { return QPointF(width() / 2., height() / 2.); }
    QPointF screen(const Vec3 &v) const { return center() + pan + zoom * project(v); }

  public:
    std::function<void(int, bool)> select;
    std::function<void(Vec3, Vec3)> create;
    std::function<void(Vec3)> moveBrush;
    double grid = 8, depth = 0, thickness = 64;
    bool drawing = false;
    void cancel() {
        pressed = -1;
        drag = Drag::None;
        update();
    }
    View(const Scene &data, int projection) : scene(data), mode(projection) {
        setMinimumSize(160, 130);
        setFocusPolicy(Qt::StrongFocus);
    }
    void setMode(int projection) {
        cancel();
        mode = projection;
        fit();
    }
    void fit() {
        QPointF lo, hi;
        bool first = true;
        auto include = [&](Vec3 v) {
            const auto p = project(v);
            if (first) {
                lo = hi = p;
                first = false;
            }
            lo = {std::min(lo.x(), p.x()), std::min(lo.y(), p.y())};
            hi = {std::max(hi.x(), p.x()), std::max(hi.y(), p.y())};
        };
        for (auto &l : scene.visible()) {
            include(l.edge[0]);
            include(l.edge[1]);
        }
        for (auto &m : scene.markers)
            include(m.point);
        zoom = .9 * std::min(width() / std::max(64., hi.x() - lo.x()),
                             height() / std::max(64., hi.y() - lo.y()));
        pan = -(lo + hi) * (.5 * zoom);
        fitted = true;
        update();
    }
    void resizeEvent(QResizeEvent *) override {
        if (fitted)
            fit();
    }
    void wheelEvent(QWheelEvent *event) override {
        if (drag != Drag::None)
            return;
        const auto focus = event->position() - center();
        double next = std::clamp(zoom * std::pow(1.2, event->angleDelta().y() / 120.), 1e-8, 256.);
        pan = focus + (pan - focus) * (next / zoom);
        zoom = next;
        update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        last = event->position();
        if (event->button() != Qt::LeftButton)
            return;
        setFocus();
        start = last;
        if (mode != 3 && drawing) {
            drag = Drag::Draw;
            update();
            return;
        }
        double best = 10;
        int hit = -1;
        for (auto &m : scene.markers) {
            if (!scene.showMarkers && !scene.highlighted(m.owner))
                continue;
            auto d = QLineF(screen(m.point), last).length();
            if (d < best) {
                best = d;
                hit = m.owner;
            }
        }
        if (hit < 0)
            for (auto &l : scene.visible()) {
                const auto a = screen(l.edge[0]), b = screen(l.edge[1]), delta = b - a;
                auto t = std::clamp(QPointF::dotProduct(last - a, delta) /
                                        std::max(1e-12, QPointF::dotProduct(delta, delta)),
                                    0., 1.);
                auto d = QLineF(a + t * delta, last).length();
                if (d < best) {
                    best = d;
                    hit = l.owner;
                }
            }
        const bool toggle = event->modifiers().testFlag(Qt::ShiftModifier);
        if (!toggle && mode != 3 && scene.selected.size() > 1 && scene.selected.contains(hit)) {
            // A click narrows the selection only once we know it wasn't a group drag.
            pressed = hit;
            drag = scene.editableBrushes() ? Drag::Move : Drag::Click;
            return;
        }
        select(hit, toggle);
        if (!toggle && mode != 3 && scene.editableBrushes())
            drag = Drag::Move;
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton || drag == Drag::None)
            return;
        last = event->position();
        auto action = drag;
        const int hit = pressed;
        cancel();
        if (action == Drag::Move || action == Drag::Click) {
            if (delta() == Vec3{} && hit >= 0)
                select(hit, false);
            else if (action == Drag::Move && delta() != Vec3{})
                moveBrush(delta());
            return;
        }
        auto a = anchor(), b = cursorPoint();
        auto missing = 2 - mode;
        for (int k = 0; k < 3; k++) {
            if (k == missing) {
                a[k] = depth;
                b[k] = depth + thickness;
            } else if (a[k] == b[k])
                return;
            else if (a[k] > b[k])
                std::swap(a[k], b[k]);
        }
        create(a, b);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        auto delta = event->position() - last;
        last = event->position();
        if (drag != Drag::None) {
            update();
            return;
        }
        if (mode == 3 && (event->buttons() & Qt::RightButton)) {
            yaw += delta.x() * .01;
            pitch = std::clamp(pitch + delta.y() * .01, -1.57, 1.57);
        } else if (event->buttons() & (Qt::MiddleButton | Qt::RightButton))
            pan += delta;
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#171d24"));
        if (mode != 3) {
            double step = std::max(grid, std::exp2(std::ceil(std::log2(12 / zoom)))) * zoom;
            QPointF zero = center() + pan;
            p.setPen(QColor("#283441"));
            for (double x = fmod(zero.x(), step); x < width(); x += step)
                p.drawLine(QLineF(x, 0, x, height()));
            for (double y = fmod(zero.y(), step); y < height(); y += step)
                p.drawLine(QLineF(0, y, width(), y));
            p.setPen(QColor("#465666"));
            p.drawLine(QLineF(0, zero.y(), width(), zero.y()));
            p.drawLine(QLineF(zero.x(), 0, zero.x(), height()));
        }
        const QColor solid("#a3c4da"), mesh("#61b89d"), active("#ffb550");
        for (auto &l : scene.visible()) {
            const bool highlight = scene.highlighted(l.owner);
            p.setPen(highlight ? active : l.mesh ? mesh : solid);
            auto shift = highlight && drag == Drag::Move ? zoom * project(delta()) : QPointF{};
            p.drawLine(screen(l.edge[0]) + shift, screen(l.edge[1]) + shift);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#df8dac"));
        if (scene.showMarkers) {
            const double radius = std::clamp(zoom * 8, 0.85, 3.0);
            for (auto &m : scene.markers)
                p.drawEllipse(screen(m.point), radius, radius);
        }
        p.setBrush(active);
        for (auto &m : scene.markers)
            if (scene.highlighted(m.owner))
                p.drawEllipse(screen(m.point), 6, 6);
        if (drag == Drag::Draw) {
            auto rect = QRectF(screen(anchor()), screen(cursorPoint())).normalized();
            p.setPen(active);
            p.setBrush(QColor(255, 181, 80, 56));
            p.drawRect(rect);
            p.drawText(rect.topLeft() - QPointF(0, 5),
                       QString("%1 × %2").arg(rect.width() / zoom).arg(rect.height() / zoom));
        }
        static const char *names[] = {"XY   TOP", "XZ   FRONT", "YZ   SIDE", "3D   ORBIT"};
        p.fillRect(8, 8, 102, 24, QColor("#273748"));
        p.setPen(Qt::white);
        p.drawText(16, 25, names[mode]);
    }
};

class Editor : public QMainWindow {
    Scene scene;
    Viewport *gpu = nullptr;
    QString gameRoot() const {
        auto root = qEnvironmentVariable("COD4_ROOT", QSettings().value("gameRoot").toString());
        auto dir = QFileInfo(path).absoluteDir();
        do {
            if (dir.dirName() == "map_source") {
                dir.cdUp();
                root = dir.absolutePath();
                break;
            }
        } while (dir.cdUp());
        return root;
    }
    void browse() {
        auto root = gameRoot();
        if (!QDir(root + "/raw/materials").exists()) {
            root = QFileDialog::getExistingDirectory(this, "CoD4 directory containing raw/materials",
                                                     root);
            if (root.isEmpty())
                return;
            if (!QDir(root + "/raw/materials").exists()) {
                QMessageBox::warning(this, "Materials", "No raw/materials directory here.");
                return;
            }
            QSettings().setValue("gameRoot", root);
            sync3D();
        }
        auto choice = materials::choose(this, root, material->text());
        if (!choice.isEmpty())
            material->setText(choice);
    }
    void sync3D(bool reset = false) {
        if (!gpu)
            return;
        auto root = gameRoot();
        gpu->scene(root.isEmpty() ? std::filesystem::path("/nonexistent")
                                  : std::filesystem::path(root.toStdString()),
                   scene.world, scene.draws, scene.showPrefabs, reset);
    }
    View *plan = new View(scene, 0), *orbit = new View(scene, 3);
    QListWidget *list = new QListWidget;
    QTableWidget *table = new QTableWidget(0, 2);
    QLineEdit *key = new QLineEdit, *value = new QLineEdit, *filter = new QLineEdit;
    QString path;
    std::string source, saved;
    entities::Document doc;
    struct Edit {
        size_t start;
        std::string before, after;
        int row;
        QSet<int> beforeSelection, afterSelection;
        bool geometry;
    };
    std::vector<Edit> history;
    size_t cursor = 0;
    QAction *undo, *redo, *draw, *clone, *remove, *resizeBrush, *paint;
    QLineEdit *material = new QLineEdit("ch_tile_floor05");
    QLabel *dimensions = new QLabel;
    bool editable() const {
        const int index = scene.brush();
        return index >= 0 && index < int(scene.blocks.size()) && scene.blocks[index].kind == "legacy";
    }

    void stats() {
        statusBar()->showMessage(
            QString("%1 entities   /   %2 prefabs (%3 unresolved)   /   %4 edges   /   %5 skipped    "
                    "•    Wheel zoom    MMB pan    RMB orbit")
                .arg(doc.entities.size())
                .arg(scene.instances)
                .arg(scene.missing)
                .arg(scene.visible().size())
                .arg(scene.skipped + (scene.showPrefabs ? scene.prefabSkipped : 0)));
    }
    void refresh() {
        const bool groupEditable = scene.editableBrushes();
        clone->setEnabled(groupEditable);
        remove->setEnabled(groupEditable);
        for (auto action : {resizeBrush, paint})
            action->setEnabled(editable());
        draw->setEnabled(!doc.entities.empty());
        dimensions->setText(scene.selected.size() > 1
                                ? QString("%1 selected").arg(scene.selected.size())
                                : QString{});
        if (editable()) {
            auto bounds = brushes::bounds(scene.blocks[scene.brush()]);
            if (bounds.valid)
                dimensions->setText(QString("Brush %1    %2 × %3 × %4")
                                        .arg(scene.brush())
                                        .arg(bounds.maximum[0] - bounds.minimum[0])
                                        .arg(bounds.maximum[1] - bounds.minimum[1])
                                        .arg(bounds.maximum[2] - bounds.minimum[2]));
        }
        undo->setEnabled(cursor > 0);
        redo->setEnabled(cursor < history.size());
        setWindowTitle((path.isEmpty()
                            ? (source.empty() ? QString("No map") : QString("Untitled.map"))
                            : QFileInfo(path).fileName()) +
                       (source == saved ? "" : " *") + "   —   iw3xo Radiant   /   Linux");
        plan->update();
        orbit->update();
        if (gpu) {
            gpu->update();
        }
    }
    void inspect(QSet<int> ids) {
        plan->cancel();
        scene.selected = std::move(ids);
        const int id = scene.selected.size() == 1 ? *scene.selected.begin() : -1;
        const int brush = scene.brush();
        const int row = brush < 0 ? id : int(scene.blocks.at(brush).entity_index);
        const QSignalBlocker blocker(list);
        list->setCurrentRow(row);
        table->setRowCount(0);
        key->clear();
        value->clear();
        if (row >= 0)
            for (auto &prop : doc.entities.at(row).properties) {
                int n = table->rowCount();
                table->insertRow(n);
                table->setItem(n, 0, new QTableWidgetItem(QString::fromStdString(prop.key)));
                table->setItem(n, 1, new QTableWidgetItem(QString::fromStdString(prop.value)));
            }
        if (editable() && !scene.blocks[brush].planes.empty())
            material->setText(QString::fromStdString(scene.blocks[brush].planes.front().material));
        refresh();
    }
    QString label(int i) const {
        auto &e = doc.entities[i];
        return QString("%1   %2   %3")
            .arg(i)
            .arg(QString::fromStdString(entities::property(e, "classname")),
                 QString::fromStdString(entities::property(e, "model")));
    }
    void replace(std::string next, int row, QSet<int> selection, bool geometry) {
        auto parsed = entities::parse(next);
        auto blocks = brushes::parse(next);
        if (parsed.entities.size() != doc.entities.size())
            throw std::runtime_error("Unexpected entity count");
        if (geometry)
            scene.geometry(std::move(blocks), parsed.entities.size());
        else
            scene.blocks = std::move(blocks); // property changes shift source offsets
        if (geometry || !entities::property(doc.entities.at(row), "model").empty() ||
            !entities::property(parsed.entities.at(row), "model").empty()) {
            scene.expand(parsed);
            sync3D(scene.baseLines == 12 && doc.entities[row].brush_count == 0);
        }
        source = std::move(next);
        doc = std::move(parsed);
        scene.updateMarkers(doc);
        stats();
        list->item(row)->setText(label(row));
        filter->clear();
        inspect(std::move(selection));
    }
    void commit(std::string next, int row, QSet<int> selection, bool geometry) {
        if (next == source)
            return;
        size_t begin = 0, end = 0, limit = std::min(source.size(), next.size());
        while (begin < limit && source[begin] == next[begin])
            ++begin;
        while (end < limit - begin && source[source.size() - 1 - end] == next[next.size() - 1 - end])
            ++end;
        Edit edit{begin,
                  source.substr(begin, source.size() - begin - end),
                  next.substr(begin, next.size() - begin - end),
                  row,
                  scene.selected,
                  selection,
                  geometry};
        replace(std::move(next), row, std::move(selection), geometry);
        history.resize(cursor);
        history.push_back(std::move(edit));
        ++cursor;
        refresh();
    }
    void apply() {
        auto row = list->currentRow();
        if (row < 0 || key->text().isEmpty())
            return;
        try {
            commit(entities::set_property(source, doc, row, key->text().toStdString(),
                                          value->text().toStdString()),
                   row, scene.selected, false);
        } catch (const std::exception &e) {
            QMessageBox::warning(this, "Edit failed", e.what());
        }
    }
    void editBrush(Action action, Vec3 first = {}, Vec3 second = {}) {
        std::vector<int> indices;
        if (action != Action::Box) {
            if (!scene.editableBrushes() ||
                ((action == Action::Material || action == Action::Resize) && !editable()))
                return;
            for (int id : scene.selected)
                indices.push_back(id - scene.entityCount);
        }
        try {
            auto edit = geometry_edit::apply(
                source, doc, scene.blocks,
                {action, std::move(indices), first, second, material->text().trimmed().toStdString()});
            QSet<int> selection;
            for (int index : edit.selection)
                selection.insert(scene.entityCount + index);
            commit(std::move(edit.source), edit.owner, std::move(selection), true);
            if (action == Action::Box)
                draw->setChecked(false);
        } catch (const std::exception &e) {
            QMessageBox::warning(this, "Brush edit failed", e.what());
        }
    }
    void boundsDialog() {
        if (!editable())
            return;
        auto b = brushes::bounds(scene.blocks.at(scene.brush()));
        if (!b.valid)
            return;
        QDialog dialog(this);
        dialog.setWindowTitle("Brush bounds");
        QFormLayout layout(&dialog);
        QDoubleSpinBox *fields[6];
        for (int i = 0; i < 6; i++) {
            auto input = fields[i] = new QDoubleSpinBox;
            input->setRange(-1000000, 1000000);
            input->setDecimals(6);
            input->setSingleStep(plan->grid);
            input->setValue((i < 3 ? b.minimum : b.maximum)[i % 3]);
            layout.addRow(QString(i < 3 ? "Min %1" : "Max %1").arg("XYZ"[i % 3]), input);
        }
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout.addWidget(buttons);
        if (dialog.exec() != QDialog::Accepted)
            return;
        Vec3 lo, hi;
        for (int k = 0; k < 3; k++) {
            lo[k] = fields[k]->value();
            hi[k] = fields[k + 3]->value();
        }
        if (lo != b.minimum || hi != b.maximum)
            editBrush(Action::Resize, lo, hi);
    }
    void replay(bool forward) {
        auto &e = history.at(forward ? cursor : cursor - 1);
        auto next = source;
        next.replace(e.start, (forward ? e.before : e.after).size(), forward ? e.after : e.before);
        replace(std::move(next), e.row, forward ? e.afterSelection : e.beforeSelection,
                e.geometry);
        if (forward)
            ++cursor;
        else
            --cursor;
        refresh();
    }
    bool save(bool copy) {
        if (source.empty())
            return false;
        copy = copy || path.isEmpty();
        QString dest = path;
        if (copy) {
            QFileDialog dialog(this, "Save map as",
                               path.isEmpty() ? QSettings().value("maps").toString() : path,
                               "Maps (*.map)");
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setDefaultSuffix("map");
            if (dialog.exec() != QDialog::Accepted)
                return false;
            dest = dialog.selectedFiles().value(0);
        }
        if (dest.isEmpty())
            return false;
        try {
            if (dest == path && text::read_file(path.toStdString()) != saved)
                throw std::runtime_error(
                    "Map changed on disk. Use Save As to choose a different file.");
            text::write_file_atomic(dest.toStdString(), source);
            saved = source;
            if (path != dest) {
                scene.library = std::make_unique<prefabs::Library>(dest.toStdString());
                scene.expand(doc);
            }
            path = dest;
            sync3D();
            refresh();
            statusBar()->showMessage("Saved " + path);
            return true;
        } catch (const std::exception &e) {
            QMessageBox::warning(this, "Save failed", e.what());
            return false;
        }
    }
    bool leave() {
        if (source == saved)
            return true;
        auto choice = QMessageBox::question(
            this, "Unsaved map", "Save changes to " + path + "?",
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
        return choice == QMessageBox::Discard || (choice == QMessageBox::Save && save(false));
    }
    void closeEvent(QCloseEvent *e) override {
        if (!leave())
            e->ignore();
    }
    void open() {
        QString root = qEnvironmentVariable("COD4_ROOT");
        auto dir = path.isEmpty()
                       ? QSettings()
                             .value("maps", root.isEmpty() ? QDir::homePath() : root + "/map_source")
                             .toString()
                       : QFileInfo(path).absolutePath();
        auto file = QFileDialog::getOpenFileName(this, "Open map", dir, "Maps (*.map)");
        if (!file.isEmpty() && leave())
            load(file);
    }

  public:
    void load(const QString &file) {
        try {
            auto bytes =
                file.isEmpty()
                    ? std::string("iwmap 4\r\n\"000_Global\" flags active\r\n\"The Map\" flags\r\n// "
                                  "entity 0\r\n{\r\n\"classname\" \"worldspawn\"\r\n}\r\n")
                    : text::read_file(file.toStdString());
            auto parsed = entities::parse(bytes, file.toStdString());
            if (!entities::looks_like_map(parsed) || parsed.entities.empty())
                throw std::runtime_error("Expected a map with entities");
            Scene next;
            next.geometry(brushes::parse(bytes, file.toStdString()), parsed.entities.size());
            if (!file.isEmpty())
                next.library = std::make_unique<prefabs::Library>(file.toStdString());
            next.expand(parsed);
            next.showPrefabs = scene.showPrefabs;
            next.updateMarkers(parsed);
            next.showMarkers = scene.showMarkers;
            scene = std::move(next);
            doc = std::move(parsed);
            saved = source = std::move(bytes);
            path = file;
            if (!file.isEmpty() && QDir(gameRoot() + "/raw/materials").exists())
                QSettings().setValue("gameRoot", gameRoot());
            sync3D(true);
            if (!file.isEmpty())
                QSettings().setValue("maps", QFileInfo(path).absolutePath());
            plan->cancel();
            draw->setChecked(file.isEmpty());
            history.clear();
            cursor = 0;
            filter->clear();
            list->clear();
            for (int i = 0; i < int(doc.entities.size()); ++i)
                list->addItem(label(i));
            list->setCurrentRow(0);
            plan->fit();
            orbit->fit();
            if (gpu)
                gpu->fit();
            stats();
            std::fprintf(stderr, "Loaded %s — %s\n", qPrintable(file),
                         qPrintable(statusBar()->currentMessage()));
        } catch (const std::exception &e) {
            qWarning("Map load failed: %s", e.what());
            QMessageBox::warning(this, "Open failed", e.what());
        }
    }
    Editor() {
        resize(1320, 850);
        auto bar = addToolBar("Map");
        bar->setMovable(false);
        bar->addAction("New", QKeySequence::New, this, [this] {
            if (leave())
                load({});
        });
        bar->addAction("Open", QKeySequence::Open, this, [this] { open(); });
        bar->addAction("Save", QKeySequence::Save, this, [this] { save(false); });
        bar->addAction("Save As", QKeySequence::SaveAs, this, [this] { save(true); });
        bar->addSeparator();
        undo = bar->addAction("Undo", QKeySequence::Undo, this, [this] { replay(false); });
        redo = bar->addAction("Redo", QKeySequence::Redo, this, [this] { replay(true); });
        bar->addSeparator();
        bar->addAction("Fit views", QKeySequence("Ctrl+0"), this, [this] {
            plan->fit();
            orbit->fit();
            if (gpu)
                gpu->fit();
        });
        auto mode = new QComboBox;
        mode->addItems({"XY   Top", "XZ   Front", "YZ   Side"});
        bar->addWidget(mode);
        auto prefabToggle = bar->addAction("Prefabs");
        prefabToggle->setCheckable(true);
        prefabToggle->setChecked(true);
        connect(prefabToggle, &QAction::toggled, this, [this](bool enabled) {
            scene.showPrefabs = enabled;
            sync3D();
            stats();
            refresh();
        });
        auto markers = bar->addAction("Entity markers");
        markers->setCheckable(true);
        markers->setChecked(true);
        connect(markers, &QAction::toggled, this, [this](bool enabled) {
            scene.showMarkers = enabled;
            refresh();
        });
        connect(mode, &QComboBox::currentIndexChanged, plan, &View::setMode);
        addToolBarBreak();
        auto tools = addToolBar("Geometry");
        tools->setMovable(false);
        draw = tools->addAction("Draw box", QKeySequence("B"));
        draw->setCheckable(true);
        connect(draw, &QAction::toggled, this, [this](bool enabled) {
            plan->cancel();
            plan->drawing = enabled;
            plan->setCursor(enabled ? Qt::CrossCursor : Qt::ArrowCursor);
        });
        addAction("Deselect", QKeySequence(Qt::Key_Escape), this, [this] {
            plan->cancel();
            draw->setChecked(false);
            filter->clear();
            inspect({});
        });
        plan->setObjectName("plan");
        plan->create = [this](Vec3 a, Vec3 b) { editBrush(Action::Box, a, b); };
        plan->moveBrush = [this](Vec3 delta) { editBrush(Action::Move, delta); };
        tools->addWidget(new QLabel("  Grid "));
        auto grid = new QComboBox;
        for (double n = .5; n <= 512; n *= 2)
            grid->addItem(QString::number(n), n);
        grid->setCurrentIndex(4);
        tools->addWidget(grid);
        auto spin = [&](QString label, double min, double initial) {
            tools->addWidget(new QLabel(label));
            auto input = new QDoubleSpinBox;
            input->setRange(min, 65536);
            input->setValue(initial);
            input->setSingleStep(plan->grid);
            tools->addWidget(input);
            return input;
        };
        auto depth = spin("  Start ", -65536, 0), height = spin("  Depth ", .5, 64);
        connect(depth, &QDoubleSpinBox::valueChanged, this, [this](double n) { plan->depth = n; });
        connect(height, &QDoubleSpinBox::valueChanged, this,
                [this](double n) { plan->thickness = n; });
        connect(grid, &QComboBox::currentIndexChanged, this, [=, this](int i) {
            plan->grid = grid->itemData(i).toDouble();
            depth->setSingleStep(plan->grid);
            height->setSingleStep(plan->grid);
            plan->update();
        });
        tools->addSeparator();
        clone = tools->addAction("Clone", QKeySequence("Ctrl+D"), this, [this] {
            float n = plan->grid;
            editBrush(Action::Clone, {n, n, 0});
        });
        remove = tools->addAction("Delete", QKeySequence(Qt::Key_Delete), this,
                                  [this] { editBrush(Action::Remove); });
        resizeBrush = tools->addAction("Bounds", this, &Editor::boundsDialog);
        tools->addSeparator();
        material->setObjectName("brushMaterial");
        material->setPlaceholderText("Material");
        material->setMaximumWidth(220);
        tools->addWidget(material);
        tools->addAction("Browse", QKeySequence("Ctrl+T"), this, &Editor::browse);
        paint = tools->addAction("Apply material", this, [this] { editBrush(Action::Material); });
        tools->addWidget(dimensions);
        auto split = new QSplitter;
        setCentralWidget(split);
        auto views = new QSplitter(Qt::Vertical);
        auto stack = new QStackedWidget;
        stack->addWidget(orbit);
        if (QApplication::platformName() != "offscreen" &&
            QApplication::platformName() != "minimal") {
            gpu = new Viewport;
            stack->addWidget(gpu);
            auto display = new QComboBox;
            display->addItems({"Wireframe", "Solid", "Textured"});
            bar->addWidget(display);
            connect(display, &QComboBox::currentIndexChanged, this, [=, this](int mode) {
                gpu->textures = mode == 2;
                stack->setCurrentIndex(mode ? 1 : 0);
                gpu->update();
            });
            display->setCurrentIndex(2);
            auto models = bar->addAction("XModels");
            models->setCheckable(true);
            models->setChecked(true);
            connect(models, &QAction::toggled, this, [this](bool enabled) {
                gpu->models = enabled;
                gpu->update();
            });
        }
        views->addWidget(stack);
        views->addWidget(plan);
        views->setSizes({510, 250});
        split->addWidget(views);
        auto side = new QWidget;
        auto layout = new QVBoxLayout(side);
        filter->setPlaceholderText("Filter entities by name or model");
        layout->addWidget(filter);
        layout->addWidget(list, 3);
        table->setHorizontalHeaderLabels({"Key", "Value"});
        table->horizontalHeader()->setStretchLastSection(true);
        table->verticalHeader()->hide();
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        layout->addWidget(table, 2);
        key->setObjectName("propertyKey");
        value->setObjectName("propertyValue");
        key->setPlaceholderText("Property key");
        value->setPlaceholderText("Value");
        layout->addWidget(key);
        layout->addWidget(value);
        auto button = new QPushButton("Apply property");
        layout->addWidget(button);
        split->addWidget(side);
        split->setSizes({950, 370});
        connect(button, &QPushButton::clicked, this, &Editor::apply);
        connect(value, &QLineEdit::returnPressed, this, &Editor::apply);
        connect(table, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
            if (row < 0)
                return;
            key->setText(table->item(row, 0)->text());
            value->setText(table->item(row, 1)->text());
        });
        connect(list, &QListWidget::currentRowChanged, this, [this](int row) {
            inspect(row < 0 ? QSet<int>{} : QSet<int>{row});
        });
        connect(filter, &QLineEdit::textChanged, this, [this](const QString &term) {
            for (int i = 0; i < list->count(); ++i)
                list->item(i)->setHidden(!list->item(i)->text().contains(term, Qt::CaseInsensitive));
            if (list->currentItem() && list->currentItem()->isHidden())
                list->setCurrentRow(-1);
        });
        plan->select = orbit->select = [this](int id, bool toggle) {
            if (id >= scene.entityCount + int(scene.blocks.size()) || (toggle && id < 0))
                return;
            auto ids = toggle ? scene.selected : QSet<int>{};
            if (id >= 0 && !ids.remove(id))
                ids.insert(id);
            filter->clear();
            inspect(std::move(ids));
        };
        if (gpu) {
            gpu->select = plan->select;
            gpu->highlighted = [this](int id) { return scene.highlighted(id); };
        }
        statusBar()->showMessage("Open a CoD4 .map file with Ctrl+O");
        refresh();
    }
};
} // namespace

QMainWindow *create_editor(const QString &file) {
    auto editor = new Editor;
    editor->show();
    if (!file.isEmpty())
        editor->load(file);
    return editor;
}

int run_editor(int argc, char **argv, const char *path) {
    QString file = QString::fromLocal8Bit(path ? path : "");
    QApplication app(argc, argv);
    app.setOrganizationName("iw3xo");
    app.setApplicationName("Radiant");
    std::unique_ptr<QMainWindow> editor(create_editor(file));
    return app.exec();
}
