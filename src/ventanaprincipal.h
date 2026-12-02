#pragma once

#include "basedatos.h"
#include "dialogopregunta.h"
#include "generador.h"
#include "maquetador.h"

#include <QHash>
#include <QMainWindow>
#include <QMap>
#include <QSet>
#include <QVector>
#include <functional>

class QAction;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QPoint;
class QPrinter;
class QPushButton;
class QSpinBox;
class QTextBrowser;
class QTimer;
class VisorAmpliable;
class ZonaAmpliable;
class GrupoPlegable;
class PanelConfiguracion;
class PestanaBanco;

class VentanaPrincipal : public QMainWindow
{
    Q_OBJECT
public:
    explicit VentanaPrincipal(QWidget *parent = nullptr);
    ~VentanaPrincipal() override;

    // La versión del programa y, en el ejecutable (main.cpp pone en la aplicación las propiedades «fechaCompilacion»
    // y «commitCompilacion»), cuándo se compiló y de qué commit de git: lo que dice «Acerca de».
    static QString versionYCompilacion();

    // Abre un banco: un fichero o la dirección de uno de un servidor (ver BaseDatos::abrir()). Si no puede, lo dice
    // (salvo sin 'avisar') y la ventana se queda sin banco.
    bool abrirBaseDatos(const QString &ruta, const QString &contrasena = QString(), bool avisar = true);
    // Al arrancar: abre el banco indicado en la línea de órdenes o, si no, el último que se abrió (lo guarda el
    // fichero de configuración). Si no lo encuentra (o no puede conectarse con su servidor), pregunta cuál abrir, si
    // crear uno o si conectarse a uno de un servidor. Devuelve false si se prefiere salir.
    bool abrirBancoInicial(const QString &rutaIndicada);

protected:
    void closeEvent(QCloseEvent *evento) override;

private slots:
    // Archivo
    void abrirOtraBaseDatos();
    void nuevaBaseDatos();
    // Archivo → Conectarse a un banco en un servidor…
    void conectarServidor();
    // Archivo → Guardar una copia del banco en un fichero…: todo el banco, en un fichero SQLite (para trabajar sin
    // conexión con el de un servidor, o para tener una copia).
    void guardarCopiaBanco();
    void importarJson();
    // Lo que hace importarJson() una vez elegidos el fichero y cómo importarlo: importa, enlaza el JSON si toca y dice
    // cómo ha ido.
    void importarJsonDe(const QString &ruta, bool reemplazar);
    // Las verificaciones de un JSON (de otra copia del banco), sin cambiar nada más (BaseDatos::importarVerificaciones()).
    void importarVerificaciones();
    void comprobarFicheroJson();   // Archivo → Comprobar un JSON…
    void guardarJsonEjemplo();
    void exportarJson();
    void exportarMoodle();
    void actualizarJsonBanco();
    void cambiarJsonAutomatico(bool activar);
    void gestionarTemas();
    void revisarEstilo();
    void mostrarAyuda();
    void acercaDe();

    void cambiarIdioma(const QString &codigo);   // de la interfaz (Editar → Idioma); vacío: el del sistema

