#include "basedatos.h"
#include "comprobadorjson.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSqlDriver>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStandardPaths>
#include <QTimer>
#include <QVariant>

#include <algorithm>

namespace {
// Versión del esquema de la base de datos (ver BaseDatos::actualizarEsquema()).
constexpr int kVersionEsquema = 6;

// Canal de los avisos de cambios de un servidor PostgreSQL (NOTIFY), que lanzan los disparadores de las tablas.
const QString kCanalAvisos = QStringLiteral("generador_examenes");

// Tablas del banco, en el orden en que se copian (cada una después de aquellas a las que se refiere).
const QStringList kTablas{QStringLiteral("temas"), QStringLiteral("preguntas"), QStringLiteral("verificadores"),
                          QStringLiteral("verificaciones"), QStringLiteral("ajustes"),
                          QStringLiteral("examenes_registrados"), QStringLiteral("preguntas_registradas")};
// Tablas con una clave «id» que se numera sola (en PostgreSQL, hay que ponerla al día tras copiar las filas).
const QStringList kTablasConId{QStringLiteral("temas"), QStringLiteral("preguntas"), QStringLiteral("verificadores"),
                               QStringLiteral("examenes_registrados")};

// Ajustes que en un banco de un servidor son de cada persona: van en su configuración (ver BaseDatos::ajuste()).
const QStringList kAjustesDeCadaPersona{QStringLiteral("ultimos_verificadores"), QStringLiteral("reparto"),
                                        QStringLiteral("json_enlazado"), QStringLiteral("json_automatico")};
// Ajustes que van con el sitio del banco y no pasan a otro al copiarlo.
const QStringList kAjustesDelSitio{QStringLiteral("json_enlazado"), QStringLiteral("json_automatico"),
                                   QStringLiteral("version_esquema")};

// Si el error es por una restricción UNIQUE: en SQLite lo dice el texto; en PostgreSQL, su código (23505).
bool esDuplicado(const QString &error, const QString &codigo)
{
    return error.contains(QLatin1String("UNIQUE")) || codigo == QLatin1String("23505");
}

// Nombres por orden alfabético, sin distinguir mayúsculas.
void ordenarNombres(QStringList &nombres)
{
    std::sort(nombres.begin(), nombres.end(),
              [](const QString &a, const QString &b) { return QString::compare(a, b, Qt::CaseInsensitive) < 0; });
}

QString nombreConexion(const BaseDatos *bd)
{
    return QStringLiteral("preguntas_%1").arg(quintptr(bd), 0, 16);
}

// Un texto como se guarda: sin los U+FEFF del principio (la marca de orden de bytes del UTF-16, invisible), que SQLite
// quita de uno en uno cada vez que guarda (el controlador de Qt le pasa los textos en UTF-16), con lo que un texto no se
// quedaría igual al pasar por el JSON y volver; sin caracteres nulos, que PostgreSQL no admite en un texto; y nunca
// nulo, que se guardaría como NULL (las columnas son NOT NULL).
QString texto(const QString &s)
{
    qsizetype inicio = 0;
    while (inicio < s.size() && s.at(inicio) == QChar(0xFEFF))
        ++inicio;
    QString res = s.isNull() ? QStringLiteral("") : s.mid(inicio);
    res.remove(QChar(0));
    return res;
}

// Pregunta <-> JSON con el formato de herramientas/importar_docx.py (sin el tema, que va aparte).
QJsonObject preguntaAJson(const Pregunta &p)
{
    QJsonObject jp;
    jp[QStringLiteral("codigo")] = p.codigo();
    jp[QStringLiteral("numero")] = p.numero;
    jp[QStringLiteral("variante")] = p.variante;
    jp[QStringLiteral("old")] = p.old;
    jp[QStringLiteral("estado")] = p.estado;
    jp[QStringLiteral("revisar")] = p.revisar;
    jp[QStringLiteral("enunciado")] = p.enunciado;
    jp[QStringLiteral("opciones")] = QJsonArray::fromStringList(p.opciones);
    jp[QStringLiteral("correcta")] = QString(Pregunta::letraMayuscula(p.correcta));
    jp[QStringLiteral("referencia")] = p.referencia;
    jp[QStringLiteral("explicacion")] = p.explicacion;
    jp[QStringLiteral("notas")] = p.notas;
    jp[QStringLiteral("pseudo_con")] = p.pseudoCon.isEmpty() ? QJsonValue() : QJsonValue(p.pseudoCon);
    jp[QStringLiteral("imagen")] = p.imagen.isEmpty() ? QJsonValue() : QJsonValue(QString::fromLatin1(p.imagen.toBase64()));
    // La verificación, siempre: un JSON que no la dice (uno escrito a mano o por una IA) no cambia la del banco (ver
    // importarJson()), pero uno del programa sí.
    jp[QStringLiteral("verificada")] = p.verificada;
    if (p.verificada)
        jp[QStringLiteral("verificadores")] = QJsonArray::fromStringList(p.verificadores);
    return jp;
}

// Lo que se compara entre el banco y su JSON: la pregunta entera menos los id (que cambian de una base de datos a
// otra).
QString huella(const Pregunta &p)
{
    QStringList verificadores = p.verificadores;
    verificadores.sort(Qt::CaseInsensitive);
    return QStringList{p.enunciado, p.opciones.join(QLatin1Char('|')), QString::number(p.correcta), p.referencia, p.estado,
                       QString::number(p.old), QString::number(p.revisar), p.pseudoCon, p.explicacion, p.notas,
                       QString::fromLatin1(p.imagen.toBase64()), QString::number(p.verificada),
                       verificadores.join(QLatin1Char('|'))}
        .join(QLatin1Char('#'));
}

QString huella(const Tema &t)
{
    return QStringList{t.titulo, t.autor, t.formatoReferencia}.join(QLatin1Char('#'));
}

// Lo que hay en un JSON con el formato de herramientas/importar_docx.py.
struct ContenidoJson
{
    bool diceAsignatura = false;      // si el JSON lleva el nombre de la asignatura (aunque sea vacío)
    QString asignatura;
    QString idioma;                   // el de los exámenes; vacío si el JSON no lo dice
    QVector<Tema> temas;              // sin id
    QSet<int> temasSinFormato;        // números de los temas que no dicen la forma de su referencia
    QSet<int> temasSinTitulo;         // … su título
    QSet<int> temasSinAutor;          // … su autor
    QVector<Pregunta> preguntas;      // con el número de su tema, sin id
    QSet<QString> sinVerificacion;    // códigos (T1-7a) de las preguntas que no dicen si están verificadas
    QStringList verificadores;        // la lista del banco, si el JSON la dice
};

// Si falla, deja el motivo en 'error'.
bool leerJson(const QString &ruta, ContenidoJson *contenido, QString *error);

Pregunta preguntaDeJson(const QJsonObject &jp)
{
    Pregunta p;
    p.numero = jp.value(QStringLiteral("numero")).toInt();
    p.variante = jp.value(QStringLiteral("variante")).toString();
    p.old = jp.value(QStringLiteral("old")).toBool();
    p.estado = jp.value(QStringLiteral("estado")).toString(QStringLiteral("activa"));
    p.revisar = jp.value(QStringLiteral("revisar")).toBool();
    p.enunciado = jp.value(QStringLiteral("enunciado")).toString();
    const QJsonArray ops = jp.value(QStringLiteral("opciones")).toArray();
    for (int i = 0; i < 4; ++i)
        p.opciones[i] = ops.at(i).toString();
    const QString correcta = jp.value(QStringLiteral("correcta")).toString().toUpper();
    p.correcta = correcta.isEmpty() ? 0 : qBound(0, correcta.at(0).unicode() - 'A', 3);
    p.referencia = jp.value(QStringLiteral("referencia")).toString();
    p.explicacion = jp.value(QStringLiteral("explicacion")).toString();
    p.notas = jp.value(QStringLiteral("notas")).toString();
    p.pseudoCon = jp.value(QStringLiteral("pseudo_con")).toString();
    p.imagen = QByteArray::fromBase64(jp.value(QStringLiteral("imagen")).toString().toLatin1());
    p.verificada = jp.value(QStringLiteral("verificada")).toBool();
    if (p.verificada)
        for (const QJsonValue &v : jp.value(QStringLiteral("verificadores")).toArray())
            if (!v.toString().trimmed().isEmpty())
                p.verificadores << v.toString().trimmed();
    return p;
}

bool leerJson(const QString &ruta, ContenidoJson *contenido, QString *error)
{
    QFile f(ruta);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = BaseDatos::tr("No se puede abrir %1: %2").arg(ruta, f.errorString());
        return false;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (doc.isNull()) {
        *error = BaseDatos::tr("JSON no válido: %1").arg(err.errorString());
        return false;
    }
    contenido->diceAsignatura = doc.object().contains(QStringLiteral("asignatura"));
    contenido->asignatura = doc.object().value(QStringLiteral("asignatura")).toString().trimmed();
    contenido->idioma = doc.object().value(QStringLiteral("idioma")).toString().trimmed();
    for (const QJsonValue &v : doc.object().value(QStringLiteral("verificadores")).toArray())
        if (!v.toString().trimmed().isEmpty())
            contenido->verificadores << v.toString().trimmed();
    const QJsonArray jtemas = doc.object().value(QStringLiteral("temas")).toArray();
    for (const QJsonValue &vt : jtemas) {
        const QJsonObject jt = vt.toObject();
        Tema t;
        t.numero = jt.value(QStringLiteral("numero")).toInt();
        t.titulo = jt.value(QStringLiteral("titulo")).toString();
        t.autor = jt.value(QStringLiteral("autor")).toString();
        if (!jt.contains(QStringLiteral("titulo")))
            contenido->temasSinTitulo.insert(t.numero);
        if (!jt.contains(QStringLiteral("autor")))
            contenido->temasSinAutor.insert(t.numero);
        if (jt.contains(QStringLiteral("formato_referencia")))
            t.formatoReferencia = jt.value(QStringLiteral("formato_referencia")).toString();
        else
            contenido->temasSinFormato.insert(t.numero);
        contenido->temas.append(t);
        for (const QJsonValue &vp : jt.value(QStringLiteral("preguntas")).toArray()) {
            Pregunta p = preguntaDeJson(vp.toObject());
            p.temaNumero = t.numero;
            if (!vp.toObject().contains(QStringLiteral("verificada")))
                contenido->sinVerificacion.insert(p.codigoCompleto());
            contenido->preguntas.append(p);
        }
    }
    return true;
}

// Reparto (número de tema -> preguntas) <-> JSON, como se guarda en los ajustes del banco: {"1": 3, "2": 2}.
QJsonObject repartoAJson(const QMap<int, int> &reparto)
{
    QJsonObject o;
    for (auto it = reparto.cbegin(); it != reparto.cend(); ++it)
        o[QString::number(it.key())] = it.value();
    return o;
}

QMap<int, int> repartoDeJson(const QJsonObject &o)
{
    QMap<int, int> reparto;
    for (auto it = o.constBegin(); it != o.constEnd(); ++it)
        reparto.insert(it.key().toInt(), it.value().toInt());
    return reparto;
}

using ClaveConvocatoria = QPair<int, QString>;   // año y convocatoria

// Convocatorias de la más reciente a la más antigua: por año, por mes y, si no se sabe el mes, por el último
// examen registrado de cada una ('ultimoId').
void ordenarConvocatorias(QList<ClaveConvocatoria> &claves, const QHash<ClaveConvocatoria, int> &ultimoId)
{
    std::sort(claves.begin(), claves.end(), [&](const ClaveConvocatoria &a, const ClaveConvocatoria &b) {
        if (a.first != b.first)
            return a.first > b.first;
        const int mesA = DatosConvocatoria::mesDe(a.second), mesB = DatosConvocatoria::mesDe(b.second);
        if (mesA != mesB)
            return mesA > mesB;
        return ultimoId.value(a) > ultimoId.value(b);
    });
}
} // namespace

