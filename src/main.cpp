#include "editor.h"
#include "registration.h"
#include <SDL.h>
#include <iostream>
#include <clocale>

int selfTest(const QStringList &args);
int main(int argc, char **argv) {
    SDL_SetMainReady();
    QApplication app(argc, argv);
    app.setApplicationName("Creator");
    app.setApplicationVersion("0.1.0");
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon(":/icon.png"));
    QFile css(":/style.qss");
    if (css.open(QFile::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(css.readAll()));
    std::setlocale(LC_NUMERIC, "C");
    startMLT();
    int rc = 0;
    try {
        auto args = app.arguments();
        if (args.contains("--self-test"))
            rc = selfTest(args);
        else {
            Editor editor;
            editor.show();
            if (args.size() > 1 && args[1].endsWith(".cutfield", Qt::CaseInsensitive))
                editor.load(args[1]);
            rc = app.exec();
        }
    } catch (const std::exception &err) {
        std::cerr << err.what() << std::endl;
        rc = 1;
    }
    endMLT();
    return rc;
}
