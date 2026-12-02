// Bancos en un servidor PostgreSQL, para varias personas a la vez: lo mismo que con un fichero SQLite, las revisiones
// que detectan los cambios de otra persona, los avisos de cambios, la reconexión, la copia de un banco entre fichero y
// servidor, los ajustes de cada persona y el fichero de contraseñas.
//
// Las que necesitan un servidor se saltan si no se indica uno de pruebas en PRUEBAS_POSTGRESQL, con un usuario que
// pueda crear bases de datos (cada prueba crea la suya y la borra al acabar); la contraseña, en PGPASSWORD. Por ejemplo,
// con Docker (ver README):
//   docker run -d --name pg-pruebas -e POSTGRES_USER=pruebas -e POSTGRES_PASSWORD=pruebas -p 127.0.0.1:55432:5432 postgres:17
//   PRUEBAS_POSTGRESQL='postgresql://pruebas@127.0.0.1:55432/pruebas?sslmode=disable' PGPASSWORD=pruebas ctest ...

#include "basedatos.h"
#include "datos_prueba.h"
#include "dialogoconexion.h"
#include "generador.h"
#include "servidor.h"
#include "ventanaprincipal.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTableView>
#include <QTemporaryDir>
#include <QtTest>

namespace {

// En cada cuadro modal que se abra, pulsa el siguiente botón de 'botones' (con ese texto) y apunta en 'textos' el texto
// del cuadro (su título, si no es un QMessageBox).
void responderEnOrden(const QStringList &botones, QStringList *textos)
{
    if (botones.isEmpty())
        return;
    QTimer::singleShot(100, [=] {
        QWidget *w = QApplication::activeModalWidget();
        if (!w)
            return;
        auto *mb = qobject_cast<QMessageBox *>(w);
        *textos << (mb ? mb->text() : w->windowTitle());
        responderEnOrden(botones.mid(1), textos);
        for (QAbstractButton *b : w->findChildren<QAbstractButton *>())
            if (b->text() == botones.first() && b->isEnabled()) {
                b->click();
                break;
            }
    });
}

} // namespace