    // Generar examen
    void generar();
    void mostrarModelo();
    void vistaPreviaImpresion();
    // Los exámenes, en los formatos, con o sin soluciones y en los ficheros que se elijan en DialogoExportar.
    void exportarExamenes();
    void registrarConvocatoria();
    void historialConvocatorias();
    void registrarAnteriores();
    void practicar();
    void editarPreguntaExamen();   // la del número elegido bajo la vista
    void verificarPreguntaExamen();   // desde la del número elegido bajo la vista
    void cambiarPregunta();   // la del número elegido bajo la vista
    // Añade a los exámenes de la ventana las versiones que les pide la lista y no tienen, sin volver a generarlos (ver
    // Generador::anadirVersiones()). Se deshace como un cambio de pregunta.
    void anadirVersiones();
    void deshacerCambio();

private:
    QWidget *crearPestanaExamen();
    QWidget *crearPanelResultados();
    void crearMenus();
    // Pide los datos de la conexión con un banco de un servidor (con el motivo, 'aviso', si no se ha podido antes) y, si
    // se conecta, lo abre. Si está vacío, ofrece copiar en él el banco que estaba abierto o, si no, pide el nombre de
    // su asignatura. Devuelve false si no se ha abierto.
    bool pedirConexion(const Conexion &inicial, const QString &aviso = QString());
    // Con un banco de un servidor, cuando otra persona cambia algo: pone al día la lista y los exámenes (cuando no haya
    // ningún diálogo abierto encima).
    void cambiosDeOtros();
    // Si no se puede leer el banco (se ha perdido la conexión con su servidor), deja lo que había y lo dice.
    void recargarDatos(int seleccionarId = 0);
    // Tras un cambio del banco hecho desde el programa (pregunta o tema guardado o borrado): reescribe el JSON
    // enlazado si se pidió mantenerlo al día (y antes del cambio coincidía) y recarga los datos.
    void bancoEditado(int seleccionarId = 0);
    // Compara el banco con su JSON enlazado y enseña (u oculta) el aviso de la barra de estado.
    void comprobarJson();
    // «Generador de exámenes - <asignatura del banco>».
    void actualizarTitulo();
    void leerConfiguracion();
    // Guarda las opciones de la ventana en la configuración y, las que van con él (ver opcionesDelBanco()), en el banco
    // abierto. Al generar, al exportar, al cambiar de banco y al salir.
    void guardarConfiguracion();
    // Las opciones de la ventana que van con cada banco (BaseDatos::opciones()): las del panel de configuración
    // (PanelConfiguracion::opciones()) y las carpetas de las exportaciones, relativas a la del banco (como el JSON
    // enlazado). Las de un banco de un servidor, sin las carpetas, que son de cada ordenador.
    QVariantMap opcionesDelBanco() const;
    // Pone en la ventana las opciones de un banco. Las que no tenga (un banco de una versión anterior) se quedan como
    // están, salvo las carpetas si 'carpetasPropias': entonces, la del banco, para no exportar los exámenes de una
    // asignatura en la carpeta de otra.
    void aplicarOpcionesDelBanco(const QVariantMap &opciones, bool carpetasPropias);
    bool hayExamen() const;
    // Muestra m_resultado (recién generado o cargado del historial); 'origen' va delante de la semilla.
    void presentarResultado(const QString &origen = QString());
    // Pone en el selector los exámenes de m_resultado, con el 'actual' elegido.
    void ponerSelector(int actual);
    // Las opciones con que se generaron los exámenes de la ventana (m_configResultado) con las versiones que se piden en
    // el panel, las mismas para todos: para añadírselas (ver Generador::anadirVersiones()).
    ConfigExamen configVersiones() const;
    // El aviso (en HTML, con el enlace que las añade) de que se piden más versiones de las que tienen los exámenes de
    // la ventana; vacío si no.
    QString avisoVersiones() const;
    // Avisos, nivel de la maqueta y examen mostrado, según el resultado y la casilla «Letra grande».
    void actualizarMaqueta();
    // Enseña (en la línea gris y en el botón de registrar) si los exámenes están exportados y sin registrar.
    void actualizarRegistro();
    // Antes de sustituir o descartar los exámenes de la ventana (generar otros, cargar del historial, abrir otro
    // banco, salir): si se han exportado y no se han registrado, pregunta si registrarlos. Devuelve false si se
    // prefiere no seguir.
    bool puedenDescartarse();
    void cargarRegistrados(const QVector<int> &examenes);
    // Cambia la pregunta 'indice' del examen que se ve por otra (ver Generador::cambiarPregunta).
    void cambiar(int indice);
    // Abre en el editor la pregunta 'indice' del examen que se ve y, si se guarda, la corrige también en los exámenes
    // (ver Generador::ponerCorregida). Solo así cambian las preguntas de los exámenes generados al editarlas: los
    // cambios hechos en la pestaña del banco no les llegan, como a los registrados en el historial.
    void editarDelExamen(int indice);
    // La pregunta del banco que corresponde a la copia de un examen: la del mismo id y código; si no está, la del mismo
    // código (que no cambia al reimportar el JSON), y si tampoco, la del mismo id. Con id 0 si ya no está.
    Pregunta preguntaDelBanco(const Pregunta &copia) const;
    // Pone en los exámenes la pregunta 'guardada', que era 'antes' (ver Generador::ponerCorregida()). Devuelve en
    // cuántos sitios de los exámenes estaba.
    int corregirEnExamenes(const Pregunta &antes, const Pregunta &guardada);
    // Recorre las preguntas del examen que se ve para verificarlas, desde la 'indice' (ver DialogoVerificar).
    void verificarDelExamen(int indice);
    // Tras cambiar la verificación de preguntas: pone al día el JSON enlazado, la lista (seleccionando 'seleccionarId')
    // y la verificación de las preguntas de los exámenes, que se ve en sus marcas.
    // Pone al día la lista y los exámenes con la verificación del banco. Sin 'conJson' (mientras se va verificando,
    // pregunta a pregunta) no se reescribe el JSON del banco: se hace una vez, al acabar.
    void verificacionCambiada(int seleccionarId, bool conJson = true);
    // Pone en las preguntas de 'resultado' la verificación que tienen en el banco. Las que ya no dicen lo mismo que en el
    // banco (un examen del historial, si se han corregido después) se quedan con la suya: la del banco no certifica su texto.
    void ponerVerificacionDelBanco(ResultadoGeneracion &resultado) const;
    // Menú del botón derecho en la vista del examen: el normal, con «Editar la pregunta N» y «Cambiar la pregunta N
    // por otra» si se pulsa sobre una pregunta, «Deshacer» si hay algún cambio y los de ampliar y reducir la vista.
    void menuVista(const QPoint &enVista);
    // Amplía (pasos > 0), reduce (< 0) o deja a su tamaño normal (0) la zona en la que está el puntero del ratón; si
    // no está en ninguna, la vista del examen o el banco de preguntas, según la pestaña.
    void cambiarEscala(int pasos);
    ZonaAmpliable *crearZona(QWidget *raiz, const QString &clave);
    // Pregunta (desde 0) del examen que está en el punto 'enVista' de la vista, o -1 (cabecera, instrucciones).
    int preguntaEn(const QPoint &enVista) const;
    // Si se evitan, las preguntas de las últimas convocatorias registradas. Los exámenes 'examenes' de la convocatoria
    // de la ventana no cuentan: son los que se generan, que sustituirán a los registrados con su nombre.
    QHash<QString, int> usoReciente(const QStringList &examenes);
    // Cómo salieron las preguntas en los exámenes registrados (ConfigExamen::salidas), sin contar los de la
    // convocatoria del panel que se llamen como 'examenes'.
    QHash<QString, SalidaAnterior> salidasAnteriores(const QStringList &examenes);
    // Los exámenes registrados de la convocatoria del panel que son de los exámenes 'deLaLista' (sus nombres, sin las
    // versiones), con versiones o sin ellas: «Nacional Original», «Nacional Original A»… Son los que se generan de nuevo
    // y, al registrar, se sustituyen.
    QStringList registradosDe(const QStringList &deLaLista);
    DatosConvocatoria datosConvocatoria() const;
    QSet<QString> gruposDelBanco() const;   // «T1-7» de las preguntas del banco abierto
    QString nombreBaseFichero() const;
    QStringList nombresModelos() const;
    QStringList nombresDeLaLista() const;   // los de los exámenes que se ven, sin las versiones (sin repetir)
    QVector<Modelo> modelosDe(const QVector<int> &indices) const;
    // Nivel de la maqueta: el de letra grande si está marcada la casilla; si no, el de compactación con el que los
    // modelos generados caben en sus páginas (ver Maquetador), o el normal si no hay que ajustarlos a ellas.
    int nivelMaqueta() const;
    // Dice en la barra de estado cuántos ficheros se han guardado y dónde ('nota' va detrás), avisa de los que no, y
    // ofrece abrir la carpeta (la que tiene todos: con los enunciados y las soluciones en dos, la que contiene las dos).
    void informarExportacion(const QStringList &escritos, const QStringList &fallidos, const QString &nota = QString());
    // Enseña en la barra de estado el botón que abre la carpeta donde se acaba de exportar (vacía: lo quita).
    void ofrecerCarpeta(const QString &carpeta);
    // El botón «Deshacer el cambio» y Editar → Deshacer…, activos si hay algún cambio que deshacer, y el texto de este,
    // que dice si lo último fue añadir versiones.
    void actualizarDeshacer();

