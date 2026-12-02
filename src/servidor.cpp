#include "servidor.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QUrl>
#include <QUrlQuery>

namespace {
const QString kEsquema = QStringLiteral("postgresql");
const QStringList kCifrados{QStringLiteral("disable"), QStringLiteral("prefer"), QStringLiteral("require"),
                            QStringLiteral("verify-full")};

// Un campo de una línea del fichero de contraseñas: «\» y «:» van precedidos de «\».
QString escapar(const QString &campo)
{
    QString res = campo;
    res.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    res.replace(QLatin1Char(':'), QStringLiteral("\\:"));
    return res;
}

// El principio de la línea de una conexión en el fichero: «servidor:puerto:base:usuario:».
QString prefijo(const Conexion &c)
{
    return QStringList{escapar(c.servidor), QString::number(c.puerto), escapar(c.baseDatos), escapar(c.usuario)}
               .join(QLatin1Char(':'))
           + QLatin1Char(':');
}

QStringList lineas(const QString &ruta)
{
    QFile f(ruta);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

// Escribe el fichero sin que nadie más que su dueño pueda leerlo en ningún momento (libpq no lo usa si otros pueden).
bool escribir(const QString &ruta, QStringList contenido, QString *error)
{
    while (!contenido.isEmpty() && contenido.last().isEmpty())
        contenido.removeLast();
    QDir().mkpath(QFileInfo(ruta).absolutePath());
    QFile f(ruta);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)
        || !f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write((contenido.join(QLatin1Char('\n')) + (contenido.isEmpty() ? QString() : QStringLiteral("\n"))).toUtf8());
    if (!f.flush()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}
} // namespace

bool Conexion::valida() const
{
    return !servidor.trimmed().isEmpty() && !baseDatos.trimmed().isEmpty() && !usuario.trimmed().isEmpty() && puerto > 0
           && puerto < 65536 && kCifrados.contains(cifrado);
}

QString Conexion::direccion() const
{
    QUrl url;
    url.setScheme(kEsquema);
    url.setUserName(usuario);
    url.setHost(servidor);
    url.setPort(puerto);
    url.setPath(QLatin1Char('/') + baseDatos);
    QUrlQuery consulta;
    consulta.addQueryItem(QStringLiteral("sslmode"), cifrado);
    url.setQuery(consulta);
    return url.toString(QUrl::FullyEncoded);
}

Conexion Conexion::deDireccion(const QString &direccion)
{
    Conexion c;
    c.puerto = 0;   // no válida si no es una dirección postgresql://
    if (!esDireccion(direccion))
        return c;
    const QUrl url(direccion.trimmed(), QUrl::StrictMode);
    if (!url.isValid())
        return c;
    c.servidor = url.host();
    c.puerto = url.port(5432);
    c.baseDatos = url.path().mid(1);
    c.usuario = url.userName();
    const QUrlQuery consulta(url);
    if (consulta.hasQueryItem(QStringLiteral("sslmode")))
        c.cifrado = consulta.queryItemValue(QStringLiteral("sslmode"));
    return c;
}

bool Conexion::esDireccion(const QString &texto)
{
    return texto.trimmed().startsWith(kEsquema + QStringLiteral("://"), Qt::CaseInsensitive);
}

QString Conexion::descripcion() const
{
    //: Un banco de preguntas en un servidor: %1 es la base de datos, %2 el servidor y %3 el usuario con el que se conecta
    return QCoreApplication::translate("Conexion", "%1 en %2 (%3)").arg(baseDatos, servidor, usuario);
}

QString Conexion::clave() const
{
    return QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("%1:%2/%3").arg(servidor).arg(puerto).arg(baseDatos)));
}

bool Conexion::operator==(const Conexion &otra) const
{
    return servidor == otra.servidor && puerto == otra.puerto && baseDatos == otra.baseDatos && usuario == otra.usuario
           && cifrado == otra.cifrado;
}

namespace Servidor {

bool disponible()
{
    static const bool hay = []() {
        // Sin el complemento, sin más (addDatabase() lo diría en la salida). Con él, hay que cargarlo: puede faltar libpq.
        if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QPSQL")))
            return false;
        const QString nombre = QStringLiteral("comprobar_qpsql");
        bool valido = false;
        {
            const QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QPSQL"), nombre);
            valido = db.isValid();
        }
        QSqlDatabase::removeDatabase(nombre);
        return valido;
    }();
    return hay;
}

QString ficheroContrasenas()
{
    const QString indicado = qEnvironmentVariable("PGPASSFILE");
    if (!indicado.isEmpty())
        return indicado;
#ifdef Q_OS_WIN
    return QDir(qEnvironmentVariable("APPDATA")).filePath(QStringLiteral("postgresql/pgpass.conf"));
#else
    return QDir::home().filePath(QStringLiteral(".pgpass"));
#endif
}

bool recordarContrasena(const Conexion &c, const QString &contrasena, QString *error)
{
    const QString ruta = ficheroContrasenas();
    QStringList contenido;
    for (const QString &l : lineas(ruta))
        if (!l.startsWith(prefijo(c)))
            contenido << l;
    contenido << prefijo(c) + escapar(contrasena);
    return escribir(ruta, contenido, error);
}

bool olvidarContrasena(const Conexion &c, QString *error)
{
    const QString ruta = ficheroContrasenas();
    if (!QFileInfo::exists(ruta))
        return true;
    QStringList contenido;
    bool estaba = false;
    for (const QString &l : lineas(ruta)) {
        if (l.startsWith(prefijo(c)))
            estaba = true;
        else
            contenido << l;
    }
    return !estaba || escribir(ruta, contenido, error);
}

bool hayContrasenaRecordada(const Conexion &c)
{
    for (const QString &l : lineas(ficheroContrasenas()))
        if (l.startsWith(prefijo(c)))
            return true;
    return false;
}

} // namespace Servidor