// Transacción que se deshace sola si no se llega a confirmar (al salir de una función por un error). Dentro de otra
// (una función que guarda llamada desde otra que también lo hace) no hace nada: la de fuera la confirma o la deshace
// entera. Así, por ejemplo, guardarPregunta() guarda la pregunta y sus verificadores de una vez, también sola.
class BaseDatos::Transaccion
{
public:
    explicit Transaccion(BaseDatos &bd)
        : m_bd(bd), m_exterior(bd.m_transacciones++ == 0)
    {
        if (!m_exterior)
            return;
        // Con un servidor, la conexión puede haberse perdido mientras no se usaba: se vuelve a conectar.
        if (!m_bd.m_db.transaction() && m_bd.reconectar())
            m_bd.m_db.transaction();
    }
    ~Transaccion()
    {
        --m_bd.m_transacciones;
        if (m_exterior && !m_confirmada)
            m_bd.m_db.rollback();
    }
    Transaccion(const Transaccion &) = delete;
    Transaccion &operator=(const Transaccion &) = delete;
    bool exterior() const { return m_exterior; }
    bool confirmar()
    {
        if (!m_exterior)
            return true;
        m_confirmada = m_bd.m_db.commit();
        if (!m_confirmada)
            m_bd.m_error = m_bd.m_db.lastError().text();
        return m_confirmada;
    }

private:
    BaseDatos &m_bd;
    const bool m_exterior;
    bool m_confirmada = false;
};

BaseDatos::BaseDatos() = default;

BaseDatos::~BaseDatos()
{
    cerrar();
}

bool BaseDatos::abierta() const
{
    return m_db.isValid() && m_db.isOpen();
}

void BaseDatos::cerrar()
{
    if (m_db.isValid()) {
        QObject::disconnect(m_conexionAvisos);
        m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(nombreConexion(this));
    }
    m_ruta.clear();
    m_servidor = false;
    m_conexion = Conexion();
    m_transacciones = 0;
}

bool BaseDatos::abrir(const QString &ruta, const QString &contrasena)
{
    cerrar();
    m_conflicto = false;
    if (Conexion::esDireccion(ruta)) {
        const Conexion c = Conexion::deDireccion(ruta);
        if (!c.valida()) {
            m_error = tr("La dirección del banco no es válida: %1").arg(ruta);
            return false;
        }
        if (Servidor::disponible())
            m_db = QSqlDatabase::addDatabase(QStringLiteral("QPSQL"), nombreConexion(this));
        if (!m_db.isValid()) {
            cerrar();
            m_error = tr("Este programa no puede conectarse a servidores PostgreSQL: falta su controlador (el "
                         "complemento QPSQL de Qt y la biblioteca libpq).");
            return false;
        }
        m_db.setHostName(c.servidor);
        m_db.setPort(c.puerto);
        m_db.setDatabaseName(c.baseDatos);
        m_db.setUserName(c.usuario);
        m_db.setPassword(contrasena);
        // Que no se quede esperando si el servidor no contesta, y que se note pronto si se corta la conexión.
        m_db.setConnectOptions(QStringLiteral("sslmode=%1;connect_timeout=10;keepalives=1;keepalives_idle=30;"
                                              "keepalives_interval=10;keepalives_count=3;application_name=GeneradorExamenes")
                                   .arg(c.cifrado));
        m_servidor = true;
        m_conexion = c;
        m_ruta = c.direccion();
    } else {
        QDir().mkpath(QFileInfo(ruta).absolutePath());
        m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), nombreConexion(this));
        m_db.setDatabaseName(ruta);
        m_ruta = ruta;
    }
    if (!m_db.open()) {
        const QString error = m_db.lastError().text();
        cerrar();
        m_error = error;
        return false;
    }
    if (!m_servidor)
        ejecutar(QStringLiteral("PRAGMA foreign_keys = ON"));
    if (!prepararEsquema()) {
        const QString error = m_error;
        cerrar();
        m_error = error;
        return false;
    }
    escucharCambios();
    return true;
}

QString BaseDatos::descripcion() const
{
    return m_servidor ? m_conexion.descripcion() : QDir::toNativeSeparators(m_ruta);
}

QString BaseDatos::nombre() const
{
    return m_servidor ? m_conexion.baseDatos : QFileInfo(m_ruta).completeBaseName();
}

QString BaseDatos::carpeta() const
{
    if (m_servidor || m_ruta.isEmpty())
        return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(m_ruta).absolutePath();
}

void BaseDatos::avisarDeCambios(QObject *contexto, std::function<void()> funcion)
{
    m_contextoAvisos = contexto;
    m_avisoCambios = std::move(funcion);
    escucharCambios();
}

void BaseDatos::escucharCambios()
{
    if (!m_servidor || !abierta() || !m_avisoCambios || !m_contextoAvisos)
        return;
    QSqlDriver *driver = m_db.driver();
    // Tras volver a conectar, el controlador es el mismo, pero ya no está suscrito.
    if (!driver->subscribedToNotifications().contains(kCanalAvisos))
        driver->subscribeToNotification(kCanalAvisos);
    QObject::disconnect(m_conexionAvisos);
    m_conexionAvisos = QObject::connect(driver, &QSqlDriver::notification, m_contextoAvisos.data(),
                                        [aviso = m_avisoCambios](const QString &canal, QSqlDriver::NotificationSource origen,
                                                                 const QVariant &) {
                                            // Los de los cambios propios, no: ya se sabe lo que se ha cambiado.
                                            if (canal == kCanalAvisos && origen == QSqlDriver::OtherSource)
                                                aviso();
                                        });
}

bool BaseDatos::reconectar()
{
    if (!m_servidor || !m_db.isValid())
        return false;
    const QString antes = m_error;
    m_db.close();
    if (!m_db.open()) {
        m_error = tr("Se ha perdido la conexión con el servidor y no se ha podido volver a conectar: %1")
                      .arg(m_db.lastError().text());
        return false;
    }
    m_error = antes;
    escucharCambios();
    // Mientras no había conexión no han llegado los avisos de los cambios de otros: por si los ha habido.
    if (m_avisoCambios && m_contextoAvisos)
        QTimer::singleShot(0, m_contextoAvisos.data(), m_avisoCambios);
    return true;
}

bool BaseDatos::ejecutar(const QString &sql, const QVariantList &valores, int *id, int *filas)
{
    // PostgreSQL no da el id de la fila insertada como SQLite: hay que pedírselo.
    const bool devolverId = id && m_servidor;
    QSqlQuery q(m_db);
    if (!ejecutarEn(q, devolverId ? sql + QStringLiteral(" RETURNING id") : sql, valores))
        return false;
    if (id)
        *id = devolverId ? (q.next() ? q.value(0).toInt() : 0) : q.lastInsertId().toInt();
    if (filas)
        *filas = q.numRowsAffected();
    return true;
}

QSqlQuery BaseDatos::consultar(const QString &sql, const QVariantList &valores)
{
    QSqlQuery q(m_db);
    ejecutarEn(q, sql, valores);
    return q;
}

bool BaseDatos::ejecutarEn(QSqlQuery &q, const QString &sql, const QVariantList &valores)
{
    auto ejecutarUnaVez = [&]() {
        if (valores.isEmpty())
            return q.exec(sql);
        q.prepare(sql);
        for (const QVariant &v : valores)
            q.addBindValue(v);
        return q.exec();
    };
    bool ok = ejecutarUnaVez();
    // Con un servidor, la conexión puede haberse perdido (el servidor se ha reiniciado, la red se ha cortado...). Si la
    // sentencia ha fallado y ni siquiera responde a la más sencilla, se vuelve a conectar y se intenta otra vez. Dentro
    // de una transacción no: lo hecho en ella se ha perdido, y la que falla es la transacción entera.
    if (!ok && m_servidor && m_transacciones == 0 && (!m_db.isOpen() || !QSqlQuery(m_db).exec(QStringLiteral("SELECT 1")))) {
        const QSqlError error = q.lastError();
        if (!reconectar()) {
            m_codigoError = error.nativeErrorCode();
            return false;
        }
        q = QSqlQuery(m_db);
        ok = ejecutarUnaVez();
    }
    if (!ok) {
        m_error = q.lastError().text();
        m_codigoError = q.lastError().nativeErrorCode();
    }
    return ok;
}

QString BaseDatos::dialecto(QString sql) const
{
    sql.replace(QLatin1String("%ID%"), m_servidor ? QLatin1String("INTEGER GENERATED BY DEFAULT AS IDENTITY PRIMARY KEY")
                                                  : QLatin1String("INTEGER PRIMARY KEY AUTOINCREMENT"));
    sql.replace(QLatin1String("%BLOB%"), m_servidor ? QLatin1String("BYTEA") : QLatin1String("BLOB"));
    sql.replace(QLatin1String("%REAL%"), m_servidor ? QLatin1String("DOUBLE PRECISION") : QLatin1String("REAL"));
    // En SQLite todos los enteros son de 64 bits; en PostgreSQL, INTEGER es de 32 (la semilla no cabe).
    sql.replace(QLatin1String("%ENTERO64%"), m_servidor ? QLatin1String("BIGINT") : QLatin1String("INTEGER"));
    return sql;
}

int BaseDatos::versionEsquema()
{
    if (!m_servidor) {
        QSqlQuery q = consultar(QStringLiteral("PRAGMA user_version"));
        return q.next() ? q.value(0).toInt() : 0;
    }
    {   // Sin la tabla de los ajustes (una base de datos vacía), aún no hay nada.
        QSqlQuery q = consultar(QStringLiteral("SELECT to_regclass('ajustes') IS NOT NULL"));
        if (!q.next() || !q.value(0).toBool())
            return 0;
    }
    return ajuste(QStringLiteral("version_esquema"), QStringLiteral("0")).toInt();
}

