#include "comprobadorjson.h"
#include "idioma.h"
#include "servidor.h"
#include "utilidades.h"
#include "ventanaprincipal.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QIcon>
#include <QSettings>
#include <QSqlDatabase>
#include <cstdio>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

// Fecha de la compilación y commit de git: los escribe cmake/compilacion.cmake al compilar (ver CMakeLists.txt).
extern const char *const kFechaCompilacion;
extern const char *const kCommitCompilacion;

namespace {

// En Windows el programa es una aplicación gráfica, sin consola: lo que escribe va a la de quien lo ha lanzado.
void usarLaConsola()
{
#ifdef Q_OS_WIN
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
        SetConsoleOutputCP(CP_UTF8);
    }
#endif
}

// GeneradorExamenes --comprobar fichero.json…: comprueba los JSON sin abrir ninguna ventana y escribe los problemas
// como los compiladores («fichero:línea:columna: error: …»). Sale con 1 si alguno tiene errores.
int comprobarJson(const QStringList &ficheros)
{
    usarLaConsola();
    if (ficheros.isEmpty()) {
        std::fputs(qUtf8Printable(QCoreApplication::translate("main", "Indique el JSON que quiere comprobar: GeneradorExamenes --comprobar preguntas.json\n")),
                   stderr);
        return 2;
    }
    int salida = 0;
    for (const QString &ruta : ficheros) {
        const ComprobadorJson::Resultado r = ComprobadorJson::comprobarFichero(ruta);
        std::fputs(qUtf8Printable(ComprobadorJson::informe(r, ruta)), stdout);
        if (!r.valido())
            salida = 1;
    }
    std::fflush(stdout);
    return salida;
}

// GeneradorExamenes --postgresql: dice si el programa puede conectarse a bancos en servidores PostgreSQL, es decir, si
// encuentra y carga su controlador (el complemento QPSQL de Qt, con libpq). Sale con 0 si puede y con 1 si no. Para
// comprobar los paquetes y para averiguar, en un ordenador, por qué no se puede conectar.
int comprobarPostgresql()
{
    usarLaConsola();
    const bool puede = Servidor::disponible();
    std::fputs(qUtf8Printable(puede ? QCoreApplication::translate("main", "Se puede conectar a bancos en servidores "
                                                                          "PostgreSQL: está su controlador.\n")
                                    : QCoreApplication::translate("main", "No se puede conectar a bancos en servidores "
                                                                          "PostgreSQL: falta su controlador (el complemento "
                                                                          "QPSQL de Qt y la biblioteca libpq).\n")),
               stdout);
    std::fputs(qUtf8Printable(QCoreApplication::translate("main", "Controladores de bases de datos: %1\n")
                                  .arg(QSqlDatabase::drivers().join(QStringLiteral(", ")))),
               stdout);
    std::fflush(stdout);
    return puede ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[])
{
    // Para comprobar un JSON o el controlador de PostgreSQL no hacen falta ventanas (ni pantalla).
    bool soloComprobar = false;
    for (int i = 1; i < argc; ++i)
        soloComprobar = soloComprobar || qstrcmp(argv[i], "--comprobar") == 0 || qstrcmp(argv[i], "--postgresql") == 0;
    std::unique_ptr<QCoreApplication> app(soloComprobar ? new QCoreApplication(argc, argv) : new QApplication(argc, argv));
    QCoreApplication::setOrganizationName(QStringLiteral("UNED"));
    QCoreApplication::setApplicationName(QStringLiteral("GeneradorExamenes"));
    // Para el diálogo «Acerca de» (VentanaPrincipal::versionYCompilacion()).
    app->setProperty("fechaCompilacion", QDateTime::fromString(QString::fromLatin1(kFechaCompilacion), Qt::ISODate));
    app->setProperty("commitCompilacion", QString::fromLatin1(kCommitCompilacion));
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    // La configuración (último banco de preguntas abierto y opciones) va en un fichero que se puede ver y borrar también
    // en Windows (%APPDATA%\UNED\GeneradorExamenes.ini), no en el registro, y en macOS
    // (~/.config/UNED/GeneradorExamenes.ini), no en sus preferencias. En Linux ya es un fichero:
    // ~/.config/UNED/GeneradorExamenes.conf.
    QSettings::setDefaultFormat(QSettings::IniFormat);
#endif
    // Hasta la versión 1.0 el programa se llamaba GeneradorExamenesFI y su configuración estaba en
    // ~/.config/UNED-FI/GeneradorExamenesFI.conf (%APPDATA%\UNED-FI\GeneradorExamenesFI.ini en Windows): si la de
    // ahora está vacía, se copia de allí.
    {
        QSettings nueva;
        traerConfiguracionAntigua(QSettings(QStringLiteral("UNED-FI"), QStringLiteral("GeneradorExamenesFI")), nueva);
    }
    // Idioma de la interfaz (Editar → Idioma; si no se ha elegido, el del sistema) y diálogos estándar de Qt en él.
    Idioma::instalar(Idioma::preferido());

    QCommandLineParser opciones;
    opciones.setApplicationDescription(QCoreApplication::translate("main", "Generador de exámenes tipo test"));
    opciones.addHelpOption();
    opciones.addOption({QStringLiteral("comprobar"),
                        QCoreApplication::translate("main", "Comprueba los JSON de preguntas indicados, sin abrir el programa: "
                                                            "escribe sus errores y avisos, con su línea, y sale con 1 si hay errores.")});
    opciones.addOption({QStringLiteral("postgresql"),
                        QCoreApplication::translate("main", "Dice si el programa puede conectarse a bancos en servidores "
                                                            "PostgreSQL (si encuentra su controlador) y sale: con 0 si puede, "
                                                            "y con 1 si no.")});
    opciones.addPositionalArgument(QStringLiteral("basedatos"),
                                   QCoreApplication::translate("main", "Fichero SQLite de preguntas (se crea si no existe) o "
                                                                       "dirección de un banco en un servidor PostgreSQL "
                                                                       "(postgresql://usuario@servidor:puerto/base); con "
                                                                       "--comprobar, los JSON que se comprueban"));
    opciones.process(*app);
    if (opciones.isSet(QStringLiteral("comprobar")))
        return comprobarJson(opciones.positionalArguments());
    if (opciones.isSet(QStringLiteral("postgresql")))
        return comprobarPostgresql();

    QApplication::setApplicationDisplayName(QCoreApplication::translate("main", "Generador de exámenes"));
    QIcon icono;
    for (int lado : {16, 24, 32, 48, 64, 128, 256})
        icono.addFile(QStringLiteral(":/recursos/icono/icono_%1.png").arg(lado), QSize(lado, lado));
    QApplication::setWindowIcon(icono);

    VentanaPrincipal ventana;
    ventana.show();
    if (!ventana.abrirBancoInicial(opciones.positionalArguments().value(0)))
        return 0;   // no se ha elegido ningún banco de preguntas
    return app->exec();
}
