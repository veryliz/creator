#include "editor.h"
#include "registration.h"
#include <QtConcurrent>
#include <SDL.h>

namespace {
using Fn = std::function<void()>;
QString freeExportLabel() {
    return QString("Free MP4 exports up to %1 seconds").arg(freeExportSeconds);
}
QPushButton *button(QString name, Fn action = {}, QString style = {}) {
    auto w = new QPushButton(name);
    w->setObjectName(style);
    w->setCursor(Qt::PointingHandCursor);
    if (action)
        QObject::connect(w, &QPushButton::clicked, w, [action] { action(); });
    return w;
}
QLabel *label(QString s, QString style = {}) {
    auto l = new QLabel(s);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(style);
    return l;
}
QLabel *logo() {
    auto w = label("", "logo");
    auto image = QPixmap(":/status402-logo.png").scaledToHeight(56, Qt::SmoothTransformation);
    image.setDevicePixelRatio(2);
    w->setPixmap(image);
    w->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return w;
}
QSpinBox *spin(int lo, int hi) {
    auto s = new QSpinBox;
    s->setRange(lo, hi);
    s->setKeyboardTracking(false);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    return s;
}
QHBoxLayout *row(std::initializer_list<QWidget *> widgets) {
    auto l = new QHBoxLayout;
    l->setSpacing(7);
    for (auto w : widgets)
        if (w)
            l->addWidget(w);
        else
            l->addStretch();
    return l;
}
QString tc(int frame) {
    return QString("%1:%2:%3:%4")
        .arg(frame / 108000, 2, 10, QChar('0'))
        .arg(frame / 1800 % 60, 2, 10, QChar('0'))
        .arg(frame / 30 % 60, 2, 10, QChar('0'))
        .arg(frame % 30, 2, 10, QChar('0'));
}
} // namespace
Editor::Editor() {
    setWindowTitle("Creator");
    resize(1240, 820);
    setMinimumSize(1020, 680);
    setAcceptDrops(true);
    decodePool.setMaxThreadCount(1);
    auto body = new QWidget;
    setCentralWidget(body);
    auto root = new QVBoxLayout(body);
    root->setContentsMargins(16, 12, 16, 10);
    root->setSpacing(11);
    auto add = button("＋  Append", {}, "primary");
    auto items = new QMenu(add);
    add->setMenu(items);
    items->addAction("Import…", this, [this] { browse(); });
    for (QString kind : {"video", "audio"})
        items->addAction(kind == "video" ? "Blank Video Layer" : "Blank Audio Layer", this, [this, kind] {
            commit(
                [&](Project &p) {
                    p.tracks.append(Layer{(kind == "video" ? "Video " : "Audio ") +
                                              QString::number(p.tracks.size() + 1),
                                          kind});
                },
                project.tracks.size());
        });
    auto menuBtn = button("☰");
    menuBtn->setAccessibleName("Project menu");
    auto menu = new QMenu(menuBtn);
    menuBtn->setMenu(menu);
    auto cmd = [&](QString text, QKeySequence key, Fn fn) {
        auto a = menu->addAction(text, key, this, fn);
        addAction(a);
    };
    cmd("New", QKeySequence::New, [this] { load({}); });
    cmd("Open project…", QKeySequence::Open, [this] {
        QString f = QFileDialog::getOpenFileName(this, "Open project", {}, "Projects (*.cutfield)");
        if (!f.isEmpty())
            load(f);
    });
    cmd("Save", QKeySequence::Save, [this] { save(false); });
    cmd("Save as…", QKeySequence::SaveAs, [this] { save(true); });
    menu->addSeparator();
    cmd("Export MP4…", QKeySequence("Ctrl+E"), [this] { exportMP4(); });
    menu->addAction("Registration…", this, [this] { registration(); });
    menu->addAction("About Creator", this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle("About Creator");
        auto box = new QVBoxLayout(&dialog);
        box->setContentsMargins(26, 24, 26, 24);
        box->setSpacing(16);
        box->addWidget(logo());
        box->addWidget(label("Creator video editor   ·   0.1.3", "heading"));
        box->addWidget(label("Developed by Emrah Gozcu"));
        auto site = new QLabel("<a style='color:#83bafe' href='https://status402.io/'>status402.io</a>");
        site->setOpenExternalLinks(true);
        box->addWidget(site);
        box->addWidget(label("C++20   /   Qt 6   /   MLT   /   FFmpeg", "muted"));
        box->addWidget(label(registeredEmail().isEmpty() ? freeExportLabel()
                                                         : "Registered to " + registeredEmail()));
        box->addWidget(button("Close", [&] { dialog.accept(); }));
        dialog.exec();
    });
    title = label("Untitled", "heading");
    title->setMaximumWidth(215);
    exportBtn = button("Export MP4", [this] { exportMP4(); }, "primary");
    root->addLayout(
        row({logo(), label("Creator", "heading"), nullptr, title, nullptr, add,
             button("Overlay", [this] { browse(true); }), button("Blur area", [this] { tool("blur"); }),
             button("Crop", [this] { tool("crop"); }), exportBtn, menuBtn}));
    monitor = new Monitor(this);
    tabs = new QTabWidget;
    tabs->setFixedWidth(268);
    auto top = new QHBoxLayout;
    top->addWidget(monitor, 1);
    top->addWidget(tabs);
    root->addLayout(top, 5);
    settings = new QWidget;
    tabs->addTab(settings, "Layer");
    auto panel = new QVBoxLayout(settings);
    panel->setSpacing(9);
    layerName = label("Select a layer", "heading");
    layerName->setWordWrap(true);
    panel->addWidget(layerName);
    lockBtn = button("Lock", [this] { edit("lock"); });
    visibleBtn = button("Hide", [this] { edit("visible"); });
    panel->addLayout(row({lockBtn, visibleBtn}));
    auto form = layerForm = new QFormLayout;
    gain = spin(0, 200);
    opacity = spin(0, 100);
    strength = spin(1, 100);
    for (auto w : {gain, opacity, strength})
        w->setSuffix(" %");
    form->addRow("Audio level", gain);
    form->addRow("Opacity", opacity);
    form->addRow("Blur strength", strength);
    panel->addLayout(form);
    panel->addWidget(applyLayer = button("Apply layer settings", [this] {
                         commit([&](Project &p) {
                             require(active >= 0 && active < p.tracks.size(), "Choose a layer.");
                             auto &l = p.tracks[active];
                             l.editable();
                             l.volume = gain->value();
                             l.opacity = opacity->value();
                             l.strength = strength->value();
                         });
                     }));
    panel->addWidget(drawBtn = button("Move or resize area", [this] { tool("layer"); }));
    panel->addWidget(detachBtn = button("Detach track audio", [this] { edit("detach"); }));
    timingBtn = button("Clip timing…", [this] {
        if (layer())
            changeTiming(layer()->index(pos));
    });
    speedBtn = button("Speed");
    speedBtn->setToolTip("Change this clip's speed. Later clips on this track shift with it.");
    auto speeds = new QMenu(speedBtn);
    speedBtn->setMenu(speeds);
    connect(speeds, &QMenu::aboutToShow, this, [this, speeds] {
        stop();
        speeds->clear();
        if (layer())
            speedMenu(speeds, layer()->index(pos));
    });
    panel->addLayout(row({timingBtn, speedBtn}));
    panel->addLayout(row({showMask = button("Show in range", [this] { edit("show"); }),
                          hideMask = button("Hide in range", [this] { edit("hide"); })}));
    panel->addStretch();
    auto output = new QWidget;
    tabs->addTab(output, "Output");
    auto out = new QVBoxLayout(output);
    out->setSpacing(10);
    out->addWidget(label("Output dimensions", "heading"));
    outputW = spin(2, 8192);
    outputH = spin(2, 8192);
    auto presets = button("Presets");
    auto sizes = new QMenu(presets);
    presets->setMenu(sizes);
    for (auto size :
         {QSize(1920, 1080), QSize(1280, 720), QSize(1080, 1920), QSize(1080, 1080), QSize(3840, 2160)}) {
        sizes->addAction(QString("%1 × %2").arg(size.width()).arg(size.height()), this, [this, size] {
            outputW->setValue(size.width());
            outputH->setValue(size.height());
        });
    }
    out->addLayout(row({outputW, label("×"), outputH, presets}));
    fit = new QComboBox;
    fit->addItems({"Fit · preserve frame", "Fill · trim edges"});
    out->addWidget(fit);
    out->addWidget(button("Apply dimensions", [this] {
        commit([&](Project &p) {
            p.size = {outputW->value(), outputH->value()};
            p.fit = fit->currentIndex() ? "fill" : "fit";
        });
    }));
    out->addLayout(row({button("Crop area", [this] { tool("crop"); }), button("Clear crop", [this] {
                            commit([this](Project &p) {
                                p.crop = canvas;
                                if (matchCrop->isChecked())
                                    p.size = canvas.size();
                            });
                        })}));
    matchCrop = new QCheckBox("Use crop size for output");
    matchCrop->setChecked(true);
    out->addWidget(matchCrop);
    out->addStretch();
    only = new QCheckBox("Export selected frames only");
    out->addWidget(only);
    out->addWidget(label("H.264   /   30 fps   /   AAC stereo", "muted"));
    out->addWidget(exportStatus = label(registeredEmail().isEmpty() ? freeExportLabel()
                                                                    : "Unlimited MP4 export",
                                        "tag"));
    clock = label("", "clock");
    duration = label("", "muted");
    selected = label("", "tag");
    first = spin(0, limit);
    last = spin(0, limit);
    first->setFixedWidth(74);
    last->setFixedWidth(74);
    connect(first, &QSpinBox::valueChanged, this, [this](int n) { selectRange(n, qMax(b, n + 1), n); });
    connect(last, &QSpinBox::valueChanged, this, [this](int n) { selectRange(qMin(a, n), n + 1, n); });
    play = button("▶   Play", [this] { togglePlay(); }, "primary");
    play->setFixedWidth(95);
    auto zoomBy = [this](double factor) {
        monitor->setZoom(monitor->zoom * factor, monitor->rect().center());
    };
    zoomOut = button("−", [zoomBy] { zoomBy(0.8); });
    zoomFit = button("Fit", [this] { monitor->setZoom(1.0, monitor->rect().center()); });
    zoomIn = button("+", [zoomBy] { zoomBy(1.25); });
    zoomFit->setFixedWidth(64);
    zoomIn->setAccessibleName("Zoom preview in");
    zoomOut->setAccessibleName("Zoom preview out");
    zoomFit->setAccessibleName("Fit preview to window");
    zoomIn->setToolTip("Zoom in. Scroll or pinch over the preview to zoom at the pointer.");
    zoomOut->setToolTip("Zoom out");
    zoomFit->setToolTip("Fit preview to window. Drag to pan when zoomed in, or Alt/Option-drag while editing.");
    root->addLayout(row({clock, duration, zoomOut, zoomFit, zoomIn, nullptr,
                         button("◀", [this] { step(-1); }), play,
                         button("▶", [this] { step(1); }), nullptr, label("First", "muted"), first,
                         label("Last", "muted"), last, selected}));
    scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    timeline = new Timeline(this);
    scroll->setWidget(timeline);
    scroll->setMinimumHeight(142);
    root->addWidget(scroll, 3);
    scope = new QComboBox;
    scope->addItems({"This track", "All unlocked"});
    scope->setToolTip("Applies to Delete, Duplicate and Keep only");
    connect(scope, &QComboBox::currentIndexChanged, this, [this] {
        updateActions();
        timeline->update();
    });
    moveMode = button("Move clip  M");
    moveMode->setCheckable(true);
    moveMode->setToolTip("Move a clip and all later clips on its track. Shift-drag to move one clip.");
    connect(moveMode, &QPushButton::toggled, this, [this](bool on) {
        timeline->moving = on;
        timeline->resetDrag();
        info(on ? "Drag to move this clip and later clips on its track. Shift-drag to move just one."
                : "Double-click a clip to select it or drag to select frames.");
    });
    auto bookmarkBtn = button("Bookmarks");
    bookmarkBtn->setToolTip("Add a bookmark at the playhead (B)");
    marks = new QMenu(bookmarkBtn);
    bookmarkBtn->setMenu(marks);
    connect(marks, &QMenu::aboutToShow, this, [this] {
        marks->clear();
        marks->addAction("Add bookmark…\tB", this, [this] { bookmark(pos); });
        for (int r = 0; r < project.tracks.size(); ++r) {
            auto &l = project.tracks[r];
            for (int f : l.marks.keys()) {
                auto jump = marks->addAction(
                    tc(f) + "   " + l.name + "  /  " + l.marks.value(f), this, [this, r, f] {
                        choose(r);
                        seek(f);
                        scroll->ensureVisible(timeline->xFor(f), timeline->yFor(r) + 20);
                    });
                jump->setEnabled(f < project.length());
            }
        }
    });
    auto zoom = [this](int amount) {
        timeline->zoom = qBound(1, timeline->zoom * amount / 2, 64);
        timeline->setMinimumWidth(timeline->zoom == 1 ? 0 : scroll->viewport()->width() * timeline->zoom);
        scroll->ensureVisible(timeline->xFor(pos), active < 0 ? 0 : timeline->yFor(active) + 20);
        timeline->update();
    };
    root->addLayout(row({moveMode, splitBtn = button("Split  S", [this] { edit("split"); }), scope,
                         deleteBtn = button("Delete  D", [this] { edit("delete"); }),
                         duplicateBtn = button("Duplicate", [this] { edit("duplicate"); }),
                         keepBtn = button("Keep only", [this] { edit("keep"); }), nullptr, bookmarkBtn,
                         button("−", [=] { zoom(1); }), button("+", [=] { zoom(4); }), nullptr,
                         button("Undo", [this] { undo(); }), button("Redo", [this] { undo(true); })}));
    hint = label("", "muted");
    root->addWidget(hint);
    auto key = [this](QKeySequence k, Fn fn) {
        auto sc = new QShortcut(k, this);
        connect(sc, &QShortcut::activated, this, [this, fn] {
            if (exporting)
                return;
            QWidget *focus = QApplication::focusWidget();
            if (!qobject_cast<QAbstractSpinBox *>(focus) && !qobject_cast<QLineEdit *>(focus))
                fn();
        });
        return sc;
    };
    key(QKeySequence("Ctrl++"), [zoomBy] { zoomBy(1.25); });
    key(QKeySequence("Ctrl+="), [zoomBy] { zoomBy(1.25); });
    key(QKeySequence("Ctrl+-"), [zoomBy] { zoomBy(0.8); });
    key(QKeySequence("Ctrl+0"), [this] { zoomFit->click(); });
    key(Qt::Key_Space, [this] { togglePlay(); });
    key(Qt::Key_S, [this] { edit("split"); });
    key(Qt::Key_D, [this] { edit("delete"); });
    key(Qt::Key_B, [this] { bookmark(pos); })->setAutoRepeat(false);
    key(Qt::Key_M, [this] { moveMode->toggle(); })->setAutoRepeat(false);
    key(Qt::Key_Left, [this] { step(-1); });
    key(Qt::Key_Right, [this] { step(1); });
    key(Qt::SHIFT | Qt::Key_Left, [this] { step(-1, true); });
    key(Qt::SHIFT | Qt::Key_Right, [this] { step(1, true); });
    key(Qt::Key_Escape, [this] {
        if (!monitor->tool.isEmpty()) {
            tool("");
            return;
        }
        timeline->resetDrag();
        moveMode->setChecked(false);
        seek(pos);
    });
    key(QKeySequence::Undo, [this] { undo(); });
    key(QKeySequence::Redo, [this] { undo(true); });
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, &Editor::present);
    timer.setSingleShot(true);
    refresh();
    info("Drag to select frames or double-click to select a clip. Right-click for more actions.");
}
Editor::~Editor() {
    stop();
    decodePool.waitForDone();
    if (device)
        SDL_CloseAudioDevice(device);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
Layer *Editor::layer() {
    return active >= 0 && active < project.tracks.size() ? &project.tracks[active] : nullptr;
}
void Editor::info(QString s) {
    hint->setText(hint->fontMetrics().elidedText(s, Qt::ElideMiddle, qMax(900, width() - 40)));
    hint->setToolTip(s);
}
void Editor::updateTime() {
    int len = project.length();
    first->blockSignals(true);
    last->blockSignals(true);
    for (auto s : {first, last}) {
        s->setMaximum(qMax(0, len - 1));
        s->setEnabled(len);
    }
    first->setValue(a);
    last->setValue(b - 1);
    first->blockSignals(false);
    last->blockSignals(false);
    clock->setText(tc(pos));
    duration->setText(" /  " + tc(len));
    selected->setText(hasSelection ? QString("%1 f   ·   %2 s").arg(b - a).arg((b - a) / 30., 0, 'f', 2)
                                   : "No selection");
    updateActions();
    timeline->update();
}
void Editor::updateZoomControls() {
    const bool loaded = project.length() > 0;
    zoomOut->setEnabled(loaded && monitor->zoom > Monitor::minZoom);
    zoomIn->setEnabled(loaded && monitor->zoom < Monitor::maxZoom);
    zoomFit->setEnabled(loaded);
    zoomFit->setText(monitor->zoom == 1.0 ? "Fit" : QString::number(qRound(monitor->zoom * 100)) + "%");
}
void Editor::updateActions() {
    auto l = layer();
    int i = l ? l->index(pos) : -1;
    bool canEdit = l && !l->locked;
    splitBtn->setEnabled(canEdit && i >= 0 && l->clips.at(i).at < pos);
    timingBtn->setEnabled(canEdit && i >= 0);
    const bool variable = i >= 0 && l->clips.at(i).canSpeed();
    speedBtn->setEnabled(canEdit && variable);
    speedBtn->setText(variable ? "Speed  " + l->clips.at(i).speedLabel() + " ▾" : "Speed");
    bool selectedClips = false;
    bool range = hasSelection && project.length() > 0;
    if (range)
        for (int row = 0; row < project.tracks.size(); ++row) {
            auto &track = project.tracks.at(row);
            if ((scope->currentIndex() || row == active) && !track.locked && track.intersects(a, b)) {
                selectedClips = true;
                break;
            }
        }
    for (auto w : {deleteBtn, duplicateBtn, keepBtn})
        w->setEnabled(selectedClips);
    for (auto w : {showMask, hideMask})
        w->setEnabled(canEdit && range);
    scope->setEnabled(range);
    only->setEnabled(range);
    if (!range)
        only->setChecked(false);
}
void Editor::choose(int row) {
    if (row != active) {
        if (monitor->tool == "layer")
            tool("");
        scope->setCurrentIndex(0);
        hasSelection = false;
        a = pos;
        b = a + 1;
    }
    active = row;
    auto l = layer();
    settings->setEnabled(l);
    if (l) {
        layerName->setText(l->name.left(42));
        lockBtn->setText(l->locked ? "Unlock" : "Lock");
        visibleBtn->setText(l->enabled ? "Hide / mute" : "Show / unmute");
        gain->setValue(l->volume);
        opacity->setValue(l->opacity);
        strength->setValue(l->strength);
        bool audio = std::any_of(l->clips.cbegin(), l->clips.cend(),
                                 [](const Clip &c) { return c.sound && !c.still && !c.freeze; });
        layerForm->setRowVisible(gain, l->kind == "audio" || audio);
        layerForm->setRowVisible(opacity, l->video());
        layerForm->setRowVisible(strength, l->kind == "blur");
        detachBtn->setVisible(l->video() && audio);
        drawBtn->setVisible(l->kind != "audio");
        for (auto w : {hideMask, showMask})
            w->setVisible(l->kind == "blur");
        for (QWidget *w :
             QList<QWidget *>{gain, opacity, strength, applyLayer, drawBtn, detachBtn, visibleBtn})
            w->setEnabled(!l->locked);
    } else {
        layerName->setText("Select a layer");
        tabs->setCurrentIndex(1);
    }
    updateTime();
}
void Editor::refresh() {
    stop();
    timeline->resetDrag();
    engine.reset();
    monitor->tool.clear();
    monitor->drag = {};
    monitor->panButton = Qt::NoButton;
    int len = project.length(), max = qMax(0, len - 1);
    if (!len) {
        monitor->zoom = 1.0;
        hasSelection = false;
        scope->setCurrentIndex(0);
    }
    monitor->updateCursor();
    updateZoomControls();
    a = qBound(0, a, max);
    b = qBound(a + 1, b, max + 1);
    pos = qBound(0, pos, max);
    timeline->setMinimumHeight(
        qMax(120, int(project.tracks.size() * Timeline::heightPer + Timeline::ruler)));
    choose(qMin(active, int(project.tracks.size()) - 1));
    outputW->setValue(project.size.width());
    outputH->setValue(project.size.height());
    fit->setCurrentIndex(project.fit == "fill");
    QString name = path.isEmpty() ? "Untitled" : QFileInfo(path).completeBaseName();
    if (dirty)
        name += "  •";
    title->setText(title->fontMetrics().elidedText(name, Qt::ElideMiddle, 210));
    setWindowTitle(name + " — Creator");
    play->setEnabled(len);
    exportBtn->setEnabled(len);
    updateTime();
    preview();
}
void Editor::stop() {
    playing = false;
    timer.stop();
    ++revision;
    again = false;
    buffered.clear();
    if (device) {
        SDL_PauseAudioDevice(device, 1);
        SDL_ClearQueuedAudio(device);
    }
    play->setText("▶   Play");
}
void Editor::seek(int f, bool collapse) {
    stop();
    pos = qBound(0, f, qMax(0, project.length() - 1));
    if (collapse) {
        a = pos;
        b = pos + 1;
        hasSelection = false;
        scope->setCurrentIndex(0);
    }
    updateTime();
    preview();
}
void Editor::selectRange(int start, int end, int frame) {
    if (!project.length())
        return;
    a = qBound(0, start, project.length() - 1);
    b = qBound(a + 1, end, project.length());
    hasSelection = true;
    seek(frame, false);
}
void Editor::step(int by, bool extend) {
    if (!project.length())
        return;
    int n = qBound(0, pos + by, project.length() - 1);
    if (extend) {
        int anchor = !hasSelection ? pos : (pos == a ? b - 1 : a);
        selectRange(qMin(anchor, n), qMax(anchor, n) + 1, n);
    } else if (hasSelection && b == a + 1)
        selectRange(n, n + 1, n);
    else
        seek(n, !hasSelection);
    if (layer())
        scroll->ensureVisible(timeline->xFor(pos), timeline->yFor(active) + 20);
}
void Editor::togglePlay() {
    if (playing || !project.length()) {
        stop();
        return;
    }
    if (!monitor->tool.isEmpty())
        tool("");
    if (pos + 1 >= project.length())
        pos = 0;
    if (!device && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec spec{};
        spec.freq = 48000;
        spec.format = AUDIO_S16SYS;
        spec.channels = 2;
        spec.samples = 1024;
        device = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
    }
    if (!device)
        info("Audio output unavailable.");
    ++revision;
    playing = true;
    played = 0;
    nextDecode = pos;
    play->setText("Ⅱ   Pause");
    updateTime();
    preview();
}
void Editor::present() {
    if (!playing)
        return;
    if (buffered.isEmpty()) {
        if (nextDecode >= project.length() && (!device || SDL_GetQueuedAudioSize(device) == 0)) {
            stop();
            return;
        }
        timer.start(3);
        return;
    }
    // Display only completed frames. The queue is bounded even during a slow UI repaint.
    pos = nextDecode - int(buffered.size());
    monitor->image = buffered.dequeue().image;
    monitor->update();
    if (!hasSelection) {
        a = pos;
        b = pos + 1;
    }
    if (!played) {
        elapsed.start();
        if (device)
            SDL_PauseAudioDevice(device, 0);
    }
    ++played;
    updateTime();
    int delay = qBound(0, int(played * 1000LL / fps - elapsed.elapsed()), 34);
    if (device) {
        int samplesLeft = SDL_GetQueuedAudioSize(device) / (2 * sizeof(qint16));
        delay = qBound(0, (samplesLeft - int(buffered.size()) * 1600) / 48, 45);
    }
    timer.start(delay);
    if (!pending)
        preview();
}
void Editor::preview() {
    if (playing && (buffered.size() >= 4 || nextDecode >= project.length()))
        return;
    // Only one job touches the persistent MLT playlists. Rapid seeks coalesce.
    if (pending) {
        again = true;
        return;
    }
    if (!project.length()) {
        monitor->image = {};
        monitor->update();
        return;
    }
    pending = true;
    again = false;
    int ticket = revision;
    bool original = !monitor->tool.isEmpty();
    struct Reply {
        Packet packet;
        std::shared_ptr<Engine> renderer;
        QString error;
    };
    auto watcher = new QFutureWatcher<Reply>(this);
    connect(watcher, &QFutureWatcher<Reply>::finished, this, [this, watcher, ticket] {
        Reply reply = watcher->result();
        watcher->deleteLater();
        pending = false;
        if (ticket == revision) {
            if (!reply.error.isEmpty()) {
                stop();
                info(reply.error);
                monitor->image = {};
                monitor->update();
                return;
            }
            engine = std::move(reply.renderer);
            if (playing) {
                if (device &&
                    SDL_QueueAudio(device, reply.packet.pcm.data(), sizeof(reply.packet.pcm)) != 0) {
                    SDL_CloseAudioDevice(device);
                    device = 0;
                    info("Audio output unavailable.");
                }
                ++nextDecode;
                buffered.enqueue(std::move(reply.packet));
                if (!played && (buffered.size() >= 3 || nextDecode >= project.length()))
                    present();
                else
                    preview();
            } else {
                monitor->image = reply.packet.image;
                monitor->update();
            }
        }
        if (again) {
            again = false;
            preview();
        }
    });
    // A magnified preview uses the working canvas resolution, never an 8x render buffer.
    const auto bounds = monitor->zoom > 1.0 ? canvas.size() : QSize(960, 540);
    const auto target = project.size.scaled(bounds, Qt::KeepAspectRatio).expandedTo({2, 2});
    watcher->setFuture(QtConcurrent::run(&decodePool, [p = project, n = playing ? nextDecode : pos,
                                                       audio = playing, cache = engine, original, target] {
        Reply reply;
        try {
            reply.renderer = cache ? cache : std::make_shared<Engine>(p);
            reply.packet = reply.renderer->frame(n, target, audio, original);
        } catch (const std::exception &err) {
            reply.error = err.what();
        }
        return reply;
    }));
}
Editor::State Editor::state() const {
    return {project, active, pos, a, b, hasSelection, scope->currentIndex() != 0};
}
bool Editor::commit(std::function<void(Project &)> change, int row) {
    stop();
    try {
        auto next = project;
        change(next);
        next.validate();
        past.append(state());
        if (past.size() > 80)
            past.removeFirst();
        future.clear();
        project = std::move(next);
        dirty = true;
        if (row >= 0) {
            active = row;
            hasSelection = false;
            a = pos;
            b = pos + 1;
            scope->setCurrentIndex(0);
            tabs->setCurrentIndex(0);
        }
        info("Edit applied.");
        refresh();
        return true;
    } catch (const std::exception &err) {
        info(err.what());
        return false;
    }
}
void Editor::undo(bool redo) {
    auto &from = redo ? future : past;
    auto &to = redo ? past : future;
    if (from.empty())
        return;
    to.append(state());
    auto saved = from.takeLast();
    project = std::move(saved.project);
    active = saved.active;
    pos = saved.pos;
    a = saved.a;
    b = saved.b;
    hasSelection = saved.hasSelection;
    scope->setCurrentIndex(saved.group ? 1 : 0);
    dirty = true;
    refresh();
    info(redo ? "Redone." : "Undone.");
}
void Editor::tool(QString mode) {
    stop();
    if (!mode.isEmpty() && !project.length()) {
        info("Import a video or image first.");
        return;
    }
    if (mode == "layer" && (!layer() || layer()->locked || layer()->kind == "audio")) {
        info("Select an unlocked visual layer.");
        return;
    }
    if (mode == "layer" && layer()->index(pos) < 0 && !layer()->clips.isEmpty())
        pos = layer()->clips.first().at;
    if (mode == "blur" && hasSelection)
        pos = a;
    monitor->tool = mode;
    monitor->drag = {};
    updateTime();
    monitor->panButton = Qt::NoButton;
    monitor->updateCursor();
    monitor->update();
    preview();
}
void Editor::rectangle(QRect area) {
    auto mode = monitor->tool;
    if (mode == "crop")
        commit([&](Project &p) {
            p.crop = area;
            if (matchCrop->isChecked())
                p.size = area.size();
        });
    if (mode == "layer" && layer())
        commit([&](Project &p) {
            p.tracks[active].editable();
            p.tracks[active].rect = area;
        });
    if (mode == "blur" && commit(
                              [&](Project &p) {
                                  Layer l{"Blur " + QString::number(p.tracks.size() + 1), "blur"};
                                  l.rect = area;
                                  l.mask(hasSelection ? a : pos, hasSelection ? b : p.length(), true);
                                  p.tracks << l;
                              },
                              project.tracks.size()))
        tabs->setCurrentIndex(0);
}
void Editor::edit(QString action) {
    if (!layer()) {
        info("Select a track first.");
        return;
    }
    if (action == "delete" || action == "duplicate" || action == "keep") {
        if (!hasSelection || !deleteBtn->isEnabled()) {
            info("Select frames containing a clip first.");
            return;
        }
        int lo = a, hi = b;
        if (commit([&](Project &p) { p.edit(action, lo, hi, active, scope->currentIndex() != 0); })) {
            if (action == "duplicate")
                selectRange(hi, hi + hi - lo, hi);
            else
                seek(action == "keep" ? 0 : lo);
        }
        return;
    }
    if (commit([&](Project &p) {
            auto &l = p.tracks[active];
            if (action == "lock") {
                l.locked = !l.locked;
                return;
            }
            l.editable();
            if (action == "visible")
                l.enabled = !l.enabled;
            else if (action == "split")
                l.split(pos);
            else if (action == "detach" || action == "detachClip") {
                int i = l.index(pos);
                require(action == "detach" || i >= 0, "Select a clip.");
                p.detach(active, action == "detach" ? -1 : i);
            } else if (action == "remove")
                p.tracks.removeAt(active);
            else if (action == "removeClip") {
                int i = l.index(pos);
                require(i >= 0, "Select a clip.");
                l.clips.removeAt(i);
            } else if (action == "show" || action == "hide") {
                require(hasSelection, "Select the frames to change.");
                l.mask(a, b, action == "show");
                if (action == "show")
                    l.enabled = true;
            } else if (action == "gap") {
                int left = 0, right = -1;
                for (auto &c : l.clips) {
                    if (c.end() <= pos)
                        left = c.end();
                    else if (c.at > pos) {
                        right = c.at;
                        break;
                    }
                }
                require(right > left && l.index(pos) < 0, "Choose a gap before a clip.");
                for (auto &c : l.clips)
                    if (c.at >= right)
                        c.at -= right - left;
            } else
                throw std::runtime_error("Unknown operation.");
        }) &&
        (action == "split" || action == "remove" || action == "removeClip"))
        seek(pos);
}
void Editor::bookmark(int frame) {
    auto l = layer();
    if (!l || l->locked) {
        info("Select an unlocked track.");
        return;
    }
    bool ok = false;
    auto name =
        QInputDialog::getText(this, "Track bookmark", "Name", QLineEdit::Normal, l->marks.value(frame), &ok)
            .trimmed();
    if (ok && !name.isEmpty())
        commit([&](Project &p) { p.tracks[active].marks[frame] = name; });
}
void Editor::layerMenu(QPoint global, int frame) {
    stop();
    auto l = layer();
    if (!l)
        return;
    QMenu menu(this);
    int i = l->index(frame);
    auto add = [&](QString text, QString command) {
        menu.addAction(text, this, [this, command] { edit(command); });
    };
    add(l->locked ? "Unlock track" : "Lock track", "lock");
    if (!l->locked) {
        add(l->enabled ? "Hide / mute layer" : "Show / unmute layer", "visible");
        menu.addAction("Rename layer…", this, [this] {
            auto text =
                QInputDialog::getText(this, "Layer", "Name", QLineEdit::Normal, layer()->name).trimmed();
            if (!text.isEmpty())
                commit([&](Project &p) { p.tracks[active].name = text; });
        });
        menu.addSeparator();
        if (i >= 0) {
            menu.addAction("Select clip", this, [this, i] {
                auto c = layer()->clips.at(i);
                selectRange(c.at, c.end(), c.at);
            });
            if (l->clips.at(i).canSpeed())
                speedMenu(menu.addMenu("Clip speed"), i);
            menu.addAction("Edit clip timing…", this, [this, i] { changeTiming(i); });
            menu.addAction("Split here", this, [this, frame] {
                seek(frame);
                edit("split");
            });
            menu.addAction("Move clip to frame…", this, [this, i] {
                bool ok = false;
                int n = QInputDialog::getInt(this, "Move clip", "Start frame (later clips follow)",
                                             layer()->clips.at(i).at, 0, limit - 1, 1, &ok);
                if (ok)
                    moveClip(active, i, active, n);
            });
            auto targets = menu.addMenu("Move to track");
            for (int row = 0; row < project.tracks.size(); ++row) {
                auto &dst = project.tracks.at(row);
                if (row == active || dst.locked ||
                    !((l->video() && dst.video()) || (l->kind == "audio" && dst.kind == "audio")))
                    continue;
                auto &c = l->clips.at(i);
                int start = dst.intersects(c.at, c.end()) ? dst.end() : c.at;
                targets->addAction(dst.name + "  ·  " + QString::number(start), this,
                                   [this, i, row, start] { moveClip(active, i, row, start); });
            }
            targets->menuAction()->setVisible(!targets->isEmpty());
            menu.addAction("Remove clip", this, [this, frame] {
                seek(frame);
                edit("removeClip");
            });
            if (l->video() && l->clips[i].sound)
                menu.addAction("Detach clip audio", this, [this, frame] {
                    seek(frame);
                    edit("detachClip");
                });
        } else
            menu.addAction("Close gap", this, [this, frame] {
                seek(frame);
                edit("gap");
            });
        if (l->video())
            add("Detach track audio", "detach");
        if (l->kind == "blur" && hasSelection) {
            add("Hide blur in selection", "hide");
            add("Show blur in selection", "show");
        }
        if (deleteBtn->isEnabled()) {
            add("Delete selection", "delete");
            add("Duplicate selection", "duplicate");
        }
        menu.addSeparator();
        menu.addAction(l->marks.contains(frame) ? "Rename bookmark…" : "Add bookmark…", this,
                       [this, frame] { bookmark(frame); });
        if (l->marks.contains(frame))
            menu.addAction("Remove bookmark", this, [this, frame] {
                commit([&](Project &p) { p.tracks[active].marks.remove(frame); });
            });
        add("Remove track", "remove");
    }
    menu.exec(global);
}
void Editor::append(QStringList files, bool overlay) {
    if (files.isEmpty())
        return;
    auto count = project.tracks.size();
    commit(
        [&](Project &p) {
            for (auto file : files) {
                Layer l = Engine::importFile(file);
                l.name = p.uniqueName(l.name);
                auto &c = l.clips[0];
                if (overlay) {
                    require(l.video(), "Choose an image or video.");
                    c.at = pos;
                    l.volume = 0;
                    l.rect = QRect(1200, 640, 640, 360);
                    if (c.still) {
                        if (hasSelection && b - a > 1) {
                            c.at = a;
                            c.length = b - a;
                        } else
                            c.length = qMax(1, p.length() - pos);
                    }
                } else if (l.video()) {
                    for (auto &old : p.tracks)
                        if (old.video())
                            c.at = qMax(c.at, old.end());
                } else
                    c.at = pos;
                p.tracks.append(l);
            }
        },
        project.tracks.size() + files.size() - 1);
    if (project.tracks.size() > count && layer()) {
        seek(layer()->clips.isEmpty() ? 0 : layer()->clips[0].at);
        tabs->setCurrentIndex(0);
    }
}
void Editor::browse(bool overlay) {
    stop();
    append(QFileDialog::getOpenFileNames(
               this, overlay ? "Choose overlay" : "Import media", {},
               "Media (*.mp4 *.mov *.m4v *.avi *.mkv *.webm *.wav *.mp3 *.aac *.m4a *.flac *.ogg *.jpg "
               "*.png *.bmp *.jpeg *.webp *.tif *.tiff *.gif);;All files (*)"),
           overlay);
}
void Editor::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}
void Editor::dropEvent(QDropEvent *event) {
    QStringList paths;
    for (auto u : event->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    if (paths.size() == 1 && paths[0].endsWith(".cutfield", Qt::CaseInsensitive))
        load(paths[0]);
    else
        append(paths);
    event->acceptProposedAction();
}
bool Editor::guard() {
    stop();
    if (exporting)
        return false;
    if (!dirty)
        return true;
    auto ans = QMessageBox::question(this, "Project changes", "Save changes before closing this project?",
                                     QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return ans == QMessageBox::Discard || (ans == QMessageBox::Save && save(false));
}
void Editor::closeEvent(QCloseEvent *e) {
    if (!guard())
        e->ignore();
    else
        e->accept();
}
void Editor::load(QString file) {
    if (!guard())
        return;
    try {
        project = file.isEmpty() ? Project() : Project::load(file);
        path = file;
        active = project.tracks.isEmpty() ? -1 : 0;
        pos = a = 0;
        b = 1;
        dirty = false;
        past.clear();
        future.clear();
        hasSelection = false;
        scope->setCurrentIndex(0);
        moveMode->setChecked(false);
        only->setChecked(false);
        monitor->image = {};
        monitor->zoom = 1.0;
        refresh();
        info(file.isEmpty() ? "New project." : "Project opened.");
    } catch (const std::exception &err) {
        QMessageBox::warning(this, "Open project", err.what());
    }
}
bool Editor::save(bool copy) {
    stop();
    QString dest = path;
    if (copy || dest.isEmpty())
        dest = QFileDialog::getSaveFileName(this, "Save project", "Untitled.cutfield",
                                            "Projects (*.cutfield)");
    if (dest.isEmpty())
        return false;
    if (!dest.endsWith(".cutfield", Qt::CaseInsensitive)) {
        dest += ".cutfield";
        if (QFile::exists(dest)) {
            info("Choose a new filename.");
            return false;
        }
    }
    try {
        project.save(dest);
        path = dest;
        dirty = false;
        refresh();
        info("Saved " + dest);
        return true;
    } catch (const std::exception &err) {
        QMessageBox::warning(this, "Save project", err.what());
        return false;
    }
}
bool Editor::registration() {
    stop();
    QDialog d(this);
    d.setWindowTitle("Creator · Registration");
    auto box = new QVBoxLayout(&d);
    box->setContentsMargins(24, 24, 24, 24);
    box->setSpacing(12);
    d.setFixedWidth(460);
    box->addWidget(logo());
    QString user = registeredEmail();
    auto desc = label(user.isEmpty()
                          ? QString("Exports of %1 seconds or less are free. Register within five days "
                                    "of issue to permanently unlock longer exports.").arg(freeExportSeconds)
                          : "Unlimited exports enabled for " + user);
    desc->setWordWrap(true);
    box->addWidget(desc);
    auto email = new QLineEdit(user);
    email->setPlaceholderText("Certificate email");
    box->addWidget(email);
    QString file;
    QDir folder(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    folder.cdUp();
    folder.cdUp();
    folder.cdUp();
#endif
    for (QString name : {"Creator.cutkey", "status402.io.cutkey", "Cutfield.cutkey"})
        if (folder.exists(name)) {
            file = folder.filePath(name);
            break;
        }
    auto status = label(QFileInfo(file).fileName(), "tag");
    status->setWordWrap(true);
    box->addWidget(button("Choose certificate…", [&] {
        auto f =
            QFileDialog::getOpenFileName(&d, "Choose certificate", {}, "Certificates (*.cutkey *.pem)");
        if (!f.isEmpty()) {
            file = f;
            status->setText(QFileInfo(f).fileName());
        }
    }));
    box->addWidget(status);
    box->addLayout(row({button("Close", [&] { d.reject(); }),
                        button(
                            "Register",
                            [&] {
                                try {
                                    require(!file.isEmpty(), "Choose your .cutkey file.");
                                    activate(email->text(), file);
                                    d.accept();
                                } catch (const std::exception &err) {
                                    status->setText(err.what());
                                }
                            },
                            "primary")}));
    if (d.exec() != QDialog::Accepted)
        return false;
    exportStatus->setText("Unlimited MP4 export");
    info("Unlimited MP4 export is now enabled.");
    return true;
}
void Editor::exportMP4() {
    stop();
    if (exporting || !project.length())
        return;
    int lo = only->isChecked() ? a : 0, hi = only->isChecked() ? b : project.length();
    if (!allowed(hi - lo) && !registration())
        return;
    auto dest = QFileDialog::getSaveFileName(this, "Export MP4", "Movie.mp4", "MP4 (*.mp4)");
    if (dest.isEmpty())
        return;
    if (!dest.endsWith(".mp4", Qt::CaseInsensitive)) {
        dest += ".mp4";
        if (QFile::exists(dest)) {
            info("Choose a new filename.");
            return;
        }
    }
    exporting = true;
    QProgressDialog dialog("Exporting " + QString::number(hi - lo) + " frames", "Cancel", 0, 100, this);
    dialog.setWindowTitle("Export MP4");
    dialog.setAutoClose(false);
    dialog.setWindowModality(Qt::ApplicationModal);
    dialog.setMinimumDuration(0);
    dialog.setValue(0);
    std::atomic<int> progress = 0;
    std::atomic<bool> cancelled = false;
    auto result = QtConcurrent::run([&, p = project]() -> QString {
        try {
            exportMovie(p, lo, hi, dest, [&](int n) {
                progress = n;
                return !cancelled.load();
            });
            return {};
        } catch (const std::exception &err) {
            return err.what();
        }
    });
    while (!result.isFinished()) {
        QApplication::processEvents(QEventLoop::AllEvents, 15);
        if (dialog.wasCanceled())
            cancelled = true;
        else
            dialog.setValue(progress.load());
        QThread::msleep(15);
    }
    dialog.close();
    exporting = false;
    auto error = result.result();
    info(error.isEmpty() ? "Exported " + dest : error);
    if (!error.isEmpty() && !cancelled)
        QMessageBox::warning(this, "Export failed", error);
}

void Editor::moveClip(int row, int clip, int dest, int frame, bool drag, bool single) {
    int actual = -1;
    if (commit([&](Project &p) { actual = p.move(row, clip, dest, frame, drag, single); }, dest)) {
        const int count = row == dest && !single ? int(project.tracks.at(row).clips.size()) - clip : 1;
        seek(actual);
        scroll->ensureVisible(timeline->xFor(pos), timeline->yFor(active) + 20);
        info(count == 1 ? QString("Clip moved to frame %1.").arg(pos)
                        : QString("Moved %1 clips starting at frame %2.").arg(count).arg(pos));
    }
}
void Editor::speedMenu(QMenu *menu, int index) {
    auto l = layer();
    if (!l || l->locked || index < 0 || index >= l->clips.size() || !l->clips.at(index).canSpeed())
        return;
    const auto &clip = l->clips.at(index);
    QList<int> choices{100, 125, 150, 175, 200, 250, 300, 400, 600, 800};
    if (!choices.contains(clip.speed)) {
        choices.append(clip.speed);
        std::sort(choices.begin(), choices.end());
    }
    for (int rate : choices) {
        const int frames = (clip.sourceTicks() + rate - 1) / rate;
        auto text = QString("%1×%2\t%3 s").arg(rate / 100.).arg(rate == 100 ? "  Normal" : "")
                        .arg(frames / double(fps), 0, 'f', 2);
        auto action = menu->addAction(text, this, [this, index, rate] { changeSpeed(index, rate); });
        action->setCheckable(true);
        action->setChecked(rate == clip.speed);
    }
    menu->addSeparator();
    menu->addAction("Custom speed…", this, [this, index, rate = clip.speed] {
        bool ok = false;
        int value = QInputDialog::getInt(this, "Clip speed", "Speed (%)  ·  100 is normal",
                                         rate, 100, 800, 1, &ok);
        if (ok)
            changeSpeed(index, value);
    });
}
void Editor::changeSpeed(int index, int percent) {
    if (!layer() || index < 0 || index >= layer()->clips.size() || layer()->clips.at(index).speed == percent)
        return;
    if (commit([&](Project &p) { p.tracks[active].setSpeed(index, percent); }, active)) {
        const auto piece = layer()->clips.at(index);
        selectRange(piece.at, piece.end(), piece.at);
        scroll->ensureVisible(timeline->xFor(pos), timeline->yFor(active) + 20);
        info(QString("Clip speed %1  ·  %2 frames  ·  %3 s").arg(piece.speedLabel()).arg(piece.length)
                 .arg(piece.length / double(fps), 0, 'f', 2));
    }
}
void Editor::changeTiming(int index) {
    stop();
    if (!layer() || layer()->locked || index < 0 || index >= layer()->clips.size())
        return;
    auto c = layer()->clips.at(index);
    bool trimmed = !c.still && !c.freeze && layer()->kind != "blur";
    QDialog d(this);
    d.setWindowTitle("Edit clip timing");
    d.setMinimumWidth(360);
    auto box = new QVBoxLayout(&d);
    box->setContentsMargins(20, 18, 20, 18);
    box->setSpacing(12);
    auto form = new QFormLayout;
    auto start = spin(0, limit - 1), offset = spin(0, limit - 1), duration = spin(1, limit);
    start->setValue(c.at);
    offset->setValue(c.offset);
    duration->setValue(c.length);
    box->addWidget(label(layer()->name.left(36), "heading"));
    box->addWidget(label(trimmed ? QString("%1 source frames  ·  30 fps").arg(c.source)
                                 : "Timing in frames  ·  30 fps",
                         "muted"));
    start->setToolTip("Changing the start moves all later clips on this track by the same amount.");
    form->addRow("Timeline start", start);
    form->addRow("Source start", offset);
    form->setRowVisible(offset, trimmed);
    form->addRow("Duration", duration);
    if (trimmed)
        form->addRow("Clip speed", label(c.speedLabel(), "tag"));
    box->addLayout(form);
    auto error = label("", "tag");
    error->setWordWrap(true);
    box->addWidget(error);
    box->addLayout(row({button("Cancel", [&] { d.reject(); }),
                        button(
                            "Apply",
                            [&] {
                                int frame = start->value();
                                if (commit([&](Project &p) {
                                        auto &l = p.tracks[active];
                                        l.retime(index, frame, offset->value(), duration->value());
                                        if (l.kind == "blur")
                                            require(l.end() <= p.length(), "Blur must fit inside the movie.");
                                    })) {
                                    seek(frame);
                                    d.accept();
                                } else
                                    error->setText(hint->text());
                            },
                            "primary")}));
    d.exec();
}