class PruebaServidor : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_servidor;           // PRUEBAS_POSTGRESQL
    QStringList m_creadas;        // las bases de datos de las pruebas, para borrarlas al acabar
    int m_contador = 0;

    // Una conexión directa con el servidor de pruebas, para lo que el programa no hace (crear bases de datos, cortar
    // conexiones).
    QSqlDatabase administracion()
    {
        const QString nombre = QStringLiteral("administracion");
        if (QSqlDatabase::contains(nombre))
            return QSqlDatabase::database(nombre);
        const Conexion c = Conexion::deDireccion(m_servidor);
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QPSQL"), nombre);
        db.setHostName(c.servidor);
        db.setPort(c.puerto);
        db.setDatabaseName(c.baseDatos);
        db.setUserName(c.usuario);
        db.setConnectOptions(QStringLiteral("sslmode=%1").arg(c.cifrado));
        db.open();
        return db;
    }

    // La dirección de una base de datos nueva y vacía en el servidor de pruebas.
    QString baseNueva()
    {
        const QString nombre = QStringLiteral("prueba_generador_%1_%2").arg(QRandomGenerator::global()->bounded(1000000)).arg(++m_contador);
        QSqlQuery q(administracion());
        if (!q.exec(QStringLiteral("CREATE DATABASE %1").arg(nombre)))
            qWarning() << q.lastError().text();
        m_creadas << nombre;
        Conexion c = Conexion::deDireccion(m_servidor);
        c.baseDatos = nombre;
        return c.direccion();
    }

    // Corta desde el servidor las conexiones con una base de datos (como si se reiniciase o se cortase la red).
    bool cortarConexiones(const QString &direccion)
    {
        QSqlQuery q(administracion());
        return q.exec(QStringLiteral("SELECT pg_terminate_backend(pid) FROM pg_stat_activity WHERE datname = '%1'"
                                     " AND pid <> pg_backend_pid()")
                          .arg(Conexion::deDireccion(direccion).baseDatos));
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("PruebasGeneradorExamenes"));
        QCoreApplication::setApplicationName(QStringLiteral("prueba_servidor"));
        QSettings().clear();
        QVERIFY(m_dir.isValid());
        m_servidor = qEnvironmentVariable("PRUEBAS_POSTGRESQL");
        if (!m_servidor.isEmpty()) {
            // Si se ha pedido probar con un servidor, que falte el controlador es un fallo, no un motivo para saltarlas.
            QVERIFY2(Servidor::disponible(), "Falta el controlador QPSQL de Qt (en Debian, el paquete libqt6sql6-psql)");
            QVERIFY2(administracion().isOpen(), qPrintable(administracion().lastError().text()));
        }
    }

    void cleanupTestCase()
    {
        if (m_servidor.isEmpty())
            return;
        for (const QString &nombre : std::as_const(m_creadas)) {
            QSqlQuery q(administracion());
            q.exec(QStringLiteral("DROP DATABASE IF EXISTS %1 WITH (FORCE)").arg(nombre));
        }
        QSqlDatabase::database(QStringLiteral("administracion")).close();
    }

    void init()
    {
        const bool sinServidor = QByteArray(QTest::currentTestFunction()).startsWith("sinServidor");
        if (!sinServidor && m_servidor.isEmpty())
            QSKIP("Sin servidor de pruebas (PRUEBAS_POSTGRESQL)");
    }

    // ---- Sin servidor

    void sinServidor_direccion()
    {
        Conexion c;
        c.servidor = QStringLiteral("servidor.ejemplo.es");
        c.puerto = 6543;
        c.baseDatos = QStringLiteral("banco_inventado");
        c.usuario = QStringLiteral("persona.uno");
        c.cifrado = QStringLiteral("require");
        QVERIFY(c.valida());
        const QString direccion = c.direccion();
        QCOMPARE(direccion, QStringLiteral("postgresql://persona.uno@servidor.ejemplo.es:6543/banco_inventado?sslmode=require"));
        QVERIFY(Conexion::esDireccion(direccion));
        QVERIFY(Conexion::deDireccion(direccion) == c);
        // Sin puerto ni cifrado: los de siempre.
        const Conexion d = Conexion::deDireccion(QStringLiteral("postgresql://alguien@otro/base"));
        QVERIFY(d.valida());
        QCOMPARE(d.puerto, 5432);
        QCOMPARE(d.cifrado, QStringLiteral("prefer"));
        // Una ruta de fichero no es una dirección; una dirección sin base de datos o sin usuario no vale.
        QVERIFY(!Conexion::esDireccion(QStringLiteral("/home/alguien/preguntas.db")));
        QVERIFY(!Conexion::deDireccion(QStringLiteral("/home/alguien/preguntas.db")).valida());
        QVERIFY(!Conexion::deDireccion(QStringLiteral("postgresql://alguien@otro/")).valida());
        QVERIFY(!Conexion::deDireccion(QStringLiteral("postgresql://otro/base")).valida());
        // La clave de la configuración no tiene barras, que la partirían en grupos.
        QVERIFY(!c.clave().contains(u'/'));
    }

    void sinServidor_ficheroDeContrasenas()
    {
        const QString fichero = m_dir.filePath(QStringLiteral("pgpass"));
        qputenv("PGPASSFILE", fichero.toLocal8Bit());
        QCOMPARE(Servidor::ficheroContrasenas(), fichero);
        QFile otro(fichero);
        QVERIFY(otro.open(QIODevice::WriteOnly));
        otro.write("otro.servidor:5432:*:alguien:secreto\n");
        otro.close();

        Conexion c = Conexion::deDireccion(QStringLiteral("postgresql://per:sona@servidor:5432/ba:se"));
        c.usuario = QStringLiteral("per:sona");
        QVERIFY(!Servidor::hayContrasenaRecordada(c));
        QVERIFY(Servidor::recordarContrasena(c, QStringLiteral("con:tra\\seña")));
        QVERIFY(Servidor::hayContrasenaRecordada(c));
        // Otra vez, con otra: no se repite la línea.
        QVERIFY(Servidor::recordarContrasena(c, QStringLiteral("otra")));
        // En modo texto, como lo escribe el programa: en Windows, con CRLF al final de cada línea (libpq lo entiende).
        QFile f(fichero);
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString contenido = QString::fromUtf8(f.readAll());
        f.close();
        QCOMPARE(contenido, QStringLiteral("otro.servidor:5432:*:alguien:secreto\nservidor:5432:ba\\:se:per\\:sona:otra\n"));
#ifndef Q_OS_WIN
        // libpq no usa el fichero si lo pueden leer otros.
        QCOMPARE(QFileInfo(fichero).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther), QFileDevice::Permissions());
