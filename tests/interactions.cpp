#include "editor.h"
#include <iostream>

namespace {
template <typename Fn> void rejected(Fn fn) {
    try {
        fn();
    } catch (const std::runtime_error &) {
        return;
    }
    throw std::runtime_error("An invalid edit was accepted.");
}
bool silence(const Packet &packet) {
    return std::all_of(packet.pcm.begin(), packet.pcm.end(), [](auto v) { return v == 0; });
}
void gesture(QWidget *w, QPoint start, QPoint end, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
             std::function<void()> duringDrag = {}) {
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
        QPointF p = type == QEvent::MouseButtonPress ? start : end;
        QMouseEvent ev(type, p, p, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                       type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, modifiers);
        QApplication::sendEvent(w, &ev);
        if (type == QEvent::MouseMove && duringDrag)
            duringDrag();
    }
}
void viewportChecks(Editor &e) {
    auto m = e.monitor;
    const auto fit = m->area();
    const auto start = m->rect().center();
    const auto pivot = start + QPoint(32, 18);
    const auto state = e.state();
    const auto edits = e.past.size();
    auto wheel = [&](int ticks) {
        QWheelEvent event(pivot, m->mapToGlobal(pivot), {}, {0, ticks * 120}, Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(m, &event);
    };
    wheel(5);
    auto view = m->area();
    auto relative = [pivot](QRect r) {
        return QPointF(double(pivot.x() - r.x()) / r.width(), double(pivot.y() - r.y()) / r.height());
    };
    require(m->zoom > 3 && (relative(view) - relative(fit)).manhattanLength() < 0.002,
            "Preview zoom drifted from its pointer.");
    gesture(m, start, start + QPoint(20, -10));
    require(m->area() == view.translated(20, -10), "Preview pan failed.");
    gesture(m, start, start + QPoint(10000, 10000));
    require(m->area().topLeft() == QPoint(), "Preview panned beyond the image.");
    wheel(30);
    require(!e.zoomIn->isEnabled() && m->zoom == Monitor::maxZoom, "Zoom-in limit failed.");
    wheel(-30);
    require(!e.zoomOut->isEnabled() && m->zoom == Monitor::minZoom, "Zoom-out limit failed.");
    e.zoomFit->click();
    require(m->area() == fit && e.zoomFit->text() == "Fit" && e.pos == state.pos &&
                e.project.crop == state.project.crop && e.project.size == state.project.size &&
                e.past.size() == edits, "Zoom changed the edit or failed to reset.");
    e.zoomIn->click();
    require(e.zoomFit->text() == "125%", "Zoom button failed.");
    e.zoomOut->click();
    require(m->area() == fit, "Zoom buttons did not restore Fit.");
    QNativeGestureEvent pinch(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(), 2,
                              pivot, m->mapTo(&e, pivot), m->mapToGlobal(pivot), 0.5, {});
    QApplication::sendEvent(m, &pinch);
    require(m->zoom == 1.5, "Pinch did not zoom the preview.");
    auto shortcut = [&](Qt::Key k) {
        QKeyEvent press(QEvent::KeyPress, k, Qt::ControlModifier);
        QApplication::sendEvent(e.timeline, &press);
        QKeyEvent release(QEvent::KeyRelease, k, Qt::ControlModifier);
        QApplication::sendEvent(e.timeline, &release);
    };
    e.timeline->setFocus();
    shortcut(Qt::Key_0);
    require(m->area() == fit, "Fit shortcut failed.");
    shortcut(Qt::Key_Equal);
    require(m->zoom == 1.25, "Zoom-in shortcut failed.");
    shortcut(Qt::Key_Minus);
    require(m->area() == fit, "Zoom-out shortcut failed.");
    e.tool("crop");
    m->setZoom(2, start);
    view = m->area();
    gesture(m, start, start + QPoint(12, 7), Qt::AltModifier);
    require(m->area() == view.translated(12, 7) && e.past.size() == edits, "Pan applied a crop.");
    view = m->area();
    QPoint first = view.topLeft() + QPoint(view.width() * 3 / 8, view.height() * 3 / 8);
    gesture(m, first, first + QPoint(view.width() / 4 - 1, view.height() / 4 - 1));
    auto crop = e.project.crop;
    require((crop.topLeft() - QPoint(720, 404)).manhattanLength() <= 4 &&
                qAbs(crop.width() - 480) <= 2 && qAbs(crop.height() - 270) <= 2,
            "Zoomed crop missed its canvas coordinates.");
    e.undo();
    e.zoomFit->click();
    std::cout << "PASS preview wheel, pinch, shortcuts, pointer anchoring, pan, Fit and zoomed crop." << std::endl;
}
void timelineChecks(Editor &e, const QStringList &args) {
    auto t = e.timeline;
    t->setFocus();
    auto key = [t](Qt::Key k) {
        QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier);
        QApplication::sendEvent(t, &press);
        QKeyEvent release(QEvent::KeyRelease, k, Qt::NoModifier);
        QApplication::sendEvent(t, &release);
    };
    auto point = [t](int row, int frame) { return QPoint(t->xFor(frame), t->yFor(row) + 18); };
    auto click = [&](int row, int frame, bool twice = false) {
        QPointF p = point(row, frame);
        for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease,
                          QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) {
            QMouseEvent ev(type, p, p, Qt::LeftButton,
                           type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                           Qt::NoModifier);
            QApplication::sendEvent(t, &ev);
            if (!twice && type == QEvent::MouseButtonRelease)
                break;
        }
    };
    click(0, 61);
    require(e.hasSelection && e.a == 61 && e.b == 62, "Single click lost frame selection.");
    e.edit("split");
    e.seek(122);
    e.edit("split");
    click(0, 87, true);
    require(e.hasSelection && e.a == 61 && e.b == 122 && e.pos == 87 && e.last->value() == 121,
            "Double-click crossed a split.");
    require(e.speedBtn->isEnabled(), "Clip speed control unavailable.");
    auto menu = e.speedBtn->menu();
    menu->aboutToShow();
    for (auto action : menu->actions())
        if (action->text().startsWith("2×"))
            action->trigger();
    require(e.layer()->clips.at(1).speed == 200 && e.a == 61 && e.b == 92 && e.pos == 61 &&
                e.layer()->clips.at(2).at == 92 && e.project.tracks.at(1).clips.first().at == 60,
            "Speed action changed the wrong piece or track.");
    e.undo();
    require(e.layer()->clips.at(1).speed == 100 && e.pos == 87 && e.b == 122, "Undo speed failed.");
    e.undo(true);
    require(e.layer()->clips.at(1).speed == 200 && e.b == 92, "Redo speed failed.");
    e.undo();
    click(0, 122, true);
    require(e.a == 122 && e.b == 180, "Split edge should select the piece on its right.");
    click(0, 200, true);
    require(e.a == 180 && e.b == 360, "Double-click did not select the whole adjoining clip.");
    click(1, 15, true);
    require(!e.hasSelection, "Double-click in a gap selected media.");
    key(Qt::Key_M);
    require(e.moveMode->isChecked() && t->moving, "M did not activate Move clip.");
    click(0, 90);
    require(e.active == 0 && e.hasSelection && e.a == 61 && e.b == 122,
            "Move clip did not select just the clicked piece.");
    gesture(t, point(0, 90), point(0, 130), Qt::NoModifier, [&] {
        require(t->validDrop && t->proposed == 101 && e.layer()->clips[1].at == 61 &&
                    e.layer()->clips[3].at == 180, "Drag preview changed the project before release.");
        if (args.contains("--snapshot") && !QFile::exists("native-move.png"))
            e.grab().save("native-move.png");
    });
    require(e.pos == 101 && e.layer()->clips[0].at == 0 && e.layer()->clips[1].at == 101 &&
                e.layer()->clips[2].at == 162 && e.layer()->clips[3].at == 220 &&
                e.project.tracks.at(1).clips.first().at == 60, "Drag did not move the downstream clips.");
    e.undo();
    require(e.layer()->clips[1].at == 61 && e.layer()->clips[3].at == 180, "Move undo failed.");
    e.undo(true);
    require(e.layer()->clips[1].at == 101 && e.layer()->clips[3].at == 220, "Move redo failed.");
    key(Qt::Key_M);
    gesture(t, point(0, 130), point(0, 40), Qt::AltModifier);
    key(Qt::Key_M);
    require(e.pos == 61 && e.layer()->clips[2].at == 122 && e.layer()->clips[3].at == 180,
            "Moving left should stop against the preceding clip.");
    gesture(t, point(0, 90), point(0, 130), Qt::ShiftModifier);
    require(e.layer()->clips[1].offset == 122 && e.layer()->clips[2].offset == 61 &&
                e.layer()->clips[3].at == 180, "Shift-drag did not swap individual pieces.");
    e.undo();
    gesture(t, point(1, 90), point(1, 120));
    require(e.active == 1 && e.layer()->clips.first().at == 90, "Move clip drag lost its offset.");
    key(Qt::Key_M);
    require(!t->moving && !e.moveMode->isChecked(), "M did not exit Move clip.");
    e.edit("lock");
    click(1, 125, true);
    require(!e.hasSelection, "Double-click selected a locked clip.");
    key(Qt::Key_B);
    require(e.hint->text() == "Select an unlocked track.", "B did not invoke the bookmark action.");
    std::cout << "PASS clip selection, split boundaries, gaps, locks, move drag and M/B shortcuts."
              << std::endl;
}
} // namespace
void modelChecks() {
    Project p;
    Layer v{"Movie"};
    v.clips = {{0, 180, 0, 180, "clip.mp4", true}, {180, 180, 0, 180, "second.mp4", true}};
    p.tracks = {v, Layer{"Audio", "audio"}, Layer{"Blank"}, Layer{"Mask", "blur"}};
    auto speed = v;
    speed.split(61);
    speed.clips.last().at += 7;
    speed.setSpeed(1, 150);
    require(speed.clips[1].length == 80 && speed.clips[1].sourceFrames() == 119 &&
                speed.clips[2].at == 148 && speed.clips[2].speed == 100, "Speed lost trim or gap.");
    speed.setSpeed(1, 237);
    require(speed.clips[1].length == 51 && speed.clips[1].sourceTicks() == 11900,
            "Custom speed lost the source range.");
    speed.setSpeed(1, 100);
    require(speed.clips[1].length == 119 && speed.clips[2].at == 187, "Normal speed lost end frame.");
    speed.setSpeed(1, 150);
    speed.split(64);
    require(speed.clips[2].offset == 65 && speed.clips[2].phase == 50 &&
                speed.clips[2].sourceTicks() == 11450, "Split lost a fraction of a frame.");
    speed.edit("duplicate", 65, 66);
    require(speed.clips[speed.index(66)].freeze && speed.clips[speed.index(66)].offset == 67 &&
                !speed.clips[speed.index(66)].retimed(), "Fast frame hold used the wrong source.");
    rejected([&] { speed.setSpeed(speed.index(66), 200); });
    rejected([&] { speed.setSpeed(0, 801); });
    speed.locked = true;
    rejected([&] { speed.setSpeed(0, 200); });
    p.tracks[3].mask(0, 600, true);
    require(p.length() == 360, "Blur extended the movie.");
    p.tracks[3].mask(25, 45, false);
    p.tracks[3].mask(25, 45, true);
    require(p.tracks[3].clips.size() == 1, "Mask did not merge.");
    p.tracks[0].split(120);
    auto moved = p;
    auto &clips = moved.tracks[0].clips;
    clips[2].at += 17;
    moved.tracks[0].setSpeed(1, 200);
    require(moved.move(0, 1, 0, 220) == 220 && clips[0].at == 0 && clips[1].at == 220 &&
                clips[1].speed == 200 && clips[1].offset == 120 && clips[2].at == 267,
            "Exact move lost a gap, speed or trim.");
    rejected([&] { moved.move(0, 1, 0, 119); });
    rejected([&] { moved.move(0, 1, 0, limit - 100); });
    require(clips[1].at == 220 && clips[2].at == 267, "Rejected move changed clips.");
    require(moved.move(0, 1, 0, limit, true) == limit - 227 && moved.length() == limit,
            "Drag did not clamp the entire group.");
    moved.move(0, 1, 0, 120);
    moved.move(0, 1, 2, 50);
    require(clips.size() == 2 && clips[1].at == 167 && moved.tracks[2].clips.size() == 1 &&
                moved.tracks[2].clips.first().at == 50, "Transfer moved other clips.");
    require(p.move(0, 0, 0, 29, true, true) == 0 && p.move(0, 0, 0, 35, true, true) == 60 &&
                p.tracks[0].clips[0].offset == 120,
            "Clip swap failed.");
    require(p.move(0, 1, 0, 0, true, true) == 0 && p.tracks[0].clips[0].offset == 0, "Reverse swap failed.");
    require(p.move(0, 0, 0, 70) == 70 && p.tracks[0].clips[1].at == 190 && p.length() == 430,
            "Moving the first clip did not shift the whole track.");
    p.move(0, 0, 0, 0);
    rejected([&] { p.move(0, 0, 1, 0); });
    p.tracks[2].locked = true;
    rejected([&] { p.move(0, 0, 2, 0); });
    require(p.tracks[0].clips.size() == 3 && p.tracks[2].clips.isEmpty(), "Rejected move changed clips.");
    p.tracks[0].retime(0, 15, 5, 90);
    rejected([&] { p.tracks[0].retime(0, 15, 175, 90); });
    require(p.tracks[0].clips[1].at == 135 && p.tracks[0].clips[2].at == 195,
            "Changing timeline start did not shift later clips.");
    rejected([&] { p.tracks[0].retime(0, 50, 5, 121); });
    require(p.tracks[0].clips[0].at == 15 && p.tracks[0].clips[0].offset == 5, "Timing was lost.");
    p.detach(0, 0);
    p.tracks.last().locked = true;
    p.edit("delete", 25, 40, 0, true);
    require(p.tracks[0].index(30) < 0 && p.tracks[3].index(30) < 0 && p.tracks.last().index(30) == 0,
            "Group edit or lock failed.");
    p.edit("duplicate", 16, 17, 0, false);
    require(p.tracks[0].clips[1].freeze && p.tracks[0].clips[1].offset == 6,
            "Duplicate frame lost its source time.");
    p.validate();
    std::cout << "PASS project duration, clip timing, ripple moves, reorder, atomic moves, group edits and holds."
              << std::endl;
}
void interactionChecks(Editor &e, const Project &fixture, const QStringList &args) {
    viewportChecks(e);
    timelineChecks(e, args);
    e.dirty = false;
    e.load({});
    require(!e.layer() && !e.project.length(), "New project is not empty.");
    auto lake = fixture.tracks.at(0).clips.at(0).file;
    auto ridge = fixture.tracks.at(0).clips.at(1).file;
    auto logo = fixture.tracks.at(2).clips.at(0).file;
    auto theme = fixture.tracks.at(4).clips.at(0).file;
    e.append({lake, ridge});
    require(e.project.tracks.size() == 2 && e.project.length() == 360 && e.layer()->clips[0].at == 180,
            "Append order failed.");
    e.edit("delete");
    require(e.layer()->clips[0].at == 180 && !e.hasSelection, "Delete without selection changed project.");
    e.seek(12);
    e.append({theme});
    require(e.layer()->kind == "audio" && e.layer()->clips[0].at == 12, "Audio timing failed.");
    e.selectRange(30, 91, 90);
    e.append({logo}, true);
    require(e.layer()->clips[0].at == 30 && e.layer()->end() == 91, "Overlay should follow selection.");
    e.append({lake}, true);
    require(e.layer()->volume == 0 && e.layer()->clips[0].sound, "Overlay audio lost.");
    e.edit("detach");
    require(e.project.tracks.last().kind == "audio" && e.project.tracks.last().volume == 0,
            "Detach lost mute setting.");
    e.undo();
    require(e.active == 4 && e.layer()->clips[0].sound, "Undo lost active layer.");
    e.tool("layer");
    auto r = e.monitor->overlayRect();
    gesture(e.monitor, r.center(), r.center() - QPoint(30, 20));
    require(e.layer()->rect.x() < 1200 && e.layer()->rect.size() == QSize(640, 360),
            "Overlay drag failed.");
    e.tool("layer");
    r = e.monitor->overlayRect();
    gesture(e.monitor, r.bottomRight(), r.bottomRight() - QPoint(20, 15));
    require(e.layer()->rect.width() < 640, "Overlay resize failed.");
    e.selectRange(45, 46, 45);
    e.tool("blur");
    e.rectangle({10, 10, 100, 100});
    require(e.layer()->kind == "blur" && e.layer()->clips[0].length == 1, "One frame blur failed.");
    e.selectRange(50, 60, 59);
    e.edit("show");
    require(e.layer()->index(46) < 0 && e.layer()->index(55) >= 0, "Blur did not return.");
    e.undo();
    require(e.hasSelection && e.a == 50 && e.b == 60 && e.layer()->index(55) < 0,
            "Undo did not restore selection.");
    e.undo(true);
    require(e.layer()->index(55) >= 0, "Redo failed.");
    e.matchCrop->setChecked(false);
    e.tool("crop");
    e.rectangle({0, 0, 320, 180});
    require(e.project.size == canvas.size() && e.project.crop.width() == 320,
            "Crop changed fixed output dimensions.");
    e.choose(0);
    e.selectRange(10, 20, 19);
    e.scope->setCurrentIndex(1);
    e.edit("delete");
    require(e.project.tracks[0].index(15) < 0 && e.project.tracks[2].index(15) < 0,
            "Group selection failed.");
    e.undo();
    require(e.scope->currentIndex() == 1 && e.hasSelection, "Scope was lost.");
    if (args.contains("--save-test")) {
        require(!QFile::exists("native-roundtrip.cutfield"), "Test project already exists.");
        e.project.save("native-roundtrip.cutfield");
    }
    std::cout
        << "PASS import, independent tracks, overlay audio, move/resize, range blur, crop, undo and redo."
        << std::endl;
}
void renderChecks(const Project &fixture, QTemporaryDir &temp) {
    auto p = fixture;
    p.tracks.resize(1);
    p.size = {320, 180};
    p.edit("delete", 50, 92, 0, false);
    Engine gapped(p);
    auto gap = gapped.frame(70, p.size, true), after = gapped.frame(100, p.size, true);
    require(silence(gap) && gap.image.pixelColor(50, 50) == Qt::black && !silence(after),
            "Gap is not silent or picture did not resume.");
    auto original = fixture;
    original.tracks.resize(1);
    Engine full(original);
    require(full.frame(100, p.size, false).image == after.image, "Source timing changed after delete.");
    auto fast = original;
    auto &track = fast.tracks[0];
    track.split(17);
    track.split(77);
    track.setSpeed(1, 200);
    require(fast.length() == 330 && track.clips[2].at == 47, "Fast piece left a gap.");
    auto path = temp.filePath("speed.cutfield");
    fast.save(path);
    auto loaded = Project::load(path);
    Engine sped(loaded);
    for (int n : {16, 17, 18, 29, 46, 47, 150, 20}) {
        int source = n < 17 ? n : n < 47 ? 17 + 2 * (n - 17) : n + 30;
        require(sped.frame(n, p.size, false).image == full.frame(source, p.size, false).image,
                QString("Wrong source image after speed change at frame %1.").arg(n));
    }
    auto audio = fixture;
    audio.tracks = {fixture.tracks.last()};
    audio.tracks[0].volume = 100;
    Engine slowAudio(audio);
    audio.tracks[0].setSpeed(0, 200);
    Engine fastAudio(audio);
    auto pcm = fastAudio.frame(0, {}, true).pcm;
    for (int block : {0, 1}) {
        auto src = slowAudio.frame(block, {}, true).pcm;
        for (int i = 0; i < 1600; ++i) {
            int j = 4 * (i / 2) + i % 2;
            require(pcm[block * 1600 + i] == (src[j] + src[j + 2]) / 2,
                    "Audio did not advance at the clip speed.");
        }
    }
    audio.tracks[0].setSpeed(0, 150);
    Engine fractionalAudio(audio);
    auto first = fractionalAudio.frame(0, {}, true).pcm;
    auto second = fractionalAudio.frame(1, {}, true).pcm;
    auto middle = slowAudio.frame(1, {}, true).pcm;
    for (int channel : {0, 1}) {
        require(first[3198 + channel] == (middle[1596 + channel] + 2 * middle[1598 + channel]) / 3 &&
                    second[channel] == (2 * middle[1600 + channel] + middle[1602 + channel]) / 3,
                "Fractional speed lost audio at a frame boundary.");
    }
    audio.tracks[0].setSpeed(0, 100);
    audio.tracks[0].split(9);
    audio.tracks[0].setSpeed(0, 800);
    Engine eight(audio);
    auto last = eight.frame(1, {}, true);
    require(!silence(last) && std::all_of(last.pcm.begin() + 400, last.pcm.end(),
                                         [](auto sample) { return sample == 0; }) &&
                !silence(eight.frame(2, {}, true)),
            "Fast clip audio leaked across the cut.");
    track.setSpeed(1, 150);
    track.split(20);
    fast.save(path);
    auto fractional = Project::load(path);
    require(fractional.tracks[0].clips[2].phase == 50 && fractional.tracks[0].clips[2].speed == 150,
            "Project lost fractional cut.");
    Engine split(fractional);
    require(split.frame(21, p.size, true).image == full.frame(23, p.size, false).image,
            "Fractional cut shifted the video.");
    auto exported = temp.filePath("speed.mp4");
    exportMovie(fractional, 14, 60, exported, [](int) { return true; });
    require(Engine::importFile(exported).end() == 46, "Fast clip export duration changed.");
    std::cout << "PASS per-clip speed, source images, audio timing, fractional splits and MP4." << std::endl;
    original.edit("duplicate", 50, 51, 0, false);
    Engine repeated(original);
    auto freeze = repeated.frame(51, p.size, true);
    require(silence(freeze) && freeze.image == full.frame(50, p.size, false).image, "Frame hold failed.");
    original.detach(0);
    Engine detached(original);
    require(!silence(detached.frame(95, {}, true)), "Detached audio is silent.");
    auto wrong = p.tracks[0].clips[0].file;
    rejected([&] { p.checkDestination(wrong); });
    QString out = temp.filePath("cancel.mp4");
    QFile sentinel(out);
    require(sentinel.open(QIODevice::WriteOnly) && sentinel.write("preserve") == 8,
            "Could not prepare cancellation test.");
    sentinel.close();
    rejected([&] { exportMovie(p, 0, 30, out, [](int n) { return n < 25; }); });
    require(sentinel.open(QIODevice::ReadOnly) && sentinel.readAll() == "preserve",
            "Cancellation replaced the previous file.");
    auto single = temp.filePath("one-frame.mp4");
    exportMovie(p, 100, 101, single, [](int) { return true; });
    require(Engine::importFile(single).end() == 1, "One frame duration failed.");
    std::cout << "PASS rendered gap, source offsets, frozen frame, detached audio, cancellation, source "
                 "protection and one-frame MP4."
              << std::endl;
}
