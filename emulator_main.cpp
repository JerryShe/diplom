#include <QApplication>
#include "EmulatorWindow.h"

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    EmulatorWindow window;
    window.show();
    return app.exec();
}
