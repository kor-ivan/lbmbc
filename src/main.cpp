#include <QCoreApplication>
#include "lbconsole.h"



int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("LogicBox"));
    QCoreApplication::setApplicationName(QStringLiteral("lbmbc"));
    setlocale(LC_ALL, "");

    lbconsole console(&a);
    console.implement();

    return a.exec();
}
