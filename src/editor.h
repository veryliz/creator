#pragma once
#include <QtWidgets>
#include "engine.h"

class Editor;
class Monitor : public QWidget {
public:
    explicit Monitor(Editor *editor);
    Editor *e;
    QImage image;
    QString tool;
    QPoint anchor;
    QRect drag, initial;
    enum Gesture { Create, Move, Resize };
    Gesture gesture = Create;
    static constexpr double minZoom = 0.25, maxZoom = 8.0;
    double zoom = 1.0;
    QPointF center{0.5, 0.5};
    Qt::MouseButton panButton = Qt::NoButton;
    QPoint panStart, panOrigin;
    void setZoom(double value, QPointF pivot);
    void setOrigin(QPointF origin, QSize extent);
    void updateCursor();
    bool event(QEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    QRect overlayRect() const;
    QRect area() const;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
};
class Timeline : public QWidget {
public:
    explicit Timeline(Editor *);
    Editor *e;
    static constexpr int head = 203, ruler = 28, heightPer = 40;
    int zoom = 1, anchor = -1, source = -1, clip = -1, drop = -1, at = -1, delta = 0;
    bool moving = false, scrub = false, validDrop = false;
    int proposed = -1;
    QPoint pressPoint;
    void resetDrag();
    int bookmarkAt(int row, QPoint point) const;
    double scale() const;
    int xFor(int n) const;
    int frameAt(int x) const;
    int trackAt(int y) const;
    int yFor(int track) const;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
};
class Editor : public QMainWindow {
public:
    Editor();
    ~Editor() override;
    Project project;
    struct State {
        Project project;
        int active, pos, a, b;
        bool hasSelection, group;
    };
    QVector<State> past, future;
    State state() const;
    bool hasSelection = false;
    int active = -1, pos = 0, a = 0, b = 1;
    bool dirty = false, playing = false, exporting = false;
    QString path;
    Monitor *monitor;
    Timeline *timeline;
    QScrollArea *scroll;
    QLabel *clock, *duration, *title, *selected, *hint, *layerName, *exportStatus;
    QPushButton *zoomOut, *zoomFit, *zoomIn;
    void updateZoomControls();
    QPushButton *play, *moveMode, *exportBtn, *lockBtn, *visibleBtn, *deleteBtn, *duplicateBtn, *keepBtn,
        *splitBtn;
    QPushButton *drawBtn, *detachBtn, *timingBtn, *hideMask, *showMask, *applyLayer;
    QFormLayout *layerForm;
    QSpinBox *first, *last, *outputW, *outputH, *opacity, *gain, *strength;
    QCheckBox *only, *matchCrop;
    QComboBox *fit, *scope;
    QTabWidget *tabs;
    QWidget *settings;
    QMenu *marks;
    QTimer timer;
    QElapsedTimer elapsed;
    quint32 device = 0;
    int played = 0, nextDecode = 0;
    QQueue<Packet> buffered;
    void present();
    QThreadPool decodePool;
    std::shared_ptr<Engine> engine;
    int revision = 0;
    bool pending = false, again = false;
    Layer *layer();
    void info(QString message);
    void updateTime();
    void refresh();
    void seek(int frame, bool collapse = true);
    void selectRange(int start, int end, int frame);
    void step(int by, bool extend = false);
    void updateActions();
    void changeTiming(int index);
    void moveClip(int row, int clip, int dest, int frame, bool drag = false);
    void choose(int row);
    void tool(QString mode);
    void rectangle(QRect area);
    void preview();
    void togglePlay();
    void stop();
    bool commit(std::function<void(Project &)> change, int row = -1);
    void undo(bool redo = false);
    void edit(QString action);
    void bookmark(int frame);
    void layerMenu(QPoint global, int frame);
    void append(QStringList files, bool overlay = false);
    void browse(bool overlay = false);
    bool guard();
    void load(QString file);
    bool save(bool copy);
    bool registration();
    void exportMP4();
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    void closeEvent(QCloseEvent *) override;
};