    BaseDatos m_bd;
    // Las opciones del banco como se leyeron al abrirlo (o se guardaron después): al guardar solo se escriben las que han
    // cambiado en esta ventana, para no pisar las que otra persona haya cambiado mientras tanto en el mismo banco.
    QVariantMap m_opcionesLeidas;
    QTimer *m_cambiosDeOtros;               // junta los avisos de cambios del servidor que llegan seguidos
    QVector<Tema> m_temas;
    QVector<Pregunta> m_preguntas;
    ResultadoGeneracion m_resultado;
    QString m_origenResultado;              // «Registrada el …» si viene del historial
    bool m_semillaFija = false;             // m_resultado se generó con la semilla escrita en Opciones
    // Si m_resultado se ha exportado (o impreso) y si está registrado tal como está: si se ha exportado y no está
    // registrado, se pregunta antes de descartarlo.
    bool m_exportados = false;
    bool m_registrados = false;
    QString m_infoBase;                     // la línea gris, sin el aviso de que no está registrado
    // Para cambiar preguntas: la configuración con que se generó m_resultado (o, si viene del historial, la de la
    // ventana al cargarlo); los grupos quitados de cada examen, que no se vuelven a proponer mientras haya otros; y
    // los cambios hechos, para deshacerlos: el de la pregunta 'indice' del examen 'modelo' o, con 'versiones', el de
    // añadir versiones (con 'modelo', el examen que se veía, y 'quitadas', las de antes, que iban por otros números).
    ConfigExamen m_configResultado;
    QHash<int, QSet<QString>> m_quitadas;
    struct CambioPregunta
    {
        ResultadoGeneracion antes;
        int modelo;
        int indice;
        bool versiones = false;
        QHash<int, QSet<QString>> quitadas;
    };
    QVector<CambioPregunta> m_cambios;
    int preguntasCambiadas() const;   // los cambios de m_cambios que son de una pregunta
    QString m_avisoVersiones;         // el de avisoVersiones() que se ve
    QPushButton *m_avisoJson;               // en la barra de estado: el JSON enlazado no coincide con el banco
    QPushButton *m_abrirCarpeta;            // en la barra de estado, tras exportar: abre la carpeta de los ficheros
    QAction *m_accionJsonAuto;
    bool m_jsonCoincide = false;            // el JSON enlazado existe y coincide con el banco

