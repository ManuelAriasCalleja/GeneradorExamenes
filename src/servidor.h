#pragma once

#include <QString>

// Banco de preguntas en un servidor PostgreSQL, para que lo usen varias personas a la vez (ver BaseDatos::abrir()).
// Se guarda y se pasa como una dirección, sin la contraseña: postgresql://usuario@servidor:5432/base?sslmode=prefer.
struct Conexion
{
    QString servidor;
    int puerto = 5432;
    QString baseDatos;
    QString usuario;
    // Cifrado de la conexión (el «sslmode» de libpq): «prefer» (si el servidor lo admite), «require» (siempre),
    // «verify-full» (siempre, comprobando el certificado del servidor) o «disable» (nunca).
    QString cifrado = QStringLiteral("prefer");

    bool valida() const;
    QString direccion() const;
    // La conexión de una dirección postgresql://; si no lo es, una que no es válida.
    static Conexion deDireccion(const QString &direccion);
    static bool esDireccion(const QString &texto);
    // «banco_fi en servidor.uned.es (usuario)», para la barra de estado y los mensajes.
    QString descripcion() const;
    // Para la configuración de cada persona: «servidor:puerto/base», sin caracteres que la separen en grupos.
    QString clave() const;
    bool operator==(const Conexion &otra) const;
};

namespace Servidor {

// Si este Qt tiene el controlador de PostgreSQL (el complemento QPSQL) y puede cargarlo: necesita la biblioteca libpq.
bool disponible();

// El fichero de contraseñas de PostgreSQL, el que lee libpq cuando la conexión no da ninguna: el de la variable
// PGPASSFILE o, si no, ~/.pgpass (en Windows, %APPDATA%\postgresql\pgpass.conf).
QString ficheroContrasenas();
// Guarda la contraseña de esa conexión en el fichero (solo puede leerlo su dueño), o la quita. Las líneas de otras
// conexiones no se tocan.
bool recordarContrasena(const Conexion &c, const QString &contrasena, QString *error = nullptr);
bool olvidarContrasena(const Conexion &c, QString *error = nullptr);
bool hayContrasenaRecordada(const Conexion &c);

} // namespace Servidor
