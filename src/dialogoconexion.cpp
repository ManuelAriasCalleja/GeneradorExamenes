#include "dialogoconexion.h"
#include "dialogoayuda.h"
#include "paleta.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <vector>

DialogoConexion::DialogoConexion(const Conexion &inicial, Probar probar, const QString &aviso, QWidget *parent)
    : QDialog(parent), m_probar(std::move(probar))
{
    setWindowTitle(tr("Conectarse a un banco en un servidor"));
    auto *l = new QVBoxLayout(this);
    auto *explicacion = new QLabel(tr("Un banco de preguntas en un servidor PostgreSQL, para trabajar en él varias "
                                      "personas a la vez. Los datos de la conexión los da quien administra el servidor."));
    explicacion->setWordWrap(true);
    l->addWidget(explicacion);

    auto *formulario = new QFormLayout;
    m_servidor = new QLineEdit(inicial.servidor);
    //: Ejemplo del nombre de un servidor, en el campo vacío
    m_servidor->setPlaceholderText(tr("servidor.universidad.es"));
    m_puerto = new QSpinBox;
    m_puerto->setRange(1, 65535);
    m_puerto->setValue(inicial.puerto > 0 ? inicial.puerto : 5432);
    m_baseDatos = new QLineEdit(inicial.baseDatos);
    m_usuario = new QLineEdit(inicial.usuario);
    m_contrasena = new QLineEdit;
    m_contrasena->setEchoMode(QLineEdit::Password);
    m_cifrado = new QComboBox;
    //: Cifrado de la conexión con el servidor (sslmode=prefer)
    m_cifrado->addItem(tr("Si el servidor lo admite"), QStringLiteral("prefer"));
    //: Cifrado de la conexión con el servidor (sslmode=require)
    m_cifrado->addItem(tr("Siempre"), QStringLiteral("require"));
    //: Cifrado de la conexión con el servidor (sslmode=verify-full)
    m_cifrado->addItem(tr("Siempre, comprobando el certificado del servidor"), QStringLiteral("verify-full"));
    //: Cifrado de la conexión con el servidor (sslmode=disable)
    m_cifrado->addItem(tr("Nunca"), QStringLiteral("disable"));
    m_cifrado->setCurrentIndex(qMax(0, m_cifrado->findData(inicial.cifrado)));
    // Los nombres, para las pruebas.
    m_servidor->setObjectName(QStringLiteral("servidor"));
    m_puerto->setObjectName(QStringLiteral("puerto"));
    m_baseDatos->setObjectName(QStringLiteral("baseDatos"));
    m_usuario->setObjectName(QStringLiteral("usuario"));
    m_contrasena->setObjectName(QStringLiteral("contrasena"));
    m_cifrado->setObjectName(QStringLiteral("cifrado"));
    formulario->addRow(tr("&Servidor:"), m_servidor);
    formulario->addRow(tr("&Puerto:"), m_puerto);
    //: La base de datos del servidor en la que está el banco de preguntas
    formulario->addRow(tr("&Base de datos:"), m_baseDatos);
    formulario->addRow(tr("&Usuario:"), m_usuario);
    formulario->addRow(tr("C&ontraseña:"), m_contrasena);
    formulario->addRow(tr("&Cifrado:"), m_cifrado);
    l->addLayout(formulario);

    m_recordar = new QCheckBox(tr("&Recordar la contraseña en este ordenador"));
    m_recordar->setToolTip(tr("Se guarda en el fichero de contraseñas de PostgreSQL, que solo puede leer su usuario de "
                              "este ordenador:\n%1")
                               .arg(QDir::toNativeSeparators(Servidor::ficheroContrasenas())));
    const bool recordada = inicial.valida() && Servidor::hayContrasenaRecordada(inicial);
    m_recordar->setChecked(recordada);
    if (recordada)
        m_contrasena->setPlaceholderText(tr("(la recordada en este ordenador)"));
    l->addWidget(m_recordar);

    m_error = new QLabel;
    m_error->setObjectName(QStringLiteral("error"));
    m_error->setWordWrap(true);
    m_error->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_error->setStyleSheet(Paleta::css(Paleta::Error));
    m_error->hide();
    l->addWidget(m_error);

    auto *botones = new QDialogButtonBox;
    //: Botón del diálogo de conexión con un servidor
    m_conectar = botones->addButton(tr("Conectar"), QDialogButtonBox::AcceptRole);
    botones->addButton(tr("Cancelar"), QDialogButtonBox::RejectRole);
    connect(botones, &QDialogButtonBox::accepted, this, &DialogoConexion::conectar);
    connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
    DialogoAyuda::ponerAyuda(this, botones, QStringLiteral("servidor"));
    l->addWidget(botones);
    m_conectar->setDefault(true);

    if (!Servidor::disponible()) {
        ponerError(tr("Este programa no puede conectarse a servidores PostgreSQL: le falta su controlador (el "
                      "complemento QPSQL de Qt y la biblioteca libpq). En Linux, instale el paquete del controlador de "
                      "PostgreSQL de Qt 6 (en Debian y Ubuntu, libqt6sql6-psql)."));
        m_conectar->setEnabled(false);
    } else if (!aviso.isEmpty()) {
        ponerError(aviso);
    }
    // El cursor, en el primer campo que falta.
    for (QLineEdit *campo : {m_servidor, m_baseDatos, m_usuario, m_contrasena})
        if (campo->text().isEmpty() && (campo != m_contrasena || !recordada)) {
            campo->setFocus();
            break;
        }
    setMinimumWidth(480);
}

