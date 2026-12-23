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
void gesture(QWidget *w, QPoint start, QPoint end) {
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
        QPointF p = type == QEvent::MouseButtonPress ? start : end;
        QMouseEvent ev(type, p, p, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                       type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(w, &ev);
    }
}
} // namespace
void modelChecks() {
    Project p;
    Layer v{"Movie"};
    v.clips = {{0, 180, 0, 180, "clip.mp4", true}, {180, 180, 0, 180, "second.mp4", true}};
    p.tracks = {v, Layer{"Audio", "audio"}, Layer{"Blank"}, Layer{"Mask", "blur"}};
    p.tracks[3].mask(0, 600, true);
    require(p.length() == 360, "Blur extended the movie.");
    p.tracks[3].mask(25, 45, false);
    p.tracks[3].mask(25, 45, true);
    require(p.tracks[3].clips.size() == 1, "Mask did not merge.");
    p.tracks[0].split(120);
    require(p.move(0, 0, 0, 29, true) == 0 && p.move(0, 0, 0, 35, true) == 60 &&
                p.tracks[0].clips[0].offset == 120,
            "Clip swap failed.");
    require(p.move(0, 1, 0, 0, true) == 0 && p.tracks[0].clips[0].offset == 0, "Reverse swap failed.");
    rejected([&] { p.move(0, 0, 0, 70); });
    rejected([&] { p.move(0, 0, 1, 0); });
    p.tracks[2].locked = true;
    rejected([&] { p.move(0, 0, 2, 0); });
    require(p.tracks[0].clips.size() == 3 && p.tracks[2].clips.isEmpty(), "Rejected move changed clips.");
    p.tracks[0].retime(0, 15, 5, 90);
    rejected([&] { p.tracks[0].retime(0, 15, 175, 90); });
    rejected([&] { p.tracks[0].retime(0, 50, 5, 90); });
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
    std::cout << "PASS project duration, clip timing, reorder, atomic moves, group edits and holds."
              << std::endl;
}
void interactionChecks(Editor &e, const Project &fixture, const QStringList &args) {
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
