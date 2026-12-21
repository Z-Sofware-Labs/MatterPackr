#include <QApplication>
#include <QStyleFactory>
#include <QIcon>
#include <QFile>
#include <QFileInfo>
#include <clocale>
#include "MainWindow.h"

int main(int argc, char *argv[]) {
    // Enable UTF-8 character classification/conversion for libarchive while
    // keeping LC_NUMERIC in the C locale.
#ifdef Q_OS_WIN
    if (!std::setlocale(LC_CTYPE, ".UTF-8")) {
        std::setlocale(LC_CTYPE, "");
    }
#else
    std::setlocale(LC_CTYPE, "");
#endif
    // Enable High DPI scaling
    QApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough
    );

    QApplication app(argc, argv);
    app.setApplicationName("MatterPackr");
    app.setApplicationVersion("3.2.2");
    app.setOrganizationName("MatterPackr Core Engineering");

    // Set application icon from embedded Qt resources
    QIcon appIcon(":/app.png");
    if (appIcon.isNull()) {
        appIcon = QIcon(":/app.ico");
    }
    app.setWindowIcon(appIcon);

    // Use modern Fusion style by default across platforms
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    // Load embedded Fluent Dark stylesheet
    QFile styleFile(":/style.qss");
    if (styleFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        app.setStyleSheet(QString::fromUtf8(styleFile.readAll()));
        styleFile.close();
    }

    MainWindow window;
    window.setWindowIcon(appIcon);
    window.show();

    // Open file passed via command-line arguments (e.g. double-clicked associated archive)
    const QStringList args = QApplication::arguments();
    const QString selfExeName = QFileInfo(QApplication::applicationFilePath()).fileName();
    for (int i = 1; i < args.size(); ++i) {
        QString arg = args.at(i).trimmed();
        if (arg.startsWith('"') && arg.endsWith('"') && arg.length() >= 2) {
            arg = arg.mid(1, arg.length() - 2);
        }
        if (arg.isEmpty() || arg.startsWith('-') || arg.startsWith('/')) {
            continue;
        }

        QFileInfo fi(arg);
        if (fi.fileName().compare("MatterPackr.exe", Qt::CaseInsensitive) == 0 ||
            fi.fileName().compare(selfExeName, Qt::CaseInsensitive) == 0 ||
            fi.suffix().compare("exe", Qt::CaseInsensitive) == 0 ||
            fi.suffix().compare("dll", Qt::CaseInsensitive) == 0) {
            continue;
        }

        window.openArchiveFile(arg);
        break;
    }

    return app.exec();
}