Conexion DialogoConexion::conexion() const
{
    Conexion c;
    c.servidor = m_servidor->text().trimmed();
    c.puerto = m_puerto->value();
    c.baseDatos = m_baseDatos->text().trimmed();
    c.usuario = m_usuario->text().trimmed();
    c.cifrado = m_cifrado->currentData().toString();
    return c;
}

QString DialogoConexion::contrasena() const
{
    return m_contrasena->text();
}

void DialogoConexion::ponerError(const QString &texto)
{
    m_error->setText(texto);
    m_error->setVisible(!texto.isEmpty());
    adjustSize();
}

void DialogoConexion::conectar()
{
    const Conexion c = conexion();
    if (c.servidor.isEmpty() || c.baseDatos.isEmpty() || c.usuario.isEmpty()) {
        ponerError(tr("Faltan el servidor, la base de datos o el usuario."));
        return;
    }
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool conectado = m_probar(c, contrasena(), &error);
    QApplication::restoreOverrideCursor();
    if (!conectado) {
        ponerError(explicarError(error));
        return;
    }
    // La contraseña, recordada u olvidada, como se haya pedido (sin escribir nada, se queda la que hubiera).
    QString problema;
    if (m_recordar->isChecked() && !contrasena().isEmpty())
        Servidor::recordarContrasena(c, contrasena(), &problema);
    else if (!m_recordar->isChecked() && Servidor::hayContrasenaRecordada(c))
        Servidor::olvidarContrasena(c, &problema);
    if (!problema.isEmpty())
        QMessageBox::warning(this, windowTitle(), tr("No se ha podido guardar la contraseña en %1:\n%2")
                                                      .arg(QDir::toNativeSeparators(Servidor::ficheroContrasenas()), problema));
    accept();
}

QString DialogoConexion::explicarError(const QString &error)
{
    // Los mensajes de libpq y del sistema siguen el idioma del ordenador, y los del servidor, el del servidor: se buscan
    // en inglés y en castellano. Si no es ninguno de estos, se ve solo el mensaje tal cual.
    struct Caso
    {
        std::vector<const char *> textos;
        QString explicacion;
    };
    const Caso casos[] = {
        {{"no password supplied"}, tr("Falta la contraseña.")},
        {{"password authentication failed", "autentificación password falló"},
         tr("El usuario o la contraseña no son correctos.")},
        {{"does not exist", "no existe la base de datos", "no existe el rol"},
         tr("En el servidor no hay una base de datos o un usuario con ese nombre.")},
        {{"could not translate host name", "no se pudo traducir el nombre"},
         tr("No se encuentra el servidor: ¿está bien escrito su nombre?")},
        {{"Connection refused", "Conexión rehusada", "actively refused", "denegó expresamente"},
         tr("El servidor no acepta la conexión: ¿es el puerto correcto, y está PostgreSQL en marcha?")},
        {{"timeout expired", "tiempo de espera agotado", "timed out", "Expiró el tiempo", "No route to host",
          "ninguna ruta", "Network is unreachable", "red es inaccesible"},
         tr("El servidor no contesta. Si está fuera de la universidad, ¿está conectado a su red privada (VPN)?")},
        {{"no pg_hba.conf entry", "no hay una línea en pg_hba.conf"},
         tr("El servidor no admite conexiones de este ordenador o de este usuario (o sin cifrar): pida a quien lo "
            "administra que lo permita.")},
        {{"permission denied", "permiso denegado"},
         tr("Ese usuario no tiene permiso para usar este banco: pida a quien administra el servidor que se lo dé.")},
        {{"SSL"}, tr("Hay un problema con el cifrado de la conexión: pruebe con otra opción de «Cifrado» o pregunte a "
                     "quien administra el servidor.")},
    };
    for (const Caso &c : casos)
        for (const char *texto : c.textos)
            if (error.contains(QString::fromUtf8(texto), Qt::CaseInsensitive))
                return c.explicacion + QStringLiteral("\n\n") + error.trimmed();
    return error.trimmed();
}