bool BaseDatos::fijarVersionEsquema(int version)
{
    if (m_servidor)
        return guardarAjuste(QStringLiteral("version_esquema"), QString::number(version));
    return ejecutar(QStringLiteral("PRAGMA user_version = %1").arg(version));
}

bool BaseDatos::prepararEsquema()
{
    if (!m_servidor)
        return crearEsquema() && actualizarEsquema();
    // En un servidor, las tablas solo se tocan si hay que crearlas o ponerlas al día, y solo una conexión a la vez (las
    // demás esperan al cerrojo y luego ven que ya está hecho).
    if (versionEsquema() >= kVersionEsquema)
        return true;
    Transaccion transaccion(*this);
    // Sin los NOTICE de lo que ya existe (DROP TRIGGER IF EXISTS...), que libpq escribe en la salida de errores.
    if (!ejecutar(QStringLiteral("SET LOCAL client_min_messages = warning"))
        || !ejecutar(QStringLiteral("SELECT pg_advisory_xact_lock(hashtext('generador_examenes_esquema'))")))
        return false;
    if (versionEsquema() < kVersionEsquema && !(crearEsquema() && actualizarEsquema())) {
        m_error = tr("No se han podido preparar las tablas del banco en el servidor: %1").arg(m_error);
        return false;
    }
    return transaccion.confirmar();
}