    // Pestaña de examen
    PanelConfiguracion *m_panel = nullptr;  // lo que se elige antes de generar
    QComboBox *m_selectorModelo;
    QCheckBox *m_verSoluciones;
    QCheckBox *m_letraGrande;
    QLabel *m_correctasPorLetra;
    QLabel *m_avisos;
    QLabel *m_infoGeneracion;
    VisorAmpliable *m_visorExamen;
    QList<QPushButton *> m_botonesExamen;
    QList<QAction *> m_accionesExamen;      // las del menú que, como m_botonesExamen, necesitan exámenes generados
    QAction *m_accionDeshacer = nullptr;    // Editar → Deshacer el cambio de pregunta, como m_deshacerCambio
    QPushButton *m_botonRegistrar;
    QSpinBox *m_preguntaACambiar;
    QPushButton *m_deshacerCambio;

    PestanaBanco *m_banco = nullptr;        // la pestaña «Banco de preguntas»
    // Lo que se amplía con Ctrl + rueda, Ctrl++, Ctrl+- y Ctrl+0, cada cosa con su tamaño: la vista del examen
    // (m_visorExamen), el panel izquierdo de «Generar examen» y el banco de preguntas (la lista y la ficha).
    ZonaAmpliable *m_zonaPanel = nullptr;
    ZonaAmpliable *m_zonaBanco = nullptr;
};
