#pragma once

#include "servidor.h"

#include <QDialog>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

// Conectarse a un banco de preguntas de un servidor PostgreSQL (Archivo → Conectarse a un banco en un servidor): dónde
// está, con qué usuario y contraseña, el cifrado y si se recuerda la contraseña en este ordenador. Al pulsar «Conectar»
// prueba la conexión con 'probar': si no se puede, el diálogo sigue abierto y dice por qué.
class DialogoConexion : public QDialog
{
    Q_OBJECT
public:
    // Intenta conectarse; si no puede, deja el motivo en 'error'.
    using Probar = std::function<bool(const Conexion &conexion, const QString &contrasena, QString *error)>;

    // 'aviso': por qué se pide (no se ha podido conectar al abrir el programa...); vacío si no hace falta decirlo.
    DialogoConexion(const Conexion &inicial, Probar probar, const QString &aviso = QString(), QWidget *parent = nullptr);

    Conexion conexion() const;
    QString contrasena() const;

    // El error de una conexión, explicado: «Falta la contraseña.», «El usuario o la contraseña no son correctos.»...,
    // con el de PostgreSQL debajo.
    static QString explicarError(const QString &error);

private:
    void conectar();
    void ponerError(const QString &texto);

    Probar m_probar;
    QLineEdit *m_servidor;
    QSpinBox *m_puerto;
    QLineEdit *m_baseDatos;
    QLineEdit *m_usuario;
    QLineEdit *m_contrasena;
    QComboBox *m_cifrado;
    QCheckBox *m_recordar;
    QLabel *m_error;
    QPushButton *m_conectar;
};