bool BaseDatos::crearEsquema()
{
    // En una transacción: si se corta, el banco nuevo no queda a medias, y se espera al disco una vez y no una por tabla.
    Transaccion transaccion(*this);
    const bool ok = ejecutar(dialecto(QStringLiteral(
               "CREATE TABLE IF NOT EXISTS temas ("
               " id %ID%,"
               " numero INTEGER NOT NULL UNIQUE,"
               " titulo TEXT NOT NULL,"
               " autor TEXT NOT NULL DEFAULT '',"
               " formato_referencia TEXT NOT NULL DEFAULT '')")))
        && ejecutar(dialecto(QStringLiteral(
               "CREATE TABLE IF NOT EXISTS preguntas ("
               " id %ID%,"
               " tema_id INTEGER NOT NULL REFERENCES temas(id) ON DELETE CASCADE,"
               " numero INTEGER NOT NULL,"
               " variante TEXT NOT NULL DEFAULT '',"
               " old INTEGER NOT NULL DEFAULT 0,"
               " estado TEXT NOT NULL DEFAULT 'activa' CHECK (estado IN ('activa','anulada','obsoleta')),"
               " revisar INTEGER NOT NULL DEFAULT 0,"
               " enunciado TEXT NOT NULL,"
               " opcion_a TEXT NOT NULL, opcion_b TEXT NOT NULL,"
               " opcion_c TEXT NOT NULL, opcion_d TEXT NOT NULL,"
               " correcta TEXT NOT NULL CHECK (correcta IN ('A','B','C','D')),"
               " referencia TEXT NOT NULL DEFAULT '',"
               " explicacion TEXT NOT NULL DEFAULT '',"
               " notas TEXT NOT NULL DEFAULT '',"
               " pseudo_con TEXT NOT NULL DEFAULT '',"
               " imagen %BLOB%,"
               " verificada INTEGER NOT NULL DEFAULT 0,"
               " revision INTEGER NOT NULL DEFAULT 1,"   // sube con cada cambio (ver Pregunta::revision)
               " UNIQUE (tema_id, numero, variante))")))
        && ejecutar(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_preguntas_tema ON preguntas(tema_id, numero)"))
        // Las personas que verifican las preguntas y quién ha verificado cada una.
        && ejecutar(dialecto(QStringLiteral("CREATE TABLE IF NOT EXISTS verificadores ("
                                            " id %ID%,"
                                            " nombre TEXT NOT NULL UNIQUE)")))
        && ejecutar(QStringLiteral(
               "CREATE TABLE IF NOT EXISTS verificaciones ("
               " pregunta_id INTEGER NOT NULL REFERENCES preguntas(id) ON DELETE CASCADE,"
               " verificador_id INTEGER NOT NULL REFERENCES verificadores(id) ON DELETE CASCADE,"
               " PRIMARY KEY (pregunta_id, verificador_id))"))
        // Ajustes que van con el banco (asignatura, repartos, json_enlazado...).
        && ejecutar(QStringLiteral("CREATE TABLE IF NOT EXISTS ajustes (clave TEXT PRIMARY KEY, valor TEXT NOT NULL)"))
        // Historial de convocatorias ('registrado' es la fecha y hora en ISO 8601; 'orden', el de las opciones
        // mostradas, p. ej. "2031"; 'pregunta', la copia en JSON de la pregunta tal como salió).
        && ejecutar(dialecto(QStringLiteral(
               "CREATE TABLE IF NOT EXISTS examenes_registrados ("
               " id %ID%,"
               " anio INTEGER NOT NULL,"
               " convocatoria TEXT NOT NULL,"
               " nombre TEXT NOT NULL,"
               " registrado TEXT NOT NULL,"
               " semilla %ENTERO64% NOT NULL,"
               " asignatura TEXT NOT NULL,"
               " instrucciones TEXT NOT NULL,"
               " duracion INTEGER NOT NULL,"   // ya no se usa (la duración es del diálogo de práctica); se guarda 0
               " puntos_acierto %REAL% NOT NULL,"
               " puntos_fallo %REAL% NOT NULL,"
               " version TEXT NOT NULL DEFAULT '',"   // la de un examen con versiones («B»); vacía si no
               " barajadas INTEGER NOT NULL DEFAULT 0,"   // si se barajaron las opciones de todo el examen (Modelo::barajadas)
               " cambiadas INTEGER NOT NULL DEFAULT 0,"   // si se cambiaron preguntas a mano (DatosConvocatoria::cambiadosAMano)
               " UNIQUE (anio, convocatoria, nombre))")))
        && ejecutar(QStringLiteral(
               "CREATE TABLE IF NOT EXISTS preguntas_registradas ("
               " examen_id INTEGER NOT NULL REFERENCES examenes_registrados(id) ON DELETE CASCADE,"
               " posicion INTEGER NOT NULL,"
               " codigo TEXT NOT NULL,"
               " orden TEXT NOT NULL,"
               " pregunta TEXT NOT NULL,"
               " PRIMARY KEY (examen_id, posicion))"))
        && ejecutar(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_registradas_codigo ON preguntas_registradas(codigo)"));
    if (!ok)
        return false;
    // En un servidor, cada cambio en una tabla avisa a las demás conexiones (NOTIFY), para que lo vean sin esperar a
    // volver a abrir el banco: una vez por sentencia, no por fila (ver avisarDeCambios()).
    if (m_servidor) {
        if (!ejecutar(QStringLiteral("CREATE OR REPLACE FUNCTION generador_avisar_cambio() RETURNS trigger"
                                     " LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_notify('%1', TG_TABLE_NAME); RETURN NULL; END $$")
                          .arg(kCanalAvisos)))
            return false;
        for (const QString &tabla : kTablas)
            if (!ejecutar(QStringLiteral("DROP TRIGGER IF EXISTS avisar_cambio ON %1").arg(tabla))
                || !ejecutar(QStringLiteral("CREATE TRIGGER avisar_cambio AFTER INSERT OR UPDATE OR DELETE ON %1"
                                            " FOR EACH STATEMENT EXECUTE FUNCTION generador_avisar_cambio()")
                                 .arg(tabla)))
                return false;
    }
    return transaccion.confirmar();
}

bool BaseDatos::actualizarEsquema()
{
    const int version = versionEsquema();
    if (version >= kVersionEsquema)
        return true;
    // Lo que tiene cada tabla, antes de la transacción.
    auto tiene = [this](const QString &tabla, const QString &columna) { return m_db.record(tabla).contains(columna); };
    const bool tieneFormato = tiene(QStringLiteral("temas"), QStringLiteral("formato_referencia"));
    const bool tieneVerificada = tiene(QStringLiteral("preguntas"), QStringLiteral("verificada"));
    const bool tieneRevision = tiene(QStringLiteral("preguntas"), QStringLiteral("revision"));
    const bool tieneVersion = tiene(QStringLiteral("examenes_registrados"), QStringLiteral("version"));
    const bool tieneBarajadas = tiene(QStringLiteral("examenes_registrados"), QStringLiteral("barajadas"));
    const bool tieneCambiadas = tiene(QStringLiteral("examenes_registrados"), QStringLiteral("cambiadas"));
    Transaccion transaccion(*this);
    if (!tieneFormato && !ejecutar(QStringLiteral("ALTER TABLE temas ADD COLUMN formato_referencia TEXT NOT NULL DEFAULT ''")))
        return false;
    if (!tieneVerificada && !ejecutar(QStringLiteral("ALTER TABLE preguntas ADD COLUMN verificada INTEGER NOT NULL DEFAULT 0")))
        return false;
    if (!tieneRevision && !ejecutar(QStringLiteral("ALTER TABLE preguntas ADD COLUMN revision INTEGER NOT NULL DEFAULT 1")))
        return false;
    if (!tieneVersion && !ejecutar(QStringLiteral("ALTER TABLE examenes_registrados ADD COLUMN version TEXT NOT NULL DEFAULT ''")))
        return false;
    if (!tieneBarajadas
        && !ejecutar(QStringLiteral("ALTER TABLE examenes_registrados ADD COLUMN barajadas INTEGER NOT NULL DEFAULT 0")))
        return false;
    if (!tieneCambiadas
        && !ejecutar(QStringLiteral("ALTER TABLE examenes_registrados ADD COLUMN cambiadas INTEGER NOT NULL DEFAULT 0")))
        return false;
    // Lo que el programa daba por hecho cuando solo era para Fundamentos de la informática: el nombre, los repartos
    // de sus exámenes (la primera parte, la segunda y las dos juntas) y la forma de la referencia según el autor de
    // cada tema (ver Estilo::formatosReferencia()). Un banco sin temas aún no es de ninguna asignatura.
    const QVector<Tema> temasAntes = temas();
    if (version < 1 && !temasAntes.isEmpty()) {
        const QMap<int, int> primera{{1, 3}, {2, 2}, {3, 3}, {4, 2}}, segunda{{5, 2}, {6, 3}, {7, 2}, {8, 3}};
        QMap<int, int> todo = primera;
        todo.insert(segunda);
        if (!guardarAsignatura(QStringLiteral("Fundamentos de la informática"))
            || !guardarRepartos({{QStringLiteral("T1–T4"), primera}, {QStringLiteral("T5–T8"), segunda}, {QStringLiteral("T1–T8"), todo}}))
            return false;
        const QSet<int> vease{1, 3, 6, 8}, pag{2, 4, 5, 7};
        for (const Tema &t : temasAntes) {
            const QString formato = vease.contains(t.numero) ? QStringLiteral("vease")
                                    : pag.contains(t.numero) ? QStringLiteral("pag")
                                                             : QString();
            if (!formato.isEmpty() && !ejecutar(QStringLiteral("UPDATE temas SET formato_referencia = ? WHERE id = ?"), {formato, t.id}))
                return false;
        }
    }
    if (!fijarVersionEsquema(kVersionEsquema))
        return false;
    return transaccion.confirmar();
}

QVector<Tema> BaseDatos::temas(bool *ok)
{
    QVector<Tema> res;
    QSqlQuery q = consultar(QStringLiteral("SELECT id, numero, titulo, autor, formato_referencia FROM temas ORDER BY numero"));
    if (ok)
        *ok = q.isActive();
    while (q.next()) {
        Tema t;
        t.id = q.value(0).toInt();
        t.numero = q.value(1).toInt();
        t.titulo = q.value(2).toString();
        t.autor = q.value(3).toString();
        t.formatoReferencia = q.value(4).toString();
        res.append(t);
    }
    return res;
}

bool BaseDatos::guardarTema(Tema &tema)
{
    const QVariantList valores{tema.numero, texto(tema.titulo), texto(tema.autor), texto(tema.formatoReferencia)};
    if (tema.id != 0) {
        int filas = 0;
        if (!ejecutar(QStringLiteral("UPDATE temas SET numero = ?, titulo = ?, autor = ?, formato_referencia = ? WHERE id = ?"),
                      valores + QVariantList{tema.id}, nullptr, &filas))
            return false;
        if (filas == 0) {   // con varias personas a la vez, otra lo ha borrado
            m_conflicto = true;
            m_error = tr("Otra persona ha borrado el tema %1 mientras tanto.").arg(qAbs(tema.numero));
            return false;
        }
        return true;
    }
    return ejecutar(QStringLiteral("INSERT INTO temas (numero, titulo, autor, formato_referencia) VALUES (?, ?, ?, ?)"), valores, &tema.id);
}

bool BaseDatos::guardarTemas(QVector<Tema> &nuevos, const QVector<int> &borrados)
{
    m_conflicto = false;
    QHash<int, int> numeroAntes;   // id del tema -> número que tenía
    for (const Tema &t : temas())
        numeroAntes.insert(t.id, t.numero);
    Transaccion transaccion(*this);
    for (int id : borrados)
        if (!borrarTema(id))
            return false;
    // Se renumeran en dos pasos para no chocar con la restricción UNIQUE si se intercambian números.
    for (const Tema &t : std::as_const(nuevos)) {
        if (t.id) {
            Tema provisional = t;
            provisional.numero = -t.numero;
            if (!guardarTema(provisional))
                return false;
        }
    }
    QVector<Tema> guardados = nuevos;
    QHash<int, int> cambio;   // número antes -> número después
    for (Tema &t : guardados) {
        if (t.id && numeroAntes.contains(t.id) && numeroAntes.value(t.id) != t.numero)
            cambio.insert(numeroAntes.value(t.id), t.numero);
        if (!guardarTema(t))
            return false;
    }

    if (!cambio.isEmpty()) {
        auto renumerar = [&cambio](const QString &codigo) {
            static const QRegularExpression re(QStringLiteral("^T(\\d+)-"), QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch m = re.match(codigo.trimmed());
            if (!m.hasMatch() || !cambio.contains(m.captured(1).toInt()))
                return codigo;
            return QStringLiteral("T%1-").arg(cambio.value(m.captured(1).toInt())) + codigo.trimmed().mid(m.capturedEnd());
        };
        QVector<QPair<int, QString>> enlaces;
        QSqlQuery q = consultar(QStringLiteral("SELECT id, pseudo_con FROM preguntas WHERE pseudo_con <> ''"));
        while (q.next())
            if (renumerar(q.value(1).toString()) != q.value(1).toString())
                enlaces.append({q.value(0).toInt(), renumerar(q.value(1).toString())});
        for (const auto &e : enlaces)
            if (!ejecutar(QStringLiteral("UPDATE preguntas SET pseudo_con = ?, revision = revision + 1 WHERE id = ?"),
                          {e.second, e.first}))
                return false;
        struct Registrada
        {
            int examen, posicion;
            QString codigo;
        };
        QVector<Registrada> registradas;
        q = consultar(QStringLiteral("SELECT examen_id, posicion, codigo FROM preguntas_registradas"));
        while (q.next())
            if (renumerar(q.value(2).toString()) != q.value(2).toString())
                registradas.append({q.value(0).toInt(), q.value(1).toInt(), renumerar(q.value(2).toString())});
        for (const Registrada &r : registradas)
            if (!ejecutar(QStringLiteral("UPDATE preguntas_registradas SET codigo = ? WHERE examen_id = ? AND posicion = ?"),
                          {r.codigo, r.examen, r.posicion}))
                return false;
    }
    // Los repartos van por número de tema: se renumeran igual, sin los temas borrados (y sin los que se queden vacíos).
    if (!cambio.isEmpty() || !borrados.isEmpty()) {
        QHash<int, int> numeroNuevo;   // número antes -> número después, de los temas que siguen
        for (const Tema &t : std::as_const(guardados))
            if (numeroAntes.contains(t.id))
                numeroNuevo.insert(numeroAntes.value(t.id), t.numero);
        auto renumerar = [&numeroNuevo](const QMap<int, int> &reparto) {
            QMap<int, int> res;
            for (auto it = reparto.cbegin(); it != reparto.cend(); ++it)
                if (numeroNuevo.contains(it.key()))
                    res.insert(numeroNuevo.value(it.key()), it.value());
            return res;
        };
        QVector<Reparto> renumerados;
        for (Reparto r : repartos()) {
            r.preguntas = renumerar(r.preguntas);
            if (!r.preguntas.isEmpty())
                renumerados << r;
        }
        if (!guardarRepartos(renumerados) || !guardarUltimoReparto(renumerar(ultimoReparto())))
            return false;
    }
    if (!transaccion.confirmar())
        return false;
    nuevos = guardados;
    return true;
}

bool BaseDatos::borrarTema(int id)
{
    return ejecutar(QStringLiteral("DELETE FROM temas WHERE id = ?"), {id});
}

int BaseDatos::contarPreguntas(int temaId)
{
    QSqlQuery q = consultar(QStringLiteral("SELECT COUNT(*) FROM preguntas WHERE tema_id = ?"), {temaId});
    return q.next() ? q.value(0).toInt() : 0;
}

QVector<Pregunta> BaseDatos::preguntas(bool *ok)
{
    return leerPreguntas(0, ok);
}

bool BaseDatos::pregunta(int id, Pregunta *p)
{
    const QVector<Pregunta> leida = leerPreguntas(id, nullptr);
    if (leida.isEmpty())
        return false;
    *p = leida.first();
    return true;
}

QVector<Pregunta> BaseDatos::leerPreguntas(int id, bool *ok)
{
    QVector<Pregunta> res;
    const QString columnas = QStringLiteral(
        "SELECT p.id, p.tema_id, t.numero, p.numero, p.variante, p.old, p.estado, p.revisar,"
        " p.enunciado, p.opcion_a, p.opcion_b, p.opcion_c, p.opcion_d, p.correcta,"
        " p.referencia, p.explicacion, p.notas, p.pseudo_con, p.imagen, p.verificada, p.revision"
        " FROM preguntas p JOIN temas t ON t.id = p.tema_id");
    QSqlQuery q = id ? consultar(columnas + QStringLiteral(" WHERE p.id = ?"), {id})
                     : consultar(columnas + QStringLiteral(" ORDER BY t.numero, p.numero, p.variante"));
    bool leidas = q.isActive();
    while (q.next()) {
        Pregunta p;
        p.id = q.value(0).toInt();
        p.temaId = q.value(1).toInt();
        p.temaNumero = q.value(2).toInt();
        p.numero = q.value(3).toInt();
        p.variante = q.value(4).toString();
        p.old = q.value(5).toBool();
        p.estado = q.value(6).toString();
        p.revisar = q.value(7).toBool();
        p.enunciado = q.value(8).toString();
        for (int i = 0; i < 4; ++i)
            p.opciones[i] = q.value(9 + i).toString();
        p.correcta = q.value(13).toString().at(0).unicode() - 'A';
        p.referencia = q.value(14).toString();
        p.explicacion = q.value(15).toString();
        p.notas = q.value(16).toString();
        p.pseudoCon = q.value(17).toString();
        p.imagen = q.value(18).toByteArray();
        p.verificada = q.value(19).toBool();
        p.revision = q.value(20).toInt();
        res.append(p);
    }
    // Quiénes ha verificado cada una, por orden alfabético.
    QHash<int, QStringList> verificadoresDe;
    const QString verificaciones = QStringLiteral(
        "SELECT c.pregunta_id, v.nombre FROM verificaciones c JOIN verificadores v ON v.id = c.verificador_id");
    q = id ? consultar(verificaciones + QStringLiteral(" WHERE c.pregunta_id = ?"), {id}) : consultar(verificaciones);
    leidas = leidas && q.isActive();
    while (q.next())
        verificadoresDe[q.value(0).toInt()] << q.value(1).toString();
    for (Pregunta &p : res) {
        p.verificadores = verificadoresDe.value(p.id);
        ordenarNombres(p.verificadores);
    }
    if (ok)
        *ok = leidas;
    return res;
}

bool BaseDatos::guardarPregunta(Pregunta &p)
{
    m_conflicto = false;
    QVariantList valores{p.temaId, p.numero, texto(p.variante), p.old ? 1 : 0, texto(p.estado), p.revisar ? 1 : 0, texto(p.enunciado)};
    for (int i = 0; i < 4; ++i)
        valores << texto(p.opciones.value(i));
    valores << QString(Pregunta::letraMayuscula(p.correcta)) << texto(p.referencia) << texto(p.explicacion) << texto(p.notas)
            << texto(p.pseudoCon) << (p.imagen.isEmpty() ? QVariant(QMetaType(QMetaType::QByteArray)) : QVariant(p.imagen))
            << (p.verificada ? 1 : 0);
    // La pregunta y sus verificadores, de una vez.
    Transaccion transaccion(*this);
    bool ok;
    int revision = 1;   // la de una pregunta nueva (la columna empieza en 1)
    if (p.id == 0) {
        ok = ejecutar(QStringLiteral("INSERT INTO preguntas (tema_id, numero, variante, old, estado, revisar, enunciado,"
                                     " opcion_a, opcion_b, opcion_c, opcion_d, correcta, referencia, explicacion, notas,"
                                     " pseudo_con, imagen, verificada) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                      valores, &p.id);
    } else {
        // Si se sabe la revisión que tenía al leerla, solo si nadie la ha cambiado desde entonces.
        QString sql = QStringLiteral("UPDATE preguntas SET tema_id=?, numero=?, variante=?, old=?, estado=?, revisar=?,"
                                     " enunciado=?, opcion_a=?, opcion_b=?, opcion_c=?, opcion_d=?, correcta=?,"
                                     " referencia=?, explicacion=?, notas=?, pseudo_con=?, imagen=?, verificada=?,"
                                     " revision = revision + 1 WHERE id=?");
        valores << p.id;
        if (p.revision > 0) {
            sql += QStringLiteral(" AND revision=?");
            valores << p.revision;
        }
        int filas = 0;
        ok = ejecutar(sql, valores, nullptr, &filas);
        if (ok && filas == 0 && p.revision > 0) {
            m_conflicto = true;
            m_error = tr("Otra persona ha cambiado o borrado la pregunta %1 mientras tanto.").arg(p.codigoCompleto());
            return false;
        }
        if (ok && p.revision > 0) {
            revision = p.revision + 1;
        } else if (ok) {
            QSqlQuery q = consultar(QStringLiteral("SELECT revision FROM preguntas WHERE id = ?"), {p.id});
            revision = q.next() ? q.value(0).toInt() : 0;
        }
    }
    if (!ok && esDuplicado(m_error, m_codigoError))
        m_error = tr("Ya existe una pregunta %1 en ese tema.").arg(p.codigo());
    if (!p.verificada)
        p.verificadores.clear();
    if (!ok || !ponerVerificadores(p.id, p.verificadores) || !transaccion.confirmar())
        return false;
    p.revision = revision;
    return true;
}

bool BaseDatos::guardarPreguntas(QVector<Pregunta> &preguntas)
{
    QVector<Pregunta> guardadas = preguntas;   // si falla, las de 'preguntas' no se quedan con un id que no existe
    Transaccion transaccion(*this);
    for (Pregunta &p : guardadas)
        if (!guardarPregunta(p))
            return false;
    if (!transaccion.confirmar())
        return false;
    preguntas = guardadas;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Verificación

int BaseDatos::idVerificador(const QString &nombre)
{
    {
        QSqlQuery q = consultar(QStringLiteral("SELECT id FROM verificadores WHERE nombre = ?"), {nombre});
        if (q.next())
            return q.value(0).toInt();
    }
    int id = 0;
    return ejecutar(QStringLiteral("INSERT INTO verificadores (nombre) VALUES (?)"), {nombre}, &id) ? id : 0;
}

bool BaseDatos::ponerVerificadores(int preguntaId, const QStringList &nombres)
{
    if (!ejecutar(QStringLiteral("DELETE FROM verificaciones WHERE pregunta_id = ?"), {preguntaId}))
        return false;
    for (const QString &nombre : nombres) {
        if (texto(nombre).trimmed().isEmpty())
            continue;
        const int id = idVerificador(texto(nombre).trimmed());
        if (id == 0
            || !ejecutar(QStringLiteral("INSERT INTO verificaciones (pregunta_id, verificador_id) VALUES (?, ?) ON CONFLICT DO NOTHING"),
                         {preguntaId, id}))
            return false;
    }
    return true;
}

QStringList BaseDatos::verificadores()
{
    QStringList res;
    QSqlQuery q = consultar(QStringLiteral("SELECT nombre FROM verificadores"));
    while (q.next())
        res << q.value(0).toString();
    ordenarNombres(res);
    return res;
}

bool BaseDatos::anadirVerificador(const QString &nombre)
{
    const QString n = nombre.trimmed();
    if (n.isEmpty()) {
        m_error = tr("Falta el nombre.");
        return false;
    }
    if (verificadores().contains(n, Qt::CaseInsensitive)) {
        m_error = tr("Ya hay alguien que se llama «%1».").arg(n);
        return false;
    }
    return idVerificador(n) != 0;
}

bool BaseDatos::cambiarNombreVerificador(const QString &antes, const QString &despues)
{
    const QString n = despues.trimmed();
    if (n.isEmpty()) {
        m_error = tr("Falta el nombre.");
        return false;
    }
    for (const QString &otro : verificadores()) {
        if (otro != antes && otro.compare(n, Qt::CaseInsensitive) == 0) {
            m_error = tr("Ya hay alguien que se llama «%1».").arg(n);
            return false;
        }
    }
    Transaccion transaccion(*this);
    QStringList ultimos = ultimosVerificadores();
    if (ultimos.contains(antes)) {
        ultimos.replace(ultimos.indexOf(antes), n);
        if (!guardarUltimosVerificadores(ultimos))
            return false;
    }
    // Cambia lo que se ve de la verificación de sus preguntas: les sube la revisión.
    return ejecutar(QStringLiteral("UPDATE preguntas SET revision = revision + 1 WHERE id IN (SELECT c.pregunta_id FROM"
                                   " verificaciones c JOIN verificadores v ON v.id = c.verificador_id WHERE v.nombre = ?)"),
                    {antes})
           && ejecutar(QStringLiteral("UPDATE verificadores SET nombre = ? WHERE nombre = ?"), {n, antes})
           && transaccion.confirmar();
}

bool BaseDatos::borrarVerificador(const QString &nombre)
{
    Transaccion transaccion(*this);
    QStringList ultimos = ultimosVerificadores();
    if (ultimos.removeAll(nombre) && !guardarUltimosVerificadores(ultimos))
        return false;
    return ejecutar(QStringLiteral("UPDATE preguntas SET revision = revision + 1 WHERE id IN (SELECT c.pregunta_id FROM"
                                   " verificaciones c JOIN verificadores v ON v.id = c.verificador_id WHERE v.nombre = ?)"),
                    {nombre})
           && ejecutar(QStringLiteral("DELETE FROM verificadores WHERE nombre = ?"), {nombre})
           && transaccion.confirmar();
}

int BaseDatos::preguntasVerificadasPor(const QString &nombre)
{
    QSqlQuery q = consultar(QStringLiteral("SELECT COUNT(*) FROM verificaciones c JOIN verificadores v ON v.id = c.verificador_id"
                                           " WHERE v.nombre = ?"),
                            {nombre});
    return q.next() ? q.value(0).toInt() : 0;
}

bool BaseDatos::guardarVerificacion(Pregunta &p)
{
    QVector<Pregunta> una{p};
    if (!guardarVerificaciones(una))
        return false;
    p = una.first();
    return true;
}

bool BaseDatos::guardarVerificaciones(QVector<Pregunta> &preguntas)
{
    m_conflicto = false;
    QVector<int> revisiones;   // las nuevas, en el orden de 'preguntas'
    QStringList cambiadas;     // las que otra persona ha cambiado o borrado
    Transaccion transaccion(*this);
    for (const Pregunta &p : std::as_const(preguntas)) {
        QString sql = QStringLiteral("UPDATE preguntas SET verificada = ?, revision = revision + 1 WHERE id = ?");
        QVariantList valores{p.verificada ? 1 : 0, p.id};
        if (p.revision > 0) {
            sql += QStringLiteral(" AND revision = ?");
            valores << p.revision;
        }
        int filas = 0;
        if (!ejecutar(sql, valores, nullptr, &filas))
            return false;
        if (filas == 0 && p.revision > 0) {
            cambiadas << p.codigoCompleto();
            continue;
        }
        if (!ponerVerificadores(p.id, p.verificada ? p.verificadores : QStringList()))
            return false;
        int revision = p.revision + 1;
        if (p.revision <= 0) {
            QSqlQuery q = consultar(QStringLiteral("SELECT revision FROM preguntas WHERE id = ?"), {p.id});
            revision = q.next() ? q.value(0).toInt() : 0;
        }
        revisiones << revision;
    }
    if (!cambiadas.isEmpty()) {
        m_conflicto = true;
        m_error = cambiadas.size() == 1
                      ? tr("Otra persona ha cambiado o borrado la pregunta %1 mientras tanto.").arg(cambiadas.first())
                      : tr("Otras personas han cambiado o borrado estas preguntas mientras tanto: %1.")
                            .arg(cambiadas.join(QStringLiteral(", ")));
        return false;
    }
    if (!transaccion.confirmar())
        return false;
    for (int i = 0; i < preguntas.size(); ++i) {
        preguntas[i].revision = revisiones.at(i);
        if (!preguntas[i].verificada)
            preguntas[i].verificadores.clear();
    }
    return true;
}

QStringList BaseDatos::ultimosVerificadores()
{
    QStringList res;
    const QStringList existentes = verificadores();
    for (const QJsonValue &v : QJsonDocument::fromJson(ajuste(QStringLiteral("ultimos_verificadores")).toUtf8()).array())
        if (existentes.contains(v.toString()))
            res << v.toString();
    return res;
}

bool BaseDatos::guardarUltimosVerificadores(const QStringList &nombres)
{
    return guardarAjuste(QStringLiteral("ultimos_verificadores"),
                         QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(nombres)).toJson(QJsonDocument::Compact)));
}

bool BaseDatos::borrarPregunta(int id)
{
    return ejecutar(QStringLiteral("DELETE FROM preguntas WHERE id = ?"), {id});
}

int BaseDatos::idTema(const Tema &t, bool actualizar)
{
    QSqlQuery q = consultar(QStringLiteral("SELECT id FROM temas WHERE numero = ?"), {t.numero});
    if (q.next()) {
        const int id = q.value(0).toInt();
        if (actualizar
            && !ejecutar(QStringLiteral("UPDATE temas SET titulo = ?, autor = ?, formato_referencia = ? WHERE id = ?"),
                         {texto(t.titulo), texto(t.autor), texto(t.formatoReferencia), id}))
            return 0;
        return id;
    }
    Tema nuevo = t;
    nuevo.id = 0;
    return guardarTema(nuevo) ? nuevo.id : 0;
}

QString BaseDatos::carpetaCopiasServidor()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/copias");
}

QString BaseDatos::copiaSeguridad()
{
    const QFileInfo info(m_ruta);
    const QDir carpeta(m_servidor ? carpetaCopiasServidor() : info.absolutePath() + QStringLiteral("/copias"));
    if (!carpeta.mkpath(QStringLiteral("."))) {
        m_error = tr("No se puede crear la carpeta %1").arg(carpeta.absolutePath());
        return {};
    }
    const QString base = nombre() + QLatin1Char('_') + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HHmmss"));
    const QString extension = m_servidor || info.suffix().isEmpty() ? QStringLiteral("db") : info.suffix();
    QString destino = carpeta.filePath(QStringLiteral("%1.%2").arg(base, extension));
    for (int i = 2; QFileInfo::exists(destino); ++i)
        destino = carpeta.filePath(QStringLiteral("%1_%2.%3").arg(base).arg(i).arg(extension));
    if (m_servidor) {
        // La de un servidor, en un fichero SQLite de este ordenador.
        BaseDatos copia;
        if (!copia.abrir(destino) || !copiarEn(copia)) {
            if (m_error.isEmpty())
                m_error = copia.ultimoError();
            copia.cerrar();
            QFile::remove(destino);
            return {};
        }
        return destino;
    }
    // VACUUM INTO copia la base de datos entera y coherente aunque esté abierta (SQLite ≥ 3.27). No admite
    // transacción abierta ni que el destino exista.
    if (!ejecutar(QStringLiteral("VACUUM INTO ?"), {destino}))
        return {};
    return destino;
}

bool BaseDatos::vacio()
{
    QSqlQuery q = consultar(QStringLiteral("SELECT (SELECT COUNT(*) FROM temas) + (SELECT COUNT(*) FROM preguntas)"
                                           " + (SELECT COUNT(*) FROM examenes_registrados)"));
    return q.next() && q.value(0).toInt() == 0;
}

bool BaseDatos::copiarEn(BaseDatos &destino)
{
    m_error.clear();
    if (!abierta() || !destino.abierta()) {
        m_error = tr("El banco no está abierto.");
        return false;
    }
    if (!destino.vacio()) {
        m_error = tr("El banco de destino no está vacío: %1").arg(destino.descripcion());
        return false;
    }
    // Todo lo que se lee, de una vez (en un servidor, sin ver los cambios que hagan otros mientras tanto).
    Transaccion lectura(*this);
    if (m_servidor && lectura.exterior()
        && !ejecutar(QStringLiteral("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ, READ ONLY")))
        return false;
    Transaccion escritura(destino);
    for (const QString &tabla : kTablas) {
        // Las columnas que tienen los dos (las tablas son las mismas, pero por si uno es de otra versión).
        const QSqlRecord columnasDestino = destino.m_db.record(tabla);
        QSqlQuery q = consultar(QStringLiteral("SELECT * FROM %1").arg(tabla));
        if (!q.isActive())
            return false;
        QStringList columnas;
        QVector<int> indices;
        for (int i = 0; i < q.record().count(); ++i)
            if (columnasDestino.contains(q.record().fieldName(i))) {
                columnas << q.record().fieldName(i);
                indices << i;
            }
        QSqlQuery insertar(destino.m_db);
        const QString sql = QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)")
                                .arg(tabla, columnas.join(QStringLiteral(", ")),
                                     QStringList(columnas.size(), QStringLiteral("?")).join(QStringLiteral(", ")));
        if (!insertar.prepare(sql)) {
            m_error = insertar.lastError().text();
            return false;
        }
        const int clave = int(columnas.indexOf(QStringLiteral("clave")));
        while (q.next()) {
            if (tabla == QLatin1String("ajustes") && kAjustesDelSitio.contains(q.value(indices.at(clave)).toString()))
                continue;
            for (int i = 0; i < indices.size(); ++i)
                insertar.bindValue(i, q.value(indices.at(i)));
            if (!insertar.exec()) {
                m_error = tr("No se ha podido copiar la tabla %1: %2").arg(tabla, insertar.lastError().text());
                return false;
            }
        }
    }
    // En PostgreSQL, las claves que se numeran solas siguen por donde iban en el banco de origen.
    if (destino.m_servidor)
        for (const QString &tabla : kTablasConId)
            if (!destino.ejecutar(QStringLiteral("SELECT setval(pg_get_serial_sequence('%1', 'id'),"
                                                 " (SELECT COALESCE(MAX(id), 0) + 1 FROM %1), false)")
                                      .arg(tabla))) {
                m_error = destino.ultimoError();
                return false;
            }
    if (!escritura.confirmar()) {
        m_error = destino.ultimoError();
        return false;
    }
    lectura.confirmar();
    return true;
}

int BaseDatos::importarJson(const QString &ruta, bool reemplazar, QString *copia, ResumenVerificacion *verificacion)
{
    if (copia)
        copia->clear();
    ContenidoJson contenido;
    if (!leerJson(ruta, &contenido, &m_error))
        return -1;
    // Los temas del JSON que no dicen su título, su autor o la forma de su referencia se quedan con lo que tenía el
    // tema con su número (así un JSON con solo las preguntas nuevas de un tema no le borra nada).
    QHash<int, Tema> antes;
    for (const Tema &t : temas())
        antes.insert(t.numero, t);
    for (Tema &t : contenido.temas) {
        if (contenido.temasSinFormato.contains(t.numero))
            t.formatoReferencia = antes.value(t.numero).formatoReferencia;
        if (contenido.temasSinTitulo.contains(t.numero))
            t.titulo = antes.value(t.numero).titulo;
        if (contenido.temasSinAutor.contains(t.numero))
            t.autor = antes.value(t.numero).autor;
    }

    // La verificación. Si lo que se ve de la pregunta no ha cambiado, la que tenía en el banco, con las personas que
    // añada el JSON: importar nunca la quita, porque el JSON puede ser de antes de verificarla (uno exportado hace
    // tiempo, o de otra copia del banco). Si ha cambiado, o es nueva, la del JSON, si la dice.
    QHash<QString, Pregunta> enElBanco;   // código (T1-7a) -> pregunta
    for (const Pregunta &p : preguntas())
        enElBanco.insert(p.codigoCompleto(), p);
    ResumenVerificacion resumen;
    for (Pregunta &p : contenido.preguntas) {
        const auto it = enElBanco.constFind(p.codigoCompleto());
        const bool igual = it != enElBanco.constEnd() && it->mismoContenido(p);
        const bool antes = it != enElBanco.constEnd() && it->verificada;
        const bool diceQueNo = !contenido.sinVerificacion.contains(p.codigoCompleto()) && !p.verificada;
        if (p.verificada && (!antes || !igual || !std::all_of(p.verificadores.cbegin(), p.verificadores.cend(),
                                                              [&](const QString &n) { return it->verificadores.contains(n); })))
            ++resumen.anadidas;
        if (antes && igual) {
            resumen.conservadas += diceQueNo ? 1 : 0;
            QStringList juntas = it->verificadores;
            for (const QString &n : std::as_const(p.verificadores))
                if (!juntas.contains(n))
                    juntas << n;
            p.verificada = true;
            p.verificadores = juntas;
        } else if (antes && !p.verificada) {
            ++resumen.quitadas;   // ha cambiado: lo verificado era otro texto
        }
    }

    // Antes de tocar el banco, copia de seguridad (si tiene algo: las preguntas van con sus temas). Si la copia
    // falla, no se toca nada.
    QString rutaCopia;
    {
        bool hayTemas = true;
        {   // La consulta se cierra antes de la copia: VACUUM no admite sentencias a medias.
            QSqlQuery q = consultar(QStringLiteral("SELECT COUNT(*) FROM temas"));
            hayTemas = !(q.next() && q.value(0).toInt() == 0);
        }
        if (hayTemas) {
            rutaCopia = copiaSeguridad();
            if (rutaCopia.isEmpty()) {
                m_error = tr("No se ha podido guardar la copia de seguridad del banco, así que no se ha importado nada:\n%1").arg(m_error);
                return -1;
            }
        }
    }
    // Si la importación falla no cambia nada, y la copia sobra.
    const auto fallo = [&rutaCopia]() {
        if (!rutaCopia.isEmpty())
            QFile::remove(rutaCopia);
        return -1;
    };

    Transaccion transaccion(*this);
    if (reemplazar && !(ejecutar(QStringLiteral("DELETE FROM preguntas")) && ejecutar(QStringLiteral("DELETE FROM temas"))))
        return fallo();

    if (asignatura().isEmpty() && !contenido.asignatura.isEmpty() && !guardarAsignatura(contenido.asignatura))
        return fallo();
    // El idioma, como la asignatura: solo si el banco aún no lo dice.
    if (ajuste(QStringLiteral("idioma")).isEmpty() && !contenido.idioma.isEmpty() && !guardarIdioma(contenido.idioma))
        return fallo();
    // Los verificadores del JSON se añaden a los del banco (los de las preguntas, al guardarlas).
    for (const QString &nombre : std::as_const(contenido.verificadores))
        if (idVerificador(nombre) == 0)
            return fallo();
    QHash<int, int> idDelTema;   // número de tema -> id
    for (const Tema &t : std::as_const(contenido.temas)) {
        const int temaId = idTema(t, true);
        if (temaId == 0)
            return fallo();
        idDelTema.insert(t.numero, temaId);
    }
    int n = 0;
    for (Pregunta p : std::as_const(contenido.preguntas)) {
        p.temaId = idDelTema.value(p.temaNumero);
        // Si ya existe (mismo tema, número y variante) se actualiza.
        QSqlQuery q = consultar(QStringLiteral("SELECT id FROM preguntas WHERE tema_id = ? AND numero = ? AND variante = ?"),
                                {p.temaId, p.numero, p.variante});
        if (q.next())
            p.id = q.value(0).toInt();
        if (!guardarPregunta(p)) {
            m_error = tr("Tema %1, pregunta %2: %3").arg(p.temaNumero).arg(p.codigo(), m_error);
            return fallo();
        }
        ++n;
    }
    if (!transaccion.confirmar())
        return fallo();
    if (copia)
        *copia = rutaCopia;
    if (verificacion)
        *verificacion = resumen;
    return n;
}

int BaseDatos::importarVerificaciones(const QString &ruta, ResumenVerificacion *resumen, QString *copia)
{
    if (copia)
        copia->clear();
    ContenidoJson contenido;
    if (!leerJson(ruta, &contenido, &m_error))
        return -1;
    QHash<QString, Pregunta> enElBanco;   // código (T1-7a) -> pregunta
    for (const Pregunta &p : preguntas())
        enElBanco.insert(p.codigoCompleto(), p);
    ResumenVerificacion r;
    QVector<Pregunta> cambiadas;
    for (const Pregunta &p : std::as_const(contenido.preguntas)) {
        if (!p.verificada)
            continue;
        const auto it = enElBanco.constFind(p.codigoCompleto());
        if (it == enElBanco.constEnd()) {
            r.noEstan << p.codigoCompleto();
            continue;
        }
        if (!it->mismoContenido(p)) {   // lo verificado en el JSON es otro texto
            r.distintas << p.codigoCompleto();
            continue;
        }
        Pregunta q = *it;
        QStringList juntas = q.verificada ? q.verificadores : QStringList();
        bool algoNuevo = !q.verificada;
        for (const QString &n : p.verificadores)
            if (!juntas.contains(n)) {
                juntas << n;
                algoNuevo = true;
            }
        if (!algoNuevo) {
            ++r.yaEstaban;
            continue;
        }
        q.verificada = true;
        q.verificadores = juntas;
        cambiadas << q;
    }
    r.anadidas = int(cambiadas.size());
    QString rutaCopia;
    if (!cambiadas.isEmpty()) {
        rutaCopia = copiaSeguridad();
        if (rutaCopia.isEmpty()) {
            m_error = tr("No se ha podido guardar la copia de seguridad del banco, así que no se ha importado nada:\n%1").arg(m_error);
            return -1;
        }
        if (!guardarVerificaciones(cambiadas)) {
            QFile::remove(rutaCopia);   // no ha cambiado nada: sobra
            return -1;
        }
    }
    if (resumen)
        *resumen = r;
    if (copia)
        *copia = rutaCopia;
    return r.anadidas;
}

QString BaseDatos::claveDeCadaPersona(const QString &clave) const
{
    if (!m_servidor || !kAjustesDeCadaPersona.contains(clave))
        return {};
    return QStringLiteral("bancosEnServidores/%1/%2").arg(m_conexion.clave(), clave);
}

QString BaseDatos::ajuste(const QString &clave, const QString &porDefecto)
{
    const QString dePersona = claveDeCadaPersona(clave);
    if (!dePersona.isEmpty()) {
        QSettings s;
        if (s.contains(dePersona))
            return s.value(dePersona).toString();
        // El JSON enlazado de un banco de un servidor es el que cada persona tenga en su ordenador; los demás, mientras
        // no tenga los suyos, los del banco (los de antes de pasarlo al servidor).
        if (kAjustesDelSitio.contains(clave))
            return porDefecto;
    }
    QSqlQuery q = consultar(QStringLiteral("SELECT valor FROM ajustes WHERE clave = ?"), {clave});
    return q.next() ? q.value(0).toString() : porDefecto;
}

bool BaseDatos::guardarAjuste(const QString &clave, const QString &valor)
{
    const QString dePersona = claveDeCadaPersona(clave);
    if (!dePersona.isEmpty()) {
        QSettings().setValue(dePersona, valor);
        return true;
    }
    return ejecutar(QStringLiteral("INSERT INTO ajustes (clave, valor) VALUES (?, ?)"
                                   " ON CONFLICT (clave) DO UPDATE SET valor = excluded.valor"),
                    {clave, valor});
}

QString BaseDatos::asignatura()
{
    return ajuste(QStringLiteral("asignatura"));
}

bool BaseDatos::guardarAsignatura(const QString &nombre)
{
    return guardarAjuste(QStringLiteral("asignatura"), nombre.trimmed());
}

QString BaseDatos::idioma()
{
    return ajuste(QStringLiteral("idioma"), QStringLiteral("es"));
}

bool BaseDatos::guardarIdioma(const QString &codigo)
{
    return guardarAjuste(QStringLiteral("idioma"), codigo);
}

QVector<Reparto> BaseDatos::repartos()
{
    // [{"nombre": "T1–T4", "preguntas": {"1": 3, "2": 2, "3": 3, "4": 2}}, …]
    QVector<Reparto> res;
    for (const QJsonValue &v : QJsonDocument::fromJson(ajuste(QStringLiteral("repartos")).toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        res.append({o.value(QStringLiteral("nombre")).toString(), repartoDeJson(o.value(QStringLiteral("preguntas")).toObject())});
    }
    return res;
}

bool BaseDatos::guardarRepartos(const QVector<Reparto> &repartos)
{
    QJsonArray a;
    for (const Reparto &r : repartos)
        a.append(QJsonObject{{QStringLiteral("nombre"), r.nombre}, {QStringLiteral("preguntas"), repartoAJson(r.preguntas)}});
    return guardarAjuste(QStringLiteral("repartos"), QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
}

QMap<int, int> BaseDatos::ultimoReparto()
{
    return repartoDeJson(QJsonDocument::fromJson(ajuste(QStringLiteral("reparto")).toUtf8()).object());
}

bool BaseDatos::guardarUltimoReparto(const QMap<int, int> &reparto)
{
    return guardarAjuste(QStringLiteral("reparto"), QString::fromUtf8(QJsonDocument(repartoAJson(reparto)).toJson(QJsonDocument::Compact)));
}

QVariantMap BaseDatos::opciones()
{
    // {"examen/numRecientes": 3, "examenes/nombres": ["Nacional Original", …], …}
    return QJsonDocument::fromJson(ajuste(QStringLiteral("opciones")).toUtf8()).object().toVariantMap();
}

bool BaseDatos::guardarOpciones(const QVariantMap &opciones)
{
    return guardarAjuste(QStringLiteral("opciones"),
                         QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(opciones)).toJson(QJsonDocument::Compact)));
}

QString BaseDatos::jsonEnlazado()
{
    const QString guardada = ajuste(QStringLiteral("json_enlazado"));
    if (guardada.isEmpty())
        return {};
    // Relativa a la carpeta del fichero del banco; la de un banco de un servidor, entera.
    return QDir::cleanPath(QDir(carpeta()).absoluteFilePath(guardada));
}

bool BaseDatos::enlazarJson(const QString &ruta)
{
    const QString absoluta = QFileInfo(ruta).absoluteFilePath();
    return guardarAjuste(QStringLiteral("json_enlazado"),
                         m_servidor ? absoluta : QDir(QFileInfo(m_ruta).absolutePath()).relativeFilePath(absoluta));
}

bool BaseDatos::jsonAutomatico()
{
    return ajuste(QStringLiteral("json_automatico")) == QLatin1String("1");
}

bool BaseDatos::fijarJsonAutomatico(bool automatico)
{
    return guardarAjuste(QStringLiteral("json_automatico"), automatico ? QStringLiteral("1") : QStringLiteral("0"));
}

QStringList BaseDatos::diferenciasConJson(const QString &ruta)
{
    ContenidoJson json;
    QString error;
    if (!leerJson(ruta, &json, &error))
        return {error};

    // «3 preguntas distintas: T1-7, T2-3a, T4-1» (como mucho ocho códigos; luego, puntos suspensivos).
    auto linea = [](const QStringList &codigos, const QString &singular, const QString &plural) {
        if (codigos.isEmpty())
            return QString();
        QStringList muestra = codigos.mid(0, 8);
        if (codigos.size() > 8)
            muestra << QStringLiteral("…");
        return QStringLiteral("%1 %2: %3").arg(codigos.size()).arg(codigos.size() == 1 ? singular : plural, muestra.join(QStringLiteral(", ")));
    };
    QStringList diferencias;

    // Las preguntas del JSON que no dicen si están verificadas cuentan con la verificación del banco: no es una
    // diferencia (como al importarlas, que la conservan).
    QHash<QString, Pregunta> delJson;   // código completo -> pregunta
    for (const Pregunta &p : std::as_const(json.preguntas))
        delJson.insert(p.codigoCompleto(), p);
    QStringList distintas, soloBd, soloJson;
    for (const Pregunta &p : preguntas()) {
        const QString codigo = p.codigoCompleto();
        if (!delJson.contains(codigo)) {
            soloBd << codigo;
            continue;
        }
        Pregunta enJson = delJson.take(codigo);
        if (json.sinVerificacion.contains(codigo)) {
            enJson.verificada = p.verificada;
            enJson.verificadores = p.verificadores;
        }
        if (huella(enJson) != huella(p))
            distintas << codigo;
    }
    QHash<QString, QString> huellasJson;   // las que quedan, solo en el JSON
    for (auto it = delJson.cbegin(); it != delJson.cend(); ++it)
        huellasJson.insert(it.key(), QString());
    soloJson = huellasJson.keys();
    std::sort(soloJson.begin(), soloJson.end());
    diferencias << linea(distintas, tr("pregunta distinta"), tr("preguntas distintas"))
                << linea(soloBd, tr("pregunta solo en la base de datos"), tr("preguntas solo en la base de datos"))
                << linea(soloJson, tr("pregunta solo en el JSON"), tr("preguntas solo en el JSON"));

    QHash<int, Tema> temasDelJson;   // número -> tema
    for (const Tema &t : std::as_const(json.temas))
        temasDelJson.insert(t.numero, t);
    QStringList temasDistintos, temasSoloBd, temasSoloJson;
    for (const Tema &t : temas()) {
        const QString codigo = QStringLiteral("T%1").arg(t.numero);
        if (!temasDelJson.contains(t.numero)) {
            temasSoloBd << codigo;
            continue;
        }
        Tema temaJson = temasDelJson.take(t.numero);
        if (json.temasSinFormato.contains(t.numero))
            temaJson.formatoReferencia = t.formatoReferencia;
        if (huella(temaJson) != huella(t))
            temasDistintos << codigo;
    }
    QList<int> numerosSoloJson = temasDelJson.keys();
    std::sort(numerosSoloJson.begin(), numerosSoloJson.end());
    for (int numero : numerosSoloJson)
        temasSoloJson << QStringLiteral("T%1").arg(numero);
    diferencias << linea(temasDistintos, tr("tema con otro título, autor o forma de la referencia"),
                         tr("temas con otro título, autor o forma de la referencia"))
                << linea(temasSoloBd, tr("tema solo en la base de datos"), tr("temas solo en la base de datos"))
                << linea(temasSoloJson, tr("tema solo en el JSON"), tr("temas solo en el JSON"));
    if (json.diceAsignatura && json.asignatura != asignatura())
        diferencias << (json.asignatura.isEmpty() ? tr("En el JSON la asignatura no tiene nombre")
                                                  : tr("La asignatura tiene otro nombre en el JSON: «%1»").arg(json.asignatura));
    if (!json.idioma.isEmpty() && json.idioma != idioma())
        //: %1 es el código del idioma de los exámenes que dice el JSON («es», «en»…).
        diferencias << tr("Los exámenes están en otro idioma en el JSON: «%1»").arg(json.idioma);
    diferencias.removeAll(QString());
    return diferencias;
}

bool BaseDatos::exportarJson(const QString &ruta)
{
    // Si no se puede leer (con un servidor, se ha perdido la conexión), no se escribe un JSON sin preguntas.
    bool leidas = false, leidos = false;
    const QVector<Pregunta> todas = preguntas(&leidas);
    const QVector<Tema> todos = temas(&leidos);
    if (!leidas || !leidos)
        return false;
    QJsonArray jtemas;
    for (const Tema &t : todos) {
        QJsonArray jpreguntas;
        for (const Pregunta &p : todas)
            if (p.temaId == t.id)
                jpreguntas.append(preguntaAJson(p));
        QJsonObject jt;
        jt[QStringLiteral("numero")] = t.numero;
        jt[QStringLiteral("titulo")] = t.titulo;
        jt[QStringLiteral("autor")] = t.autor;
        jt[QStringLiteral("formato_referencia")] = t.formatoReferencia;
        jt[QStringLiteral("preguntas")] = jpreguntas;
        jtemas.append(jt);
    }
    QJsonObject raiz;
    raiz[QStringLiteral("$schema")] = QLatin1String(ComprobadorJson::kEsquema);
    raiz[QStringLiteral("asignatura")] = asignatura();
    raiz[QStringLiteral("idioma")] = idioma();
    if (!verificadores().isEmpty())
        raiz[QStringLiteral("verificadores")] = QJsonArray::fromStringList(verificadores());
    raiz[QStringLiteral("temas")] = jtemas;

    QFile f(ruta);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(raiz).toJson(QJsonDocument::Indented));
    return true;
}

// ---------------------------------------------------------------------------------------------
// Historial de convocatorias

bool BaseDatos::registrarExamenes(const QVector<Modelo> &modelos, const DatosConvocatoria &datos, quint32 semilla,
                                  const QStringList &sustituidos)
{
    const QString ahora = QDateTime::currentDateTime().toString(Qt::ISODate);
    Transaccion transaccion(*this);
    for (const QString &nombre : sustituidos)
        if (!ejecutar(QStringLiteral("DELETE FROM examenes_registrados WHERE anio = ? AND convocatoria = ? AND nombre = ?"),
                      {datos.anio, texto(datos.convocatoria), texto(nombre)}))
            return false;
    for (const Modelo &m : modelos) {
        int examenId = 0;
        if (!ejecutar(QStringLiteral("DELETE FROM examenes_registrados WHERE anio = ? AND convocatoria = ? AND nombre = ?"),
                      {datos.anio, texto(datos.convocatoria), texto(m.nombre)})
            || !ejecutar(QStringLiteral("INSERT INTO examenes_registrados (anio, convocatoria, nombre, registrado, semilla,"
                                        " asignatura, instrucciones, duracion, puntos_acierto, puntos_fallo, version,"
                                        " barajadas, cambiadas) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                         {datos.anio, texto(datos.convocatoria), texto(m.nombre), ahora, qint64(semilla), texto(datos.asignatura),
                          texto(datos.instrucciones), 0 /* duracion: columna antigua, ya sin uso */, datos.puntosAcierto, datos.puntosFallo,
                          texto(m.version), m.barajadas ? 1 : 0, datos.cambiadosAMano ? 1 : 0},
                         &examenId))
            return false;
        for (int i = 0; i < m.preguntas.size(); ++i) {
            const PreguntaExamen &pe = m.preguntas.at(i);
            QJsonObject jp = preguntaAJson(pe.pregunta);
            jp[QStringLiteral("id")] = pe.pregunta.id;
            jp[QStringLiteral("tema")] = pe.pregunta.temaNumero;
            QString orden;
            for (int k : pe.orden)
                orden += QString::number(k);
            if (!ejecutar(QStringLiteral("INSERT INTO preguntas_registradas (examen_id, posicion, codigo, orden, pregunta) VALUES (?,?,?,?,?)"),
                          {examenId, i, pe.pregunta.codigoCompleto(), orden,
                           QString::fromUtf8(QJsonDocument(jp).toJson(QJsonDocument::Compact))}))
                return false;
        }
    }
    return transaccion.confirmar();
}

QVector<ExamenRegistrado> BaseDatos::examenesRegistrados()
{
    QVector<ExamenRegistrado> res;
    QHash<ClaveConvocatoria, int> ultimoId;
    QSqlQuery q = consultar(QStringLiteral(
        "SELECT e.id, e.nombre, e.registrado, e.semilla, e.anio, e.convocatoria, e.asignatura, e.instrucciones,"
        " e.puntos_acierto, e.puntos_fallo,"
        " (SELECT COUNT(*) FROM preguntas_registradas p WHERE p.examen_id = e.id), e.version, e.cambiadas"
        " FROM examenes_registrados e ORDER BY e.id"));
    while (q.next()) {
        ExamenRegistrado e;
        e.id = q.value(0).toInt();
        e.nombre = q.value(1).toString();
        e.registrado = QDateTime::fromString(q.value(2).toString(), Qt::ISODate);
        e.semilla = quint32(q.value(3).toLongLong());
        e.datos.anio = q.value(4).toInt();
        e.datos.convocatoria = q.value(5).toString();
        e.datos.asignatura = q.value(6).toString();
        e.datos.instrucciones = q.value(7).toString();
        e.datos.puntosAcierto = q.value(8).toDouble();
        e.datos.puntosFallo = q.value(9).toDouble();
        e.numPreguntas = q.value(10).toInt();
        e.version = q.value(11).toString();
        e.datos.cambiadosAMano = q.value(12).toBool();
        ultimoId[ClaveConvocatoria(e.datos.anio, e.datos.convocatoria)] = e.id;
        res.append(e);
    }

    // Las convocatorias, de la más reciente a la más antigua; dentro de cada una, los exámenes en el orden en que
    // se registraron.
    QList<ClaveConvocatoria> orden = ultimoId.keys();
    ordenarConvocatorias(orden, ultimoId);
    std::stable_sort(res.begin(), res.end(), [&](const ExamenRegistrado &a, const ExamenRegistrado &b) {
        return orden.indexOf(ClaveConvocatoria(a.datos.anio, a.datos.convocatoria))
             < orden.indexOf(ClaveConvocatoria(b.datos.anio, b.datos.convocatoria));
    });
    return res;
}

Modelo BaseDatos::modeloRegistrado(int examenId)
{
    Modelo m;
    QSqlQuery q = consultar(QStringLiteral("SELECT nombre, version, barajadas FROM examenes_registrados WHERE id = ?"),
                            {examenId});
    if (q.next()) {
        m.nombre = q.value(0).toString();
        m.barajadas = q.value(2).toBool();
        // El nombre de una versión es el del examen de la lista y su etiqueta: «Nacional Original B».
        const QString version = q.value(1).toString();
        if (!version.isEmpty() && m.nombre.endsWith(QLatin1Char(' ') + version)) {
            m.version = version;
            m.base = m.nombre.chopped(version.size() + 1);
        }
    }
    q = consultar(QStringLiteral("SELECT orden, pregunta FROM preguntas_registradas WHERE examen_id = ? ORDER BY posicion"), {examenId});
    while (q.next()) {
        const QJsonObject jp = QJsonDocument::fromJson(q.value(1).toString().toUtf8()).object();
        PreguntaExamen pe;
        pe.pregunta = preguntaDeJson(jp);
        pe.pregunta.id = jp.value(QStringLiteral("id")).toInt();
        pe.pregunta.temaNumero = jp.value(QStringLiteral("tema")).toInt();
        const QString orden = q.value(0).toString();
        for (int k = 0; k < 4 && k < orden.size(); ++k)
            pe.orden[k] = qBound(0, orden.at(k).digitValue(), 3);
        m.preguntas.append(pe);
    }
    return m;
}

bool BaseDatos::borrarExamenRegistrado(int examenId)
{
    return ejecutar(QStringLiteral("DELETE FROM examenes_registrados WHERE id = ?"), {examenId});
}

QHash<QString, int> BaseDatos::usoReciente(int cuantas, int anio, const QString &convocatoria, const QStringList &excluidos)
{
    struct Uso
    {
        QString codigo;
        ClaveConvocatoria convocatoria;
    };
    QVector<Uso> usos;
    QHash<ClaveConvocatoria, int> ultimoId;
    QSqlQuery q = consultar(QStringLiteral(
        "SELECT p.codigo, e.anio, e.convocatoria, e.nombre, e.id"
        " FROM preguntas_registradas p JOIN examenes_registrados e ON e.id = p.examen_id"));
    while (q.next()) {
        const ClaveConvocatoria clave(q.value(1).toInt(), q.value(2).toString());
        if (clave == ClaveConvocatoria(anio, convocatoria) && excluidos.contains(q.value(3).toString()))
            continue;
        ultimoId[clave] = qMax(ultimoId.value(clave), q.value(4).toInt());
        usos.append({q.value(0).toString(), clave});
    }

    QList<ClaveConvocatoria> orden = ultimoId.keys();
    ordenarConvocatorias(orden, ultimoId);
    QHash<ClaveConvocatoria, int> antiguedad;
    for (int i = 0; i < qMin(cuantas, int(orden.size())); ++i)
        antiguedad.insert(orden.at(i), i + 1);

    QHash<QString, int> res;
    for (const Uso &u : std::as_const(usos)) {
        const int a = antiguedad.value(u.convocatoria);
        if (a > 0 && (!res.contains(u.codigo) || a < res.value(u.codigo)))
            res.insert(u.codigo, a);
    }
    return res;
}

QHash<QString, SalidaAnterior> BaseDatos::salidasAnteriores(int anio, const QString &convocatoria,
                                                           const QStringList &excluidos)
{
    QHash<QString, SalidaAnterior> salidas;
    // examenesRegistrados() los da de la convocatoria más reciente a la más antigua.
    for (const ExamenRegistrado &e : examenesRegistrados()) {
        if (e.datos.anio == anio && e.datos.convocatoria == convocatoria && excluidos.contains(e.nombre))
            continue;
        const QVector<PreguntaExamen> preguntas = modeloRegistrado(e.id).preguntas;
        // El código, el de la columna, que se renumera con los temas (guardarTemas()); el de la copia de la pregunta
        // es el de cuando salió.
        QSqlQuery q = consultar(QStringLiteral("SELECT codigo FROM preguntas_registradas WHERE examen_id = ? ORDER BY posicion"),
                                {e.id});
        for (int i = 0; q.next() && i < preguntas.size(); ++i) {
            SalidaAnterior &s = salidas[q.value(0).toString()];
            if (s.letras.isEmpty())
                s.convocatoria = e.datos.convocatoriaYAnio();
            s.letras << preguntas.at(i).correcta();
            s.convocatorias << e.datos.convocatoriaYAnio();
        }
    }
    return salidas;
}

QStringList BaseDatos::usosDe(const QString &codigo)
{
    QStringList res;
    QSqlQuery q = consultar(QStringLiteral("SELECT e.convocatoria, e.anio, e.nombre FROM preguntas_registradas p"
                                           " JOIN examenes_registrados e ON e.id = p.examen_id"
                                           " WHERE p.codigo = ? ORDER BY e.anio DESC, e.id DESC"),
                            {codigo});
    while (q.next())
        res << QStringLiteral("%1 %2 · %3").arg(q.value(0).toString()).arg(q.value(1).toInt()).arg(q.value(2).toString());
    return res;
}