#endif
        QVERIFY(Servidor::olvidarContrasena(c));
        QVERIFY(!Servidor::hayContrasenaRecordada(c));
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        QCOMPARE(QString::fromUtf8(f.readAll()), QStringLiteral("otro.servidor:5432:*:alguien:secreto\n"));
        f.close();
        qunsetenv("PGPASSFILE");
    }

    // ---- Con servidor

    void abrirCreaLasTablas()
    {
        const QString direccion = baseNueva();
        BaseDatos bd;
        QVERIFY2(bd.abrir(direccion), qPrintable(bd.ultimoError()));
        QVERIFY(bd.esServidor());
        QCOMPARE(bd.ruta(), direccion);
        QVERIFY(bd.vacio());
        QVERIFY(bd.temas().isEmpty());
        QCOMPARE(bd.nombre(), Conexion::deDireccion(direccion).baseDatos);
        bd.cerrar();
        // La segunda vez ya están: no se tocan.
        QVERIFY2(bd.abrir(direccion), qPrintable(bd.ultimoError()));
        QVERIFY(bd.vacio());
    }

    void contrasenaEquivocada()
    {
        BaseDatos bd;
        QVERIFY(!bd.abrir(m_servidor, QStringLiteral("no es la contraseña")));
        QVERIFY(!bd.abierta());
        QVERIFY(!bd.ultimoError().isEmpty());
    }

    // Lo mismo, con un servidor que con un fichero.
    void igualQueConUnFichero()
    {
        BaseDatos fichero, servidor;
        QVERIFY(fichero.abrir(m_dir.filePath(QStringLiteral("igual.db"))));
        QVERIFY2(servidor.abrir(baseNueva()), qPrintable(servidor.ultimoError()));
        QVERIFY2(llenarDeTodo(fichero), qPrintable(fichero.ultimoError()));
        QVERIFY2(llenarDeTodo(servidor), qPrintable(servidor.ultimoError()));
        QCOMPARE(volcado(servidor, false), volcado(fichero, false));   // llenados por separado: sin las fechas
        QCOMPARE(servidor.examenesRegistrados().first().semilla, 4000000000u);
        // El JSON, igual.
        const QString jsonFichero = m_dir.filePath(QStringLiteral("igual_fichero.json"));
        const QString jsonServidor = m_dir.filePath(QStringLiteral("igual_servidor.json"));
        QVERIFY(fichero.exportarJson(jsonFichero));
        QVERIFY(servidor.exportarJson(jsonServidor));
        QFile a(jsonFichero), b(jsonServidor);
        QVERIFY(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
        QCOMPARE(b.readAll(), a.readAll());
        QVERIFY(servidor.diferenciasConJson(jsonFichero).isEmpty());
    }

    void codigoRepetidoYTodasONinguna()
    {
        BaseDatos bd;
        QVERIFY(bd.abrir(baseNueva()));
        QVERIFY(llenarBaseDatos(bd, 2, bancoInventado(2, 3)));
        Pregunta repetida = bd.preguntas().first();
        repetida.id = 0;
        QVERIFY(!bd.guardarPregunta(repetida));
        QVERIFY2(bd.ultimoError().contains(QStringLiteral("Ya existe una pregunta")), qPrintable(bd.ultimoError()));
        // Varias de una vez: si falla una, ninguna.
        Pregunta nueva = repetida;
        nueva.numero = 50;
        QVector<Pregunta> varias{nueva, repetida};
        const int antes = int(bd.preguntas().size());
        QVERIFY(!bd.guardarPreguntas(varias));
        QCOMPARE(bd.preguntas().size(), antes);
        QCOMPARE(varias.first().id, 0);
        // Y la conexión sigue sirviendo.
        QVERIFY(bd.guardarPregunta(nueva));
        QCOMPARE(bd.preguntas().size(), antes + 1);
    }

    void temasIntercambiados()
    {
        BaseDatos bd;
        QVERIFY(bd.abrir(baseNueva()));
        QVERIFY(llenarBaseDatos(bd, 3, bancoInventado(3, 7)));
        QVector<Tema> temas = bd.temas();
        std::swap(temas[0].numero, temas[2].numero);
        QVERIFY2(bd.guardarTemas(temas, {}), qPrintable(bd.ultimoError()));
        Pregunta pseudo;
        for (const Pregunta &p : bd.preguntas())
            if (!p.pseudoCon.isEmpty())
                pseudo = p;
        // La T3-5 era pseudorrepetida con la T1-7: ahora es la T1-5, con la T3-7.
        QCOMPARE(pseudo.codigoCompleto(), QStringLiteral("T1-5"));
        QCOMPARE(pseudo.pseudoCon, QStringLiteral("T3-7"));
    }

    // Lo que otra persona ha cambiado mientras tanto no se pisa.
    void cambiosDeOtraPersona()
    {
        const QString direccion = baseNueva();
        BaseDatos una, otra;
        QVERIFY(una.abrir(direccion));
        QVERIFY(otra.abrir(direccion));
        QVERIFY(llenarBaseDatos(una, 2, bancoInventado(2, 3)));
        Pregunta deUna = una.preguntas().first();
        Pregunta deOtra = otra.preguntas().first();
        QCOMPARE(deUna.revision, deOtra.revision);
        QVERIFY(deUna.revision > 0);

        deOtra.enunciado = QStringLiteral("Cambiado por otra persona:");
        QVERIFY(otra.guardarPregunta(deOtra));
        QCOMPARE(deOtra.revision, deUna.revision + 1);
        deUna.notas = QStringLiteral("Nota de una persona.");
        QVERIFY(!una.guardarPregunta(deUna));
        QVERIFY(una.conflicto());
        Pregunta ahora;
        QVERIFY(una.pregunta(deUna.id, &ahora));
        QCOMPARE(ahora.enunciado, QStringLiteral("Cambiado por otra persona:"));
        QVERIFY(ahora.notas.isEmpty());
        // Con la revisión de ahora, sí (es lo que hace «Guardar la mía de todas formas»).
        deUna.revision = ahora.revision;
        QVERIFY(una.guardarPregunta(deUna));
        QVERIFY(!una.conflicto());

        // La verificación de una pregunta que ha cambiado desde que se leyó tampoco se guarda.
        Pregunta aVerificar = otra.preguntas().at(1);
        Pregunta cambiada = una.preguntas().at(1);
        cambiada.correcta = (cambiada.correcta + 1) % 4;
        QVERIFY(una.guardarPregunta(cambiada));
        aVerificar.verificada = true;
        aVerificar.verificadores = {QStringLiteral("Persona Dos")};
        QVERIFY(!otra.guardarVerificacion(aVerificar));
        QVERIFY(otra.conflicto());
        QVERIFY(otra.ultimoError().contains(aVerificar.codigoCompleto()));
        QVERIFY(!otra.preguntas().at(1).verificada);
        // Leída de nuevo, sí.
        QVERIFY(otra.pregunta(aVerificar.id, &aVerificar));
        aVerificar.verificada = true;
        aVerificar.verificadores = {QStringLiteral("Persona Dos")};
        QVERIFY(otra.guardarVerificacion(aVerificar));
        QCOMPARE(una.preguntas().at(1).verificadores, QStringList{QStringLiteral("Persona Dos")});

        // Ni una pregunta que otra persona ha borrado.
        Pregunta borrada = una.preguntas().at(2);
        QVERIFY(otra.borrarPregunta(borrada.id));
        borrada.notas = QStringLiteral("Ya no está.");
        QVERIFY(!una.guardarPregunta(borrada));
        QVERIFY(una.conflicto());
        QVERIFY(!una.pregunta(borrada.id, &ahora));
    }

    // Los cambios de otra conexión avisan; los propios, no.
    void avisosDeCambios()
    {
        const QString direccion = baseNueva();
        BaseDatos una, otra;
        int avisos = 0;
        QObject contexto;
        una.avisarDeCambios(&contexto, [&avisos]() { ++avisos; });
        QVERIFY(una.abrir(direccion));
        QVERIFY(otra.abrir(direccion));
        QVERIFY(llenarBaseDatos(una, 1, bancoInventado(1, 2)));
        QTest::qWait(300);
        QCOMPARE(avisos, 0);
        Pregunta p = otra.preguntas().first();
        p.notas = QStringLiteral("Cambio de la otra conexión.");
        QVERIFY(otra.guardarPregunta(p));
        QTRY_VERIFY(avisos > 0);
        // Al volver a conectar avisa, por si se ha perdido algún cambio mientras tanto, y sigue suscrita.
        QVERIFY(cortarConexiones(direccion));
        avisos = 0;
        QCOMPARE(una.temas().size(), 1);   // vuelve a conectar
        QTRY_VERIFY(avisos > 0);
        QTest::qWait(300);
        avisos = 0;
        QVERIFY(otra.guardarAsignatura(QStringLiteral("Otro nombre")));   // la otra también vuelve a conectar
        QTRY_VERIFY(avisos > 0);
    }

    // Si el servidor corta la conexión (se reinicia, se cae la red), se vuelve a conectar sin que se note.
    void reconexion()
    {
        const QString direccion = baseNueva();
        BaseDatos bd;
        QVERIFY(bd.abrir(direccion));
        QVERIFY(llenarBaseDatos(bd, 2, bancoInventado(2, 3)));
        const int cuantas = int(bd.preguntas().size());
        QVERIFY(cortarConexiones(direccion));
        bool ok = false;
        const QVector<Pregunta> leidas = bd.preguntas(&ok);
        QVERIFY2(ok, qPrintable(bd.ultimoError()));
        QCOMPARE(leidas.size(), cuantas);
        // Y para guardar (en una transacción) también.
        QVERIFY(cortarConexiones(direccion));
        Pregunta p = leidas.first();
        p.notas = QStringLiteral("Tras reconectar.");
        QVERIFY2(bd.guardarPregunta(p), qPrintable(bd.ultimoError()));
    }

    // Un banco de un fichero pasa al servidor y vuelve, sin perder nada; en el servidor se pueden seguir añadiendo
    // cosas (las claves siguen por donde iban).
    void copiarDeUnFicheroAlServidorYVolver()
    {
        BaseDatos fichero, servidor, vuelta;
        QVERIFY(fichero.abrir(m_dir.filePath(QStringLiteral("ida.db"))));
        QVERIFY(llenarDeTodo(fichero));
        // Algo borrado, para que los id no sean seguidos.
        QVERIFY(fichero.borrarPregunta(fichero.preguntas().at(1).id));
        QVERIFY(fichero.enlazarJson(m_dir.filePath(QStringLiteral("ida.json"))));
        QVERIFY(servidor.abrir(baseNueva()));
        QVERIFY2(fichero.copiarEn(servidor), qPrintable(fichero.ultimoError()));
        QCOMPARE(volcado(servidor), volcado(fichero));
        // El JSON enlazado va con el sitio del banco: no pasa.
        QVERIFY(servidor.jsonEnlazado().isEmpty());
        // A un banco que no está vacío no se copia.
        QVERIFY(!fichero.copiarEn(servidor));
        QVERIFY(fichero.ultimoError().contains(servidor.descripcion()));

        Pregunta nueva = servidor.preguntas().first();
        nueva.id = 0;
        nueva.numero = 99;
        QVERIFY2(servidor.guardarPregunta(nueva), qPrintable(servidor.ultimoError()));
        Tema tema;
        tema.numero = 9;
        tema.titulo = QStringLiteral("Tema nuevo");
        QVERIFY2(servidor.guardarTema(tema), qPrintable(servidor.ultimoError()));
        QVERIFY(tema.id > 4);

        QVERIFY(vuelta.abrir(m_dir.filePath(QStringLiteral("vuelta.db"))));
        QVERIFY2(servidor.copiarEn(vuelta), qPrintable(servidor.ultimoError()));
        QCOMPARE(volcado(vuelta), volcado(servidor));
    }

    // Antes de importar un JSON, la copia de seguridad de un banco de un servidor es un fichero de este ordenador.
    void copiaDeSeguridadDeUnServidor()
    {
        BaseDatos bd;
        QVERIFY(bd.abrir(baseNueva()));
        QVERIFY(llenarDeTodo(bd));
        const QString json = m_dir.filePath(QStringLiteral("copia_servidor.json"));
        QVERIFY(bd.exportarJson(json));
        QString copia;
        QVERIFY2(bd.importarJson(json, true, &copia) > 0, qPrintable(bd.ultimoError()));
        QVERIFY(!copia.isEmpty());
        QVERIFY(copia.startsWith(BaseDatos::carpetaCopiasServidor()));
        QVERIFY(QFileInfo(copia).fileName().startsWith(bd.nombre()));
        BaseDatos restaurada;
        QVERIFY(restaurada.abrir(copia));
        QVERIFY(!restaurada.esServidor());
        QCOMPARE(restaurada.preguntas().size(), bd.preguntas().size());
        QCOMPARE(restaurada.examenesRegistrados().size(), 1);
    }

    // En un servidor, los últimos verificadores, el último reparto y el JSON enlazado son de cada persona: van en su
    // configuración. Mientras no tiene los suyos, los del banco.
    void ajustesDeCadaPersona()
    {
        BaseDatos fichero, servidor;
        QVERIFY(fichero.abrir(m_dir.filePath(QStringLiteral("ajustes.db"))));
        QVERIFY(llenarDeTodo(fichero));
        const QString direccion = baseNueva();
        QVERIFY(servidor.abrir(direccion));
        QVERIFY(fichero.copiarEn(servidor));
        QCOMPARE(servidor.ultimosVerificadores(), QStringList{QStringLiteral("Persona Uno")});
        QCOMPARE(servidor.ultimoReparto(), (QMap<int, int>{{1, 3}, {2, 2}}));

        QVERIFY(servidor.guardarUltimosVerificadores({QStringLiteral("persona dos")}));
        QVERIFY(servidor.guardarUltimoReparto({{2, 1}}));
        const QString json = m_dir.filePath(QStringLiteral("de_una_persona.json"));
        QVERIFY(servidor.enlazarJson(json));
        QVERIFY(servidor.fijarJsonAutomatico(true));
        QCOMPARE(servidor.ultimosVerificadores(), QStringList{QStringLiteral("persona dos")});
        QCOMPARE(servidor.ultimoReparto(), (QMap<int, int>{{2, 1}}));
        QCOMPARE(servidor.jsonEnlazado(), json);
        QVERIFY(servidor.jsonAutomatico());

        // En el banco siguen los de antes; en la configuración, los de esta persona.
        {
            QSqlDatabase directa = QSqlDatabase::cloneDatabase(administracion(), QStringLiteral("directa"));
            directa.setDatabaseName(Conexion::deDireccion(direccion).baseDatos);
            QVERIFY(directa.open());
            QSqlQuery leer(directa);
            QVERIFY(leer.exec(QStringLiteral("SELECT clave, valor FROM ajustes")));
            QMap<QString, QString> enElBanco;
            while (leer.next())
                enElBanco.insert(leer.value(0).toString(), leer.value(1).toString());
            QCOMPARE(enElBanco.value(QStringLiteral("ultimos_verificadores")), QStringLiteral("[\"Persona Uno\"]"));
            QVERIFY(!enElBanco.contains(QStringLiteral("json_enlazado")));
            QVERIFY(!enElBanco.contains(QStringLiteral("json_automatico")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("directa"));
        bool hay = false;
        for (const QString &clave : QSettings().allKeys())
            hay = hay || (clave.contains(Conexion::deDireccion(direccion).baseDatos) && clave.endsWith(QStringLiteral("json_enlazado")));
        QVERIFY(hay);
    }

    // Al arrancar con un banco de un servidor con el que no se puede conectar, se piden los datos de la conexión con el
    // motivo; si no se conecta, se ofrece abrir otro banco o salir.
    void sinServidor_arranqueSinConexion()
    {
        QSettings().clear();
        const QString direccion = QStringLiteral("postgresql://nadie@127.0.0.1:1/banco_inventado?sslmode=disable");
        VentanaPrincipal v;
        v.show();
        QString aviso, servidor;
        QStringList textos;
        QTimer::singleShot(100, [&] {
            auto *d = qobject_cast<DialogoConexion *>(QApplication::activeModalWidget());
            if (!d)
                return;
            aviso = d->findChild<QLabel *>(QStringLiteral("error"))->text();
            servidor = d->findChild<QLineEdit *>(QStringLiteral("servidor"))->text();
            responderEnOrden({QStringLiteral("Salir")}, &textos);
            d->reject();
        });
        QVERIFY(!v.abrirBancoInicial(direccion));
        QCOMPARE(servidor, QStringLiteral("127.0.0.1"));
        if (Servidor::disponible())
            QVERIFY2(aviso.startsWith(QStringLiteral("El servidor no acepta la conexión")), qPrintable(aviso));
        else
            QVERIFY2(aviso.contains(QStringLiteral("libqt6sql6-psql")), qPrintable(aviso));
        QCOMPARE(textos.size(), 1);
        QVERIFY2(textos.first().startsWith(QStringLiteral("No se ha abierto el banco del servidor")), qPrintable(textos.first()));
        QSettings().clear();
    }

    // La ventana: al conectarse a un banco vacío de un servidor, copia en él el que tenía abierto; luego, lo que otra
    // persona cambia en él se ve sin hacer nada.
    void ventanaConUnServidor()
    {
        QSettings().clear();
        const QString fichero = m_dir.filePath(QStringLiteral("ventana.db"));
        {
            BaseDatos bd;
            QVERIFY(bd.abrir(fichero));
            QVERIFY(llenarDeTodo(bd));
        }
        const QString direccion = baseNueva();
        const Conexion c = Conexion::deDireccion(direccion);
        VentanaPrincipal v;
        v.show();
        QVERIFY(v.abrirBancoInicial(fichero));
        QStringList textos;
        QTimer::singleShot(100, [&] {
            auto *d = qobject_cast<DialogoConexion *>(QApplication::activeModalWidget());
            if (!d)
                return;
            d->findChild<QLineEdit *>(QStringLiteral("servidor"))->setText(c.servidor);
            d->findChild<QSpinBox *>(QStringLiteral("puerto"))->setValue(c.puerto);
            d->findChild<QLineEdit *>(QStringLiteral("baseDatos"))->setText(c.baseDatos);
            d->findChild<QLineEdit *>(QStringLiteral("usuario"))->setText(c.usuario);
            auto *cifrado = d->findChild<QComboBox *>(QStringLiteral("cifrado"));
            cifrado->setCurrentIndex(cifrado->findData(c.cifrado));
            responderEnOrden({QStringLiteral("Copiar el banco"), QStringLiteral("OK")}, &textos);
            for (QPushButton *b : d->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("Conectar"))
                    b->click();
        });
        QVERIFY(QMetaObject::invokeMethod(&v, "conectarServidor"));
        QCOMPARE(textos.size(), 2);
        QVERIFY2(textos.at(0).startsWith(QStringLiteral("El banco del servidor está vacío")), qPrintable(textos.at(0)));
        QVERIFY2(textos.at(1).startsWith(QStringLiteral("Se ha copiado el banco en el servidor")), qPrintable(textos.at(1)));
        QCOMPARE(QSettings().value(QStringLiteral("bd/ruta")).toString(), direccion);
        BaseDatos origen, otra;
        QVERIFY(origen.abrir(fichero));
        QVERIFY(otra.abrir(direccion));
        QCOMPARE(otra.temas().size(), origen.temas().size());
        QCOMPARE(otra.preguntas().size(), origen.preguntas().size());
        QCOMPARE(otra.verificadores(), origen.verificadores());
        QCOMPARE(otra.examenesRegistrados().size(), origen.examenesRegistrados().size());
        QCOMPARE(otra.asignatura(), origen.asignatura());
        QVERIFY(v.windowTitle().contains(origen.asignatura()));
        // Otra persona añade una pregunta: la lista de la ventana se pone al día sola.
        auto *tabla = v.findChild<QTableView *>();
        const int filas = tabla->model()->rowCount();
        Pregunta nueva = otra.preguntas().first();
        nueva.id = 0;
        nueva.numero = 50;
        nueva.variante.clear();
        QVERIFY(otra.guardarPregunta(nueva));
        QTRY_COMPARE_WITH_TIMEOUT(tabla->model()->rowCount(), filas + 1, 10000);
        QVERIFY(v.statusBar()->currentMessage().contains(QStringLiteral("Puesto al día")));
        v.close();
        QSettings().clear();
    }

    // Sin contraseña, libpq la busca en su fichero de contraseñas.
    void contrasenaRecordada()
    {
        const QByteArray contrasena = qgetenv("PGPASSWORD");
        if (contrasena.isEmpty())
            QSKIP("La contraseña del servidor de pruebas no está en PGPASSWORD");
        const QString fichero = m_dir.filePath(QStringLiteral("pgpass_servidor"));
        qputenv("PGPASSFILE", fichero.toLocal8Bit());
        qunsetenv("PGPASSWORD");
        const Conexion c = Conexion::deDireccion(m_servidor);
        BaseDatos bd;
        const bool sinContrasena = bd.abrir(m_servidor);
        QVERIFY(Servidor::recordarContrasena(c, QString::fromUtf8(contrasena)));
        const bool conContrasena = bd.abrir(m_servidor);
        const QString error = bd.ultimoError();
        bd.cerrar();
        qputenv("PGPASSWORD", contrasena);
        qunsetenv("PGPASSFILE");
        QVERIFY(!sinContrasena);
        QVERIFY2(conContrasena, qPrintable(error));
    }
};

QTEST_MAIN(PruebaServidor)
#include "prueba_servidor.moc"
