#include "iw3xo/brushes.hpp"
#include "iw3xo/text.hpp"
#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPushButton>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <clocale>
#include <iostream>
#include <memory>

QMainWindow *create_editor(const QString &file);

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    // Exercise the same numeric locale as a Russian desktop when installed.
    std::setlocale(LC_NUMERIC, "ru_RU.UTF-8");
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 1;
    qputenv("XDG_CONFIG_HOME", tmp.path().toLocal8Bit());
    app.setOrganizationName("iw3xo-test");
    QTimer::singleShot(30000, [] { std::abort(); }); // fail on unexpected modal dialogs
    const auto path = (tmp.path() + "/copy.map").toStdString();
    const std::string input = argc > 1
                                  ? iw3xo::text::read_file(argv[1])
                                  : "iwmap 4\r\n{\r\n\"classname\" \"worldspawn\"\r\n{\r\n"
                                    "( +1.5 0 0 )( 1.5 0 1 )( 1.5 1 0 ) mat\r\n"
                                    "( 0 0 0 )( 0 1 0 )( 0 0 1 ) mat\r\n"
                                    "( 0 1 0 )( 1 1 0 )( 0 1 1 ) mat\r\n"
                                    "( 0 0 0 )( 0 0 1 )( 1 0 0 ) mat\r\n"
                                    "( 0 0 1 )( 0 1 1 )( 1 0 1 ) mat\r\n"
                                    "( 0 0 0 )( 1 0 0 )( 0 1 0 ) mat\r\n}\r\n"
                                    "{\r\nmesh\r\n{\r\nstone\r\nlightmap_gray\r\n2 2 16 8\r\n"
                                    "(\r\nv -1007.5 0 0 t 0 0\r\nv .5 1 0 t 0 1\r\n)\r\n"
                                    "(\r\nv 1 0 0 t 1 0\r\nv 1 1 0 t 1 1\r\n)\r\n}\r\n}\r\n}\r\n"
                                    "{\r\n\"classname\" \"light\"\r\n\"origin\" \"1 2 3\"\r\n}\r\n";
    iw3xo::text::write_file_atomic(path, input);
    std::unique_ptr<QMainWindow> window(create_editor(QString::fromStdString(path)));
    app.processEvents();
    std::cout << window->statusBar()->currentMessage().toStdString() << std::endl;
    if (argc == 1 && !window->statusBar()->currentMessage().contains("16 edges"))
        return 4;
    if (argc > 2)
        window->grab().scaledToWidth(760).save(argv[2]);
    auto action = [&](QString text) {
        for (auto a : window->findChildren<QAction *>()) {
            if (a->text() == text && a->isEnabled()) {
                a->trigger();
                return;
            }
        }
        throw std::runtime_error("Missing action " + text.toStdString());
    };
    window->findChild<QListWidget *>()->setCurrentRow(0);
    window->findChild<QLineEdit *>("propertyKey")->setText("editor_test");
    window->findChild<QLineEdit *>("propertyValue")->setText("123");
    window->findChild<QPushButton *>()->click();
    action("Undo");
    action("Save");
    if (iw3xo::text::read_file(path) != input)
        return 2;
    action("Redo");
    action("Save");
    if (iw3xo::text::read_file(path).find("\"editor_test\" \"123\"") == std::string::npos)
        return 3;
    auto before = iw3xo::text::read_file(path);
    auto plan = window->findChild<QWidget *>("plan");
    if (!plan)
        return 5;
    auto drag = [&](QPointF start, QPointF end) {
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        app.sendEvent(plan, &press);
        app.sendEvent(plan, &release);
    };
    auto n = iw3xo::brushes::parse(before).size();
    action("Draw box");
    drag({90, 70}, {280, 160});
    action("Save");
    auto blocks = iw3xo::brushes::parse(iw3xo::text::read_file(path));
    if (blocks.size() != n + 1)
        return 6;
    if (argc == 1) {
        auto original = iw3xo::brushes::bounds(blocks.at(2));
        drag({90, 100}, {155, 100});
        action("Save");
        auto moved = iw3xo::brushes::parse(iw3xo::text::read_file(path));
        auto shifted = iw3xo::brushes::bounds(moved.at(2));
        if (shifted.minimum[0] <= original.minimum[0] || shifted.minimum[1] != original.minimum[1])
            return 11;
        action("Undo");
    }
    window->findChild<QLineEdit *>("brushMaterial")->setText("me_brick_01");
    action("Apply material");
    action("Clone");
    action("Save");
    blocks = iw3xo::brushes::parse(iw3xo::text::read_file(path));
    if (blocks.size() != n + 2)
        return 7;
    action("Delete");
    for (int i = 0; i < 4; i++)
        action("Undo");
    action("Save");
    if (iw3xo::text::read_file(path) != before)
        return 8;
    action("New");
    drag({100, 40}, {330, 180});
    if (!window->windowTitle().contains("*"))
        return 9;
    action("Undo");
    if (window->windowTitle().contains("*"))
        return 10;
    return 0;
}
