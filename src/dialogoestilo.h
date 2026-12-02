#pragma once

#include "pregunta.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QTreeWidget;

// Informe de estilo de todo el banco abierto: los avisos de cada pregunta, por partes (enunciado, opciones,
// referencia). Desde aquí se abre cada pregunta para corregirla, y el informe se puede guardar en un fichero de
// texto (solo con los códigos de las preguntas y los avisos, sin su texto).
class DialogoEstilo : public QDialog
{
    Q_OBJECT
public:
    // 'preguntas' da las del banco abierto (se vuelve a llamar tras editar una); 'editar' abre el editor de la
    // pregunta con ese id y devuelve true si se ha guardado pidiendo pasar a la siguiente; 'banco' es la ruta del
    // banco, para el informe guardado; 'temas', los del banco (con la forma de la referencia de cada uno); 'idioma', el
    // de sus preguntas (BaseDatos::idioma()), que dice qué pautas se comprueban.
    DialogoEstilo(std::function<QVector<Pregunta>()> preguntas, std::function<bool(int)> editar, const QString &banco,
                  const QVector<Tema> &temas = {}, const QString &idioma = QStringLiteral("es"), QWidget *parent = nullptr);
    // Cómo se nombra el banco en el informe guardado, si no es por la ruta de 'banco' (el de un servidor: ahí, 'banco'
    // solo dice dónde y con qué nombre se propone guardarlo).
    void ponerDescripcion(const QString &descripcion) { m_descripcion = descripcion; }

private slots:
    void rellenar();
    void editarSeleccionada();
    void guardar();

private:
    std::function<QVector<Pregunta>()> m_preguntas;
    std::function<bool(int)> m_editar;
    QString m_banco;
    QString m_descripcion;
    QVector<Tema> m_temas;
    QString m_idioma;
    QComboBox *m_parte;
    QCheckBox *m_todas;
    QLabel *m_resumen;
    QTreeWidget *m_arbol;
};
