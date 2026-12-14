#include "mainwindow.h"

#include <QApplication>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    MainWindow w;
    w.show();
    // temp UI-capture hook: LLMTEST_SHOT=<png path> grabs the window and quits;
    // LLMTEST_SHOT_DIALOG additionally opens the settings dialog and captures it
    if(const auto shot = qEnvironmentVariable("LLMTEST_SHOT"); !shot.isEmpty()){
        QWidget *target = &w;
        if(qEnvironmentVariableIsSet("LLMTEST_SHOT_DIALOG")){
            QMetaObject::invokeMethod(&w, "on_tbtConfig_clicked");
            for(QWidget *tw : QApplication::topLevelWidgets())
                if(auto *dlg = qobject_cast<DialogConfig*>(tw))
                    target = dlg;
        }
        QTimer::singleShot(3000, [target, &a, shot](){ target->grab().save(shot); a.quit(); });
    }
    return QApplication::exec();
}
