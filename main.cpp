#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("PharmaLogistika"));
    QCoreApplication::setApplicationName(QStringLiteral("MedicationDelivery"));
    MainWindow w;
    w.show();
    return QApplication::exec();
}
